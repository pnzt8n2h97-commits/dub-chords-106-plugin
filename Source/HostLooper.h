#pragma once
// Looper inside the plugin (the web app's LOOP / + LAYER, but locked to the host's bar grid).
// - Records the instrument's own output (after the effects and master bus) from the next bar line for N bars, plus a 1 s tail
//   that is folded into the start of the loop (so delay / reverb ring across the join, like the web looper).
// - Layers play back after the instrument, indexed by the host's PPQ position, so they stay locked to GarageBand's transport
//   (loop / locate / tempo change follow the host; a tempo change varispeeds the layers). Silent while the transport is stopped.
// - A new layer records the instrument only, never the old layers. Layers are unlimited (memory only: ~1 MB per bar per layer).
// - Tempo follow (time stretch, same pitch): every layer keeps its original recording (at bpm0). When the host tempo has stood still for ~0.5 s
//   and is more than 0.6 % away from the tempo a layer's buffer was made for, a worker thread re-stretches the layer FROM ITS ORIGINAL (WSOLA, LoopStretch.h,
//   port of the web looper) and the audio thread swaps to the new buffer with a 30 ms crossfade. Meanwhile (and for small changes) playback is varispeed,
//   as before. Exports (WAV / STEMS) are the original recordings.
// Threads: the message thread calls request / cancel / undo / clear / setLayer; the audio thread calls process.
#include <juce_core/juce_core.h>
#include "LoopStretch.h"
#include <array>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

class HostLooper
{
public:
    enum State { Idle = 0, Armed, Recording, Tail };
    enum Msg { MNone = 0, MNeedPlay, MNothing, MHostStopped, MCancelled, MDone };
    struct Buf { std::vector<float> d[2]; int N = 0; double spb = 24000; };   // a stretched copy of a layer: N frames, spb samples per beat
    struct Layer
    {
        std::vector<float> d[2]; int N = 0; std::atomic<float> vol { 1.f }; std::atomic<bool> mute { false };   // d / N: the original recording (at HostLooper::bpm0)
        std::atomic<Buf*> cur { nullptr };            // what plays now (nullptr = the original); owned by curOwner
        double obpm = 120, ospb = 24000;               // the tempo the original was recorded at (a layer added later may differ from the first one) and its samples per beat
        std::atomic<double> pbpm { 0 };               // the tempo cur was made for (the original's tempo when cur is nullptr)
        std::shared_ptr<Buf> curOwner;                // guarded by HostLooper::lock
        Buf* active = nullptr; Buf* prev = nullptr; int xfLeft = 0;   // audio thread only: the swap crossfade
    };

    // status, read by the editor
    std::atomic<double> armTarget { -1.0e30 };   // host ppq where an armed recording will start (a full count-in away); the clicks use it
    std::atomic<double> recOrigin { 0.0 };
    std::atomic<int> state { Idle }, count { 0 }, bars { 4 }, msg { 0 }, msgSeq { 0 };
    std::atomic<bool> playing { true }, kindLayer { false };
    std::atomic<float> pos { 0 };
    std::atomic<double> bpm0 { 120 };

    HostLooper() : worker (*this) {}
    ~HostLooper() { abortStretch.store (true); worker.stopThread (30000); }

    void prepare (double sampleRate) { sr = sampleRate; if (! worker.isThreadRunning()) worker.startThread(); }

    // ---------------- message thread ----------------
    bool request (int nBars, bool asLayer)
    {
        if (state.load() != Idle) return false;
        const juce::ScopedLock sl (lock);
        purge();
        const int cnt = count.load();
        if (! hostPlaying.load()) { say (MNeedPlay); return false; }
        if (asLayer ? cnt == 0 : cnt != 0) return false;
        if (cnt >= kMax) return false;
        while ((int) owned.size() > cnt) { toGrave (std::move (owned.back())); owned.pop_back(); }   // a stale, never-published recording
        if (! asLayer)
        {
            bars.store (nBars); bpm0.store (hostBpm.load());
            spb0 = sr * 60.0 / hostBpm.load();
            loopBeats = nBars * hostBarBeats.load();
        }
        auto l = std::make_shared<Layer>();
        l->obpm = hostBpm.load(); l->ospb = sr * 60.0 / l->obpm; l->pbpm.store (l->obpm);
        l->N = juce::jmax (16, (int) std::lround (loopBeats * l->ospb));
        for (auto& v : l->d) v.assign ((size_t) l->N + (size_t) sr, 0.0f);
        recPtr.store (l.get()); owned.push_back (l);
        cancelReq.store (false); kindLayer.store (asLayer); say (MNone); pos.store (0);
        armTarget.store (-1.0e30);
        state.store (Armed, std::memory_order_release);
        return true;
    }
    void cancel() { if (state.load() == Armed || state.load() == Recording) cancelReq.store (true); }
    void undo()
    {
        if (state.load() != Idle) return;
        const juce::ScopedLock sl (lock);
        purge();
        while ((int) owned.size() > count.load()) { toGrave (std::move (owned.back())); owned.pop_back(); }
        const int c = count.load(); if (c == 0) return;
        count.store (c - 1);                                   // the audio thread stops reading it, the memory is freed a few seconds later
        toGrave (std::move (owned.back())); owned.pop_back();
    }
    void clear()
    {
        if (state.load() != Idle) return;
        const juce::ScopedLock sl (lock);
        purge(); count.store (0);
        for (auto& l : owned) toGrave (std::move (l));
        owned.clear();
    }
    void setLayer (int i, float v, bool m)
    {
        const juce::ScopedLock sl (lock);
        if (i >= 0 && i < count.load() && i < (int) owned.size()) { owned[(size_t) i]->vol.store (juce::jlimit (0.0f, 1.25f, v)); owned[(size_t) i]->mute.store (m); }
    }
    // layers for export (only while idle)
    int numLayers() const { return state.load() == Idle ? juce::jmin (count.load(), (int) owned.size()) : 0; }
    const Layer* layer (int i) const { return owned[(size_t) i].get(); }
    const Layer* layerIfAny (int i) const { return i >= 0 && i < count.load() && i < (int) owned.size() ? owned[(size_t) i].get() : nullptr; }
    double sampleRate() const { return sr; }
    void purge()
    {
        const juce::ScopedLock sl (lock);
        const double now = juce::Time::getMillisecondCounterHiRes();
        for (size_t i = grave.size(); i-- > 0;) if (now - grave[i].second > 4000.0) grave.erase (grave.begin() + (long) i);
    }

    // ---------------- audio thread ----------------
    // L / R hold the instrument's output for this block; the looper records it, then adds the layers.
    void process (float* L, float* R, int n, double ppq0, double tempo, double barBeats, bool hostPlay)
    {
        hostBpm.store (tempo); hostBarBeats.store (barBeats); hostPlaying.store (hostPlay);
        int st = state.load (std::memory_order_acquire);
        if (st != Idle && cancelReq.exchange (false) && st != Tail) { toIdle (MCancelled); st = Idle; }
        if (! hostPlay)
        {
            if (st == Armed || st == Recording) toIdle (MHostStopped);
            else if (st == Tail) { fold (recIdx - recPtr.load()->N); toIdle (MDone); }
            return;
        }
        const int cnt = count.load (std::memory_order_acquire);
        const double pps = tempo / 60.0 / sr;
        int from = 0, pubAt = -1; Layer* pub = nullptr;

        if (st == Armed)
        {
            const bool lay = kindLayer.load();
            const double grid = lay ? loopBeats : barBeats, org = lay ? originPpq : 0.0;
            if (armTarget.load() < -1.0e29)        // the first block of this arming: the bar line (loop start for a layer) at least a full four-beat count-in away, like the web
                armTarget.store (org + std::ceil ((ppq0 + 4.1 - org) / grid - 1e-9) * grid);
            const double bPpq = armTarget.load();
            const double di = std::ceil ((bPpq - ppq0) / pps - 1e-6);
            if (di < n) { from = juce::jmax (0, (int) di); recIdx = 0; if (! lay) originPpq = bPpq; recOrigin.store (originPpq); st = Recording; state.store (Recording); }
        }
        if (st == Recording || st == Tail)
        {
            Layer* r = recPtr.load(); const int N = r->N, total = N + (int) sr;
            for (int j = from; j < n; ++j)
            {
                r->d[0][(size_t) recIdx] = L[j]; r->d[1][(size_t) recIdx] = R[j]; ++recIdx;
                if (recIdx == N && st == Recording)
                {
                    float pk = 0; for (int i = 0; i < N; ++i) pk = juce::jmax (pk, std::abs (r->d[0][(size_t) i]), std::abs (r->d[1][(size_t) i]));
                    if (pk < 1e-3f) { toIdle (MNothing); st = Idle; break; }
                    slots[(size_t) cnt] = r; count.store (cnt + 1, std::memory_order_release);   // it plays from the next sample on
                    pub = r; pubAt = j + 1; st = Tail; state.store (Tail);
                    countAtEnd = noteCounter ? noteCounter->load() : 0;
                }
                if (recIdx >= total) { fold ((int) sr); toIdle (MDone); st = Idle; break; }
            }
            if (st == Recording) pos.store ((float) recIdx / (float) N);
            else if (st == Tail) pos.store (1.0f);
        }
        else pos.store (0.0f);

        if (playing.load() && (cnt > 0 || pub))
        {
            double p0 = std::fmod (ppq0 - originPpq, loopBeats); if (p0 < 0) p0 += loopBeats;      // beats into the loop at the start of the block
            for (int k = 0; k < cnt; ++k) { Layer* l = slots[(size_t) k]; if (! l->mute.load()) mixLayer (l, L, R, n, 0, p0, pps, l->vol.load()); }
            if (pub && pubAt < n && ! pub->mute.load()) mixLayer (pub, L, R, n, pubAt, 0.0, pps, pub->vol.load());
            for (int j = 0; j < n; ++j)                         // many layers add up: soft ceiling above 0.9
            {
                for (float* x : { &L[j], &R[j] }) { const float a = std::abs (*x); if (a > 0.9f) *x = std::copysign (0.9f + 0.1f * std::tanh ((a - 0.9f) * 10.0f), *x); }
            }
        }
    }

private:
    static constexpr int kMax = 1024;
public:
    const std::atomic<uint64_t>* noteCounter = nullptr;   // DubSynth::notesStarted (set by the processor)
private:
    uint64_t countAtEnd = 0;
    void fold (int tailLen)
    {
        Layer* r = recPtr.load(); const int N = r->N; if (tailLen <= 0) return;
        if (noteCounter && noteCounter->load() != countAtEnd) return;   // notes kept starting after the end: that is the next bar of music, not a tail (folding it would double the start)
        for (int ch = 0; ch < 2; ++ch) for (int k = 0; k < tailLen; ++k) r->d[ch][(size_t) (k % N)] += r->d[ch][(size_t) (N + k)];   // the tail rings into the start of the loop
    }
    // plays one layer from sample `from` of the block; beats = position in the loop (in beats) at that sample. Reads its current buffer (stretched or the original);
    // when a new stretched buffer has just been published, the old and new ones are crossfaded over 30 ms.
    void mixLayer (Layer* l, float* L, float* R, int n, int from, double beats, double pps, float g)
    {
        Buf* c = l->cur.load (std::memory_order_acquire);
        if (c != l->active) { l->prev = l->active; l->active = c; l->xfLeft = juce::jmax (1, (int) (sr * 0.03)); }
        if (l->xfLeft > 0)
        {
            const int xfLen = juce::jmax (1, (int) (sr * 0.03)), m = juce::jmin (n - from, l->xfLeft);
            const float a0 = 1.0f - (float) l->xfLeft / (float) xfLen, da = 1.0f / (float) xfLen;
            mixIn (l, l->prev, L, R, from, from + m, beats, pps, g * (1.0f - a0), -g * da, from);
            mixIn (l, l->active, L, R, from, from + m, beats, pps, g * a0, g * da, from);
            l->xfLeft -= m; if (l->xfLeft == 0) l->prev = nullptr;
            beats += m * pps; from += m;
        }
        if (from < n) mixIn (l, l->active, L, R, from, n, beats, pps, g, 0.0f, from);
    }
    // adds samples [j0, j1) of buffer b (nullptr = the layer's original) at gain g0 + dg * (j - gj0); beats is the loop position at sample j0
    void mixIn (Layer* l, Buf* b, float* L, float* R, int j0, int j1, double beats, double pps, float g0, float dg, int gj0)
    {
        const float* a; const float* bb; int N; double spb;
        if (b) { a = b->d[0].data(); bb = b->d[1].data(); N = b->N; spb = b->spb; }
        else   { a = l->d[0].data(); bb = l->d[1].data(); N = l->N; spb = l->ospb; }
        double idx = beats * spb; const double ratio = pps * spb;      // buffer samples per output sample: 1 at the tempo the buffer was made for
        while (idx >= N) idx -= N;
        for (int j = j0; j < j1; ++j)
        {
            while (idx >= N) idx -= N;
            const int i0 = (int) idx, i1 = i0 + 1 >= N ? 0 : i0 + 1; const float f = (float) (idx - i0), g = g0 + dg * (float) (j - gj0);
            L[j] += g * (a[i0] + (a[i1] - a[i0]) * f); R[j] += g * (bb[i0] + (bb[i1] - bb[i0]) * f);
            idx += ratio;
        }
    }
    void toIdle (Msg m) { state.store (Idle, std::memory_order_release); pos.store (0); say (m); }
    void say (Msg m) { msg.store (m); msgSeq.fetch_add (1); }
    void toGrave (std::shared_ptr<void> l) { const juce::ScopedLock sl (lock); grave.emplace_back (std::move (l), juce::Time::getMillisecondCounterHiRes()); }

    double sr = 48000, spb0 = 24000, loopBeats = 16, originPpq = 0;   // samples per beat at the first recording, loop length in beats, loop start (host PPQ)
    int recIdx = 0;
    std::atomic<Layer*> recPtr { nullptr };
    std::atomic<bool> cancelReq { false }, hostPlaying { false };
    std::atomic<double> hostBpm { 120 }, hostBarBeats { 4 };
    juce::CriticalSection lock;                                        // message thread + stretch worker only; the audio thread never takes it
    std::vector<std::shared_ptr<Layer>> owned;                         // every layer (published ones first, then maybe one being recorded)
    std::vector<std::pair<std::shared_ptr<void>, double>> grave;       // removed layers / old stretched buffers, freed a few seconds later (the audio thread may still be reading one)
    std::atomic<bool> abortStretch { false };

    // ---- tempo follow: the stretch worker ----
    static constexpr double kNudge = 0.006;                            // within 0.6 % of a buffer's tempo, varispeed is inaudible (about 10 cents)
    struct Worker : juce::Thread
    {
        Worker (HostLooper& o) : juce::Thread ("DubChords loop stretch"), owner (o) {}
        void run() override { while (! threadShouldExit()) { owner.workerTick(); wait (250); } }
        HostLooper& owner;
    };
    Worker worker;
    double seenBpm = 0; int seenN = 0;
    void workerTick()
    {
        const double t = hostBpm.load();
        if (state.load() != Idle || count.load() == 0 || t < 20.0 || t > 400.0) { seenN = 0; return; }
        if (! (std::abs (t / (seenBpm > 0 ? seenBpm : 1.0) - 1.0) < 0.003)) { seenBpm = t; seenN = 0; return; }      // wait until the tempo stands still
        if (++seenN < 2) return;
        std::vector<std::shared_ptr<Layer>> snap; double lb;
        { const juce::ScopedLock sl (lock); for (int i = 0; i < count.load() && i < (int) owned.size(); ++i) snap.push_back (owned[(size_t) i]); lb = loopBeats; }
        for (auto& l : snap)
        {
            if (worker.threadShouldExit() || abortStretch.load()) return;
            const double ob = l->obpm, pb = l->pbpm.load(); if (std::abs (t / pb - 1.0) <= kNudge) continue;
            std::shared_ptr<Buf> nb;
            if (std::abs (t / ob - 1.0) >= 1e-4)                         // not the recorded tempo: make a stretched copy from the original
            {
                nb = std::make_shared<Buf>(); const double spb = sr * 60.0 / t;
                nb->N = juce::jmax (16, (int) std::lround (lb * spb)); nb->spb = spb;
                if (! loopstretch::stretch (l->d[0].data(), l->d[1].data(), l->N, nb->N, sr, nb->d[0], nb->d[1], &abortStretch)) return;
            }
            if (state.load() != Idle || ! (std::abs (hostBpm.load() / t - 1.0) < 0.003)) return;      // the tempo moved on while stretching: start again
            const juce::ScopedLock sl (lock);
            if (std::find (owned.begin(), owned.end(), l) == owned.end()) continue;                    // the layer was undone or cleared meanwhile
            auto old = std::move (l->curOwner); l->curOwner = nb; l->pbpm.store (nb ? t : ob);
            l->cur.store (nb.get(), std::memory_order_release);
            if (old) grave.emplace_back (std::move (old), juce::Time::getMillisecondCounterHiRes());
        }
    }
    std::array<Layer*, (size_t) kMax> slots {};                        // audio thread reads [0, count)
};

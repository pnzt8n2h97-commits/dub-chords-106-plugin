#pragma once
// Looper inside the plugin (the web app's LOOP / + LAYER, but locked to the host's bar grid).
// - Records the instrument's own output (after the effects and master bus) from the next bar line for N bars, plus a 1 s tail
//   that is folded into the start of the loop (so delay / reverb ring across the join, like the web looper).
// - Layers play back after the instrument, indexed by the host's PPQ position, so they stay locked to GarageBand's transport
//   (loop / locate / tempo change follow the host; a tempo change varispeeds the layers). Silent while the transport is stopped.
// - A new layer records the instrument only, never the old layers. Layers are unlimited (memory only: ~1 MB per bar per layer).
// Threads: the message thread calls request / cancel / undo / clear / setLayer; the audio thread calls process.
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

class HostLooper
{
public:
    enum State { Idle = 0, Armed, Recording, Tail };
    enum Msg { MNone = 0, MNeedPlay, MNothing, MHostStopped, MCancelled, MDone };
    struct Layer { std::vector<float> d[2]; int N = 0; std::atomic<float> vol { 1.f }; std::atomic<bool> mute { false }; };

    // status, read by the editor
    std::atomic<int> state { Idle }, count { 0 }, bars { 4 }, msg { 0 }, msgSeq { 0 };
    std::atomic<bool> playing { true }, kindLayer { false };
    std::atomic<float> pos { 0 };
    std::atomic<double> bpm0 { 120 };

    void prepare (double sampleRate) { sr = sampleRate; }

    // ---------------- message thread ----------------
    bool request (int nBars, bool asLayer)
    {
        if (state.load() != Idle) return false;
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
        auto l = std::make_unique<Layer>();
        l->N = juce::jmax (16, (int) std::lround (loopBeats * spb0));
        for (auto& v : l->d) v.assign ((size_t) l->N + (size_t) sr, 0.0f);
        recPtr.store (l.get()); owned.push_back (std::move (l));
        cancelReq.store (false); kindLayer.store (asLayer); say (MNone); pos.store (0);
        state.store (Armed, std::memory_order_release);
        return true;
    }
    void cancel() { if (state.load() == Armed || state.load() == Recording) cancelReq.store (true); }
    void undo()
    {
        if (state.load() != Idle) return;
        purge();
        while ((int) owned.size() > count.load()) { toGrave (std::move (owned.back())); owned.pop_back(); }
        const int c = count.load(); if (c == 0) return;
        count.store (c - 1);                                   // the audio thread stops reading it, the memory is freed a few seconds later
        toGrave (std::move (owned.back())); owned.pop_back();
    }
    void clear()
    {
        if (state.load() != Idle) return;
        purge(); count.store (0);
        for (auto& l : owned) toGrave (std::move (l));
        owned.clear();
    }
    void setLayer (int i, float v, bool m)
    {
        if (i >= 0 && i < count.load() && i < (int) owned.size()) { owned[(size_t) i]->vol.store (juce::jlimit (0.0f, 1.25f, v)); owned[(size_t) i]->mute.store (m); }
    }
    // layers for export (only while idle)
    int numLayers() const { return state.load() == Idle ? juce::jmin (count.load(), (int) owned.size()) : 0; }
    const Layer* layer (int i) const { return owned[(size_t) i].get(); }
    const Layer* layerIfAny (int i) const { return i >= 0 && i < count.load() && i < (int) owned.size() ? owned[(size_t) i].get() : nullptr; }
    double sampleRate() const { return sr; }
    void purge()
    {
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
            const double k = std::ceil ((ppq0 - org) / grid - 1e-9), bPpq = org + k * grid;
            const double di = std::ceil ((bPpq - ppq0) / pps - 1e-6);
            if (di < n) { from = juce::jmax (0, (int) di); recIdx = 0; if (! lay) originPpq = bPpq; st = Recording; state.store (Recording); }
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
            const double ratio = tempo / bpm0.load();
            double p0 = std::fmod (ppq0 - originPpq, loopBeats); if (p0 < 0) p0 += loopBeats;
            p0 *= spb0;
            for (int k = 0; k < cnt; ++k) { Layer* l = slots[(size_t) k]; if (! l->mute.load()) mixIn (l, L, R, n, 0, p0, ratio, l->vol.load()); }
            if (pub && pubAt < n && ! pub->mute.load()) mixIn (pub, L, R, n, pubAt, 0.0, ratio, pub->vol.load());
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
    void mixIn (Layer* l, float* L, float* R, int n, int from, double idx, double ratio, float g)
    {
        const float* a = l->d[0].data(); const float* b = l->d[1].data(); const int N = l->N;
        for (int j = from; j < n; ++j)
        {
            while (idx >= N) idx -= N;
            const int i0 = (int) idx, i1 = i0 + 1 >= N ? 0 : i0 + 1; const float f = (float) (idx - i0);
            L[j] += g * (a[i0] + (a[i1] - a[i0]) * f); R[j] += g * (b[i0] + (b[i1] - b[i0]) * f);
            idx += ratio;
        }
    }
    void toIdle (Msg m) { state.store (Idle, std::memory_order_release); pos.store (0); say (m); }
    void say (Msg m) { msg.store (m); msgSeq.fetch_add (1); }
    void toGrave (std::unique_ptr<Layer> l) { grave.emplace_back (std::move (l), juce::Time::getMillisecondCounterHiRes()); }

    double sr = 48000, spb0 = 24000, loopBeats = 16, originPpq = 0;   // samples per beat at the first recording, loop length in beats, loop start (host PPQ)
    int recIdx = 0;
    std::atomic<Layer*> recPtr { nullptr };
    std::atomic<bool> cancelReq { false }, hostPlaying { false };
    std::atomic<double> hostBpm { 120 }, hostBarBeats { 4 };
    std::vector<std::unique_ptr<Layer>> owned;                         // message thread: every layer (published ones first, then maybe one being recorded)
    std::vector<std::pair<std::unique_ptr<Layer>, double>> grave;      // removed layers, freed a few seconds later (the audio thread may still be reading one)
    std::array<Layer*, (size_t) kMax> slots {};                        // audio thread reads [0, count)
};

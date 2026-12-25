#pragma once
// Looper inside the plugin (the web app's LOOP / + LAYER, but locked to the host's bar grid).
// - Records the instrument's own output (after the effects and master bus) from the next bar line for N bars, plus a 1 s tail
//   that is folded into the start of the loop (so delay / reverb ring across the join, like the web looper).
// - Layers play back after the instrument, indexed by the host's PPQ position, so they stay locked to GarageBand's transport
//   (loop / locate / tempo change follow the host; a tempo change varispeeds the layers). Silent while the transport is stopped.
// - A new layer records the instrument only, never the old layers. Layers are unlimited (memory only: ~1 MB per bar per layer).
// - Recording is written by the host's POSITION (owner 18 Nov: a layer came out "mid measure" in GarageBand): every sample goes to the loop position the host
//   reports, the same way playback reads, so a cycle jump, a locate or a start off the bar line can never shift a layer. A recording is done when every sample
//   of the loop has been written once (or after two loop lengths of playing, if the host kept jumping inside the loop: the unplayed part stays silent).
// - Host cycle (owner 18 Nov: "follow"): if the cycle is on when LOOP is pressed, the loop IS the cycle (its start and length, 1 beat .. 64 bars) instead of N bars.
//   The count-in counts played beats, not positions, so it also works when the cycle jumps back in the middle of it.
// - Tempo follow (time stretch, same pitch): every layer keeps its original recording (at bpm0). When the host tempo has stood still for ~0.5 s
//   and is more than 0.6 % away from the tempo a layer's buffer was made for, a worker thread re-stretches the layer FROM ITS ORIGINAL (WSOLA, LoopStretch.h,
//   port of the web looper) and the audio thread swaps to the new buffer with a 30 ms crossfade. Meanwhile (and for small changes) playback is varispeed,
//   as before. Exports (WAV / STEMS) are the original recordings.
// - MIXER (21 Nov 2026, port of the web loop mixer): every layer goes through its EQ + DJ FILTER (LoopMix.h), then its fader; DELAY / REVERB sends (after
//   the fader) feed one shared tape delay + reverb. The settings come from the page (setStrip); peaks after the fader go back to the page's strip meters.
//   The WAV mix export (renderMix) runs the same chain offline; STEMS stay as recorded.
// Threads: the message thread calls request / cancel / undo / clear / setLayer / setStrip / renderMix; the audio thread calls process.
#include <juce_core/juce_core.h>
#include "LoopStretch.h"
#include "LoopMix.h"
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
        std::vector<float> d[2]; int N = 0; std::atomic<float> vol { 1.f }; std::atomic<bool> mute { false };   std::atomic<bool> btnM { false }, btnS { false };   // mute: silent (M, or another layer's S); btnM / btnS: the page's own M and S buttons, only to give them back to it. d / N: the original recording (at HostLooper::bpm0)
        loopmix::Strip strip;                          // EQ / FILTER / sends (page) + the strip meter's peak
        loopmix::StripDsp dsp;                         // audio thread only
        std::atomic<Buf*> cur { nullptr };            // what plays now (nullptr = the original); owned by curOwner
        double obpm = 120, ospb = 24000;               // the tempo the original was recorded at (a layer added later may differ from the first one) and its samples per beat
        std::atomic<double> pbpm { 0 };               // the tempo cur was made for (the original's tempo when cur is nullptr)
        std::shared_ptr<Buf> curOwner;                // guarded by HostLooper::lock
        Buf* active = nullptr; Buf* prev = nullptr; int xfLeft = 0;   // audio thread only: the swap crossfade
        float songG = 1.0f;                            // audio thread only: ARRANGE's on / off gain
    };

    // status, read by the editor
    std::atomic<double> armTarget { -1.0e30 };   // host ppq where an armed recording will start (a full count-in away); the clicks use it
    std::atomic<double> recOrigin { 0.0 };
    std::atomic<int> state { Idle }, count { 0 }, bars { 4 }, msg { 0 }, msgSeq { 0 };
    std::atomic<bool> playing { true }, kindLayer { false };
    std::atomic<bool> freeClock { false };   // the app on its own (no host): a take does not wait for a host's PLAY, the app runs its clock for it
    bool wantsClock() const { return state.load() != Idle || (playing.load() && count.load() > 0); }   // app on its own: the looper runs the clock only for a take or its own PLAY (owner 4 Dec)
    std::atomic<float> pos { 0 };
    std::atomic<float> playPos { -1 };   // 0..1 through the playing loop (-1 = not playing): the page's waveform playhead
    void setPattern (double origin, double beats) { patOrg = origin; patBeats = beats; }   // audio thread: the running sequencer pattern (beats 0 = none)
    bool cutLive = false, takeDone = false;      // audio thread, set / read by the processor: a pattern plays into this take (fade its ringing out when the loop takes over); the take just ended
    double takeEnd (double ppq, int n, double tempo) const      // host PPQ where the running take ends, once it ends in this block (else never)
    {
        if (state.load() != Recording || recPtr.load()->N - covered > n + 2) return 1.0e30;
        return originPpq + std::ceil ((ppq - originPpq) / loopBeats - 1e-9) * loopBeats;
    }
    void clockReset() { originPpq = 0; songOrg = 0; }                                                    // audio thread: our own clock went back to 0
    void userPlay (bool on) { autoStopped.store (false); playing.store (on); }               // the page's loop PLAY / STOP
    void transport (bool hostPlays, bool inDaw, bool ownRan)                                // audio thread: the host's transport started or stopped
    {
        if (ownRan || ! hostPlays) { const int s = state.load(); if (s == Armed || s == Recording) toIdle (MCancelled); wasPlaying = false; }      // the clock jumps
        if (! inDaw) return;
        if (! hostPlays) { if (playing.load()) { playing.store (false); autoStopped.store (true); } }      // the DAW stopped: the loop stops with it
        else if (autoStopped.exchange (false)) playing.store (true);
    }                                                    // audio thread: the app's own clock went back to 0
    double playingLoop (double& origin) const { origin = originPpq; return wasPlaying && count.load() > 0 ? loopBeats : 0.0; }   // audio thread: length in beats of the loop now running (0 = none)
    std::atomic<double> bpm0 { 120 };
    std::atomic<bool> loopThrow { false };                                        // the page's loop XY THROW strip is held
    std::atomic<int> echoDiv { 2 }, echoMode { 1 }; std::atomic<float> echoFb { .48f }, echoTone { 2600.0f }, echoRet { 1.0f }, echoDw { 0.0f };
    std::atomic<float> echoToRev { .25f }, revSize { .5f }, revTone { .5f }, revRet { 1.0f }, revToDly { 0.0f }, revPre { 0.0f }; std::atomic<int> revType { 0 }; std::atomic<bool> echoSolo { false }, revSolo { false }, anySolo { false };      // the loops' own REVERB return (page's REVERB strip) + echo -> reverb, S on a return
    void takeFxPeaks (float& e, float& r, float& c) { e = fx.epk.exchange (0.0f); r = fx.rpk.exchange (0.0f); c = fx.cpk.exchange (0.0f); }      // the return meters
    // owner 15 Dec, like Logic: every return has a FILTER and its own PRE | POST; the COMP (New York) return; set by the page ('loopEcho' / 'loopRev' / 'loopComp')
    std::atomic<float> echoFlt { 0.0f }, revFlt { 0.0f }, compFlt { 0.0f }, compThr { -31.2f }, compRatio { 8.0f }, compKnee { 0.0f }, compAtt { .01f }, compRel { .15f }, compMk { 2.9f }, compRet { .5f }, compToDly { 0.0f }, compToRev { 0.0f };
    std::atomic<bool> echoSPre { false }, revSPre { false }, compSPre { false }, echoMute { false }, revMute { false }, compMute { false }, compOn { true }, compSolo { false };
    void setReverb (int type, float size, float tone, float damp) { if (type == curType && std::abs (size - curSize) < .001f && std::abs (tone - curTone) < .001f && std::abs (damp - curDamp) < .001f) return; curType = type; curSize = size; curTone = tone; curDamp = damp; fx.setRev (type, size, tone, damp); }      // message thread: a new impulse
    int curType = 0; float curSize = .5f, curTone = .5f, curDamp = 0.0f; std::atomic<float> echoWidth { .85f }, revDw { 0.0f };   // echoRet = RETURN fader, echoDw = DRY / WET knob (-1 = only loops .. +1 = only echo)   // the loops' own ECHO (page's mixer panel); defaults = the loop echo before 14 Dec
    void setDelay (DubDelay::Settings s)       // audio thread, every block: tempo from the synth's settings, the rest is the loops' own ECHO (owner 14 Dec: separate from the synth's delay again)
    {
        s.div = echoDiv.load(); s.divR = 0; s.mode = echoMode.load(); s.fb = echoFb.load(); s.tone = echoTone.load(); s.hp = 180; s.spreadMs = 0; s.width = echoWidth.load();
        { static constexpr double partner[6] = { 3, .75, 1, .75, 2.0 / 3.0, .375 }; s.rBeats = s.mode == 1 ? partner[s.div] : 0; }      // STEREO: the right ear plays a partner rhythm (web LP_ECHO_R, owner 22 Dec)
        fx.setDelay (s, loopThrow.load());
    }

    HostLooper() : worker (*this) {}
    ~HostLooper() { abortStretch.store (true); worker.stopThread (30000); }

    void prepare (double sampleRate, int maxBlock = 4096)
    {
        sr = sampleRate; if (! worker.isThreadRunning()) worker.startThread();
        cap = juce::jmax (512, maxBlock); for (auto* v : { &tL, &tR, &sdL, &sdR, &srL, &srR, &scL, &scR }) v->assign ((size_t) cap, 0.0f);
        fx.prepare (sr, cap); fxTail = 0; mstA.reset(); mstB.reset(); mstG = mstMute.load() ? 0.0f : mstVol.load();
    }

    // ---------------- message thread ----------------
    bool request (int nBars, bool asLayer)
    {
        if (state.load() != Idle) return false;
        const juce::ScopedLock sl (lock);
        purge();
        const int cnt = count.load();
        if (! hostPlaying.load() && ! freeClock.load()) { say (MNeedPlay); return false; }
        if (asLayer ? cnt == 0 : cnt != 0) return false;
        if (cnt >= kMax) return false;
        while ((int) owned.size() > cnt) { toGrave (std::move (owned.back())); owned.pop_back(); }   // a stale, never-published recording
        if (! asLayer)
        {
            bpm0.store (hostBpm.load());
            spb0 = sr * 60.0 / hostBpm.load();
            const double bb = hostBarBeats.load(), c0 = hostCycleStart.load(), c1 = hostCycleEnd.load();
            useCycle = hostCycleOn.load() && c1 - c0 >= 1.0 && c1 - c0 <= 64.0 * bb;
            if (useCycle) { loopBeats = c1 - c0; cycleOrg = c0; bars.store (juce::jmax (1, (int) std::lround (loopBeats / bb))); }
            else          { loopBeats = nBars * bb; bars.store (nBars); }
        }
        auto l = std::make_shared<Layer>();
        l->obpm = hostBpm.load(); l->ospb = sr * 60.0 / l->obpm; l->pbpm.store (l->obpm);
        l->N = juce::jmax (16, (int) std::lround (loopBeats * l->ospb));
        for (auto& v : l->d) v.assign ((size_t) l->N + (size_t) sr, 0.0f);
        cov.assign ((size_t) l->N, 0); beatsLeft = -1.0e30;
        recPtr.store (l.get()); owned.push_back (l);
        deleted.clear();      // a new take: a DELETE can no longer be undone (web lp.del)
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
        if (! deleted.empty())      // the last action was a ⋯ DELETE / UNFREEZE: that layer comes back in its place
        {
            while ((int) owned.size() > count.load()) { toGrave (std::move (owned.back())); owned.pop_back(); }
            auto d = std::move (deleted.back()); deleted.pop_back();
            const int at = juce::jmin (d.second, (int) owned.size());
            owned.insert (owned.begin() + at, std::move (d.first)); publish (at); playing.store (true);
            return;
        }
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
        owned.clear(); deleted.clear();
    }
    // SAVE EVERYTHING (owner 14 Dec): the loop layers into / out of the page's project file. 16-bit PCM, base64, same as the web page writes.
    struct Shelf { std::vector<std::shared_ptr<Layer>> owned; double bpm0 = 120, spb0 = 0, loopBeats = 16; int bars = 4; };
    // dumpLoops: message thread; meta = the page's per-layer extras (tag, solo, notes) merged in by index.
    juce::var dumpLoops (const juce::var& meta)
    {
        return dumpShelf (shelve(), sr, meta);
    }
    static juce::var dumpShelf (const Shelf& s, double sr, const juce::var& meta)      // any thread: a layer's audio never changes once it is a layer
    {
        const int n = (int) s.owned.size(); if (n == 0) return {};
        auto* o = new juce::DynamicObject(); o->setProperty ("bars", s.bars); o->setProperty ("bpm0", s.bpm0); o->setProperty ("period", s.loopBeats * 60.0 / s.bpm0);
        juce::Array<juce::var> ls;
        for (int i = 0; i < n; ++i)
        {
            const Layer& l = *s.owned[(size_t) i]; auto* e = new juce::DynamicObject();
            if (meta.isArray() && i < meta.size()) if (auto* m = meta[i].getDynamicObject()) for (auto& pr : m->getProperties()) e->setProperty (pr.name, pr.value);
            e->setProperty ("sr", sr); e->setProperty ("bpm", l.obpm); e->setProperty ("vol", (double) l.vol.load()); if (! e->hasProperty ("mute")) e->setProperty ("mute", l.mute.load());      // the page knows the MUTE button; the engine's one is also on while another loop is on SOLO
           
            juce::Array<juce::var> eq, fx; for (auto& g : l.strip.eq) eq.add ((double) g.load()); fx.add ((double) l.strip.sendD.load() * 100.0); fx.add ((double) l.strip.sendR.load() * 100.0); fx.add ((double) l.strip.sendC.load() * 100.0); e->setProperty ("pre", l.strip.pre.load());
            e->setProperty ("eq", eq); e->setProperty ("fx", fx); e->setProperty ("flt", (double) l.strip.flt.load());
            for (int ch = 0; ch < 2; ++ch)
            {
                std::vector<int16_t> q ((size_t) l.N); for (int k = 0; k < l.N; ++k) q[(size_t) k] = (int16_t) juce::jlimit (-32768, 32767, (int) std::lround (l.d[ch][(size_t) k] * 32767.0f));
                e->setProperty (ch ? "R" : "L", juce::Base64::toBase64 (q.data(), q.size() * sizeof (int16_t)));
            }
            ls.add (juce::var (e));
        }
        o->setProperty ("layers", ls); return juce::var (o);
    }
    // loadLoops: message thread, only while idle. Replaces every layer with the file's (resampled to this sample rate / loop length).
    bool loadLoops (const juce::var& o)
    {
        const juce::var ls = o.getProperty ("layers", {}); if (state.load() != Idle || ! ls.isArray() || ls.size() == 0) return false;
        const juce::ScopedLock sl (lock);
        purge(); count.store (0); for (auto& l : owned) toGrave (std::move (l)); owned.clear();
        const double b0 = juce::jlimit (20.0, 400.0, (double) o.getProperty ("bpm0", 120.0)); const int nb = juce::jlimit (1, 64, (int) o.getProperty ("bars", 4));
        bpm0.store (b0); spb0 = sr * 60.0 / b0; bars.store (nb); loopBeats = nb * hostBarBeats.load(); useCycle = false;
        int n = 0;
        for (auto& v : *ls.getArray())
        {
            if (n >= kMax) break;
            auto l = std::make_shared<Layer>();
            l->obpm = juce::jlimit (20.0, 400.0, (double) v.getProperty ("bpm", b0)); l->ospb = sr * 60.0 / l->obpm; l->pbpm.store (l->obpm);
            l->N = juce::jmax (16, (int) std::lround (loopBeats * l->ospb));
            bool ok = true;
            for (int ch = 0; ch < 2 && ok; ++ch)
            {
                juce::MemoryOutputStream mo; ok = juce::Base64::convertFromBase64 (mo, v.getProperty (ch ? "R" : "L", {}).toString());
                const int m = (int) (mo.getDataSize() / sizeof (int16_t)); const auto* q = static_cast<const int16_t*> (mo.getData());
                l->d[ch].assign ((size_t) l->N + (size_t) sr, 0.0f);
                if (! ok || m < 2) { ok = false; break; }
                for (int k = 0; k < l->N; ++k)      // the file's samples stretched over this loop length (same tempo and sample rate = a straight copy)
                {
                    const double x = (double) k * m / l->N; const int a = juce::jmin ((int) x, m - 1), b = juce::jmin (a + 1, m - 1); const double f = x - a;
                    l->d[ch][(size_t) k] = (float) ((q[a] * (1.0 - f) + q[b] * f) / 32768.0);
                }
            }
            if (! ok) continue;
            l->vol.store (juce::jlimit (0.0f, 1.25f, (float) (double) v.getProperty ("vol", 1.0))); l->mute.store ((bool) v.getProperty ("mute", false)); l->btnM.store (l->mute.load()); l->btnS.store ((bool) v.getProperty ("solo", false));
            owned.push_back (l); slots[(size_t) n] = l.get(); ++n;
        }
        count.store (n, std::memory_order_release);
        int i = 0;
        for (auto& v : *ls.getArray())
        {
            if (i >= n) break;
            const juce::var eq = v.getProperty ("eq", {}), fx = v.getProperty ("fx", {});
            auto at = [] (const juce::var& a, int k) { return a.isArray() && k < a.size() ? (float) (double) a[k] : 0.0f; };
            setStrip (i++, at (eq, 0), at (eq, 1), at (eq, 2), (float) (double) v.getProperty ("flt", 0.0), at (fx, 0) / 100.0f, at (fx, 1) / 100.0f, at (fx, 2) / 100.0f, (bool) v.getProperty ("pre", false));
        }
        return n > 0;
    }
    // SONGS (24 Dec): the loops put aside and brought back as they are (the same layers, nothing re-coded). Message thread, idle only.
    Shelf shelve()
    {
        const juce::ScopedLock sl (lock); Shelf s; const int n = juce::jmin (count.load(), (int) owned.size());
        s.owned.assign (owned.begin(), owned.begin() + n); s.bpm0 = bpm0.load(); s.spb0 = spb0; s.loopBeats = loopBeats; s.bars = bars.load(); return s;
    }
    bool unshelve (const Shelf& s)      // an empty shelf = no loops
    {
        if (state.load() != Idle) return false;
        const juce::ScopedLock sl (lock);
        purge(); count.store (0); for (auto& l : owned) toGrave (std::move (l)); owned.clear(); deleted.clear();
        if (! s.owned.empty()) { bpm0.store (s.bpm0); spb0 = s.spb0; loopBeats = s.loopBeats; bars.store (s.bars); useCycle = false; }
        owned = s.owned; for (size_t i = 0; i < owned.size(); ++i) slots[i] = owned[i].get();
        count.store ((int) owned.size(), std::memory_order_release); return true;
    }
    // ❄ FREEZE (owner 16 Dec, web freezePattern): a pattern rendered offline (DubChordsProcessor::renderFreeze) becomes layer `at`. Message thread, idle only.
    // The first one sets the loop (its length = the pattern's, and it starts where the running pattern's step 1 is, so it carries on in step);
    // a pattern 2x / 4x / 8x longer than the loop makes the loop that much longer, the layers already there repeat (a loop is periodic, so this is exact).
    // L / R: `beats` long at `tempo`. Returns how many times the loop grew (1 = it did not), 0 = refused.
    int addFrozen (const std::vector<float>& L, const std::vector<float>& R, double beats, double tempo, int at)
    {
        if (state.load() != Idle || L.empty() || L.size() != R.size()) return 0;
        const juce::ScopedLock sl (lock);
        purge();
        while ((int) owned.size() > count.load()) { toGrave (std::move (owned.back())); owned.pop_back(); }
        if ((int) owned.size() >= kMax) return 0;
        int grow = 1;
        if (owned.empty())
        {
            bpm0.store (tempo); spb0 = sr * 60.0 / tempo; loopBeats = beats; useCycle = false;
            bars.store (juce::jmax (1, (int) std::lround (beats / juce::jmax (1.0, hostBarBeats.load()))));
            pendOrigin.store (1);      // the audio thread puts the loop start on the running pattern's step 1
        }
        else if (beats > loopBeats * 1.5)
        {
            grow = (int) std::lround (beats / loopBeats);
            for (auto& o : owned)      // a new layer object (the audio thread may be reading the old one; it goes to the grave)
            {
                auto t = std::make_shared<Layer>(); t->obpm = o->obpm; t->ospb = o->ospb; t->pbpm.store (o->obpm); t->N = o->N * grow;
                for (int ch = 0; ch < 2; ++ch) { t->d[ch].assign ((size_t) t->N + (size_t) sr, 0.0f); for (int k = 0; k < grow; ++k) std::copy (o->d[ch].begin(), o->d[ch].begin() + o->N, t->d[ch].begin() + (long) k * o->N); }
                t->vol.store (o->vol.load()); t->mute.store (o->mute.load()); t->btnM.store (o->btnM.load()); t->btnS.store (o->btnS.load()); copyStrip (o->strip, t->strip);
                toGrave (std::move (o)); o = std::move (t);
            }
            loopBeats *= grow; bars.store (bars.load() * grow);
        }
        auto l = std::make_shared<Layer>();
        l->obpm = tempo; l->ospb = sr * 60.0 / tempo; l->pbpm.store (tempo);
        l->N = juce::jmax (16, (int) std::lround (loopBeats * l->ospb));
        const int n = juce::jmin (l->N, (int) L.size());
        l->d[0].assign ((size_t) l->N + (size_t) sr, 0.0f); l->d[1].assign ((size_t) l->N + (size_t) sr, 0.0f);
        std::copy (L.begin(), L.begin() + n, l->d[0].begin()); std::copy (R.begin(), R.begin() + n, l->d[1].begin());
        at = juce::jlimit (0, (int) owned.size(), at < 0 ? (int) owned.size() : at);
        owned.insert (owned.begin() + at, std::move (l)); deleted.clear();
        publish (grow > 1 ? 0 : at); playing.store (true);
        return grow;
    }
    // the ⋯ menu's DELETE (and UNFREEZE): layer i goes; UNDO brings it back in its place. Message thread, idle only.
    bool removeAt (int i)
    {
        if (state.load() != Idle) return false;
        const juce::ScopedLock sl (lock);
        purge();
        while ((int) owned.size() > count.load()) { toGrave (std::move (owned.back())); owned.pop_back(); }
        if (i < 0 || i >= (int) owned.size()) return false;
        deleted.emplace_back (owned[(size_t) i], i); owned.erase (owned.begin() + i);
        publish (i);
        return true;
    }
    // ARRANGE (web, 22 Dec): the song = which loop sounds on which bar. Each loop gets an on / off gain before its strip, so the mixer keeps working and echo tails ring on.
    // rows[i] = '1' / '0' per bar for layer i; len 0 = no song, every loop plays. Message thread. shortcut: 64 loops x 128 bars (the page's limit is 128 bars); loops above 64 always play.
    void setSong (int len, int loopBars, const juce::StringArray& rows)
    {
        songBars.store (juce::jmax (1, loopBars));
        for (int i = 0; i < kSongRows; ++i)
        {
            uint64_t w[2] = { 0, 0 }; const juce::String r = i < rows.size() ? rows[i] : juce::String();
            for (int b = 0; b < juce::jmin (128, r.length()); ++b) if (r[b] == '1') w[b >> 6] |= uint64_t (1) << (b & 63);
            songBits[i][0].store (w[0]); songBits[i][1].store (w[1]);
        }
        songLen.store (juce::jlimit (0, 128, len));
    }
    void seekSong (int bar) { songSeek.store (juce::jlimit (0, 127, bar)); }      // PLAY SONG / a click on the bar numbers
    std::atomic<float> songPos { -1 };                                            // the bar the song is on (-1 = not playing), for the page's playhead
    double loopLength() const { return count.load() > 0 ? loopBeats : 0.0; }      // message thread: the loop in beats (0 = no loop yet)
    void setLayer (int i, float v, bool m, bool bm = false, bool bs = false)
    {
        const juce::ScopedLock sl (lock);
        if (i >= 0 && i < count.load() && i < (int) owned.size()) { owned[(size_t) i]->vol.store (juce::jlimit (0.0f, 1.25f, v)); owned[(size_t) i]->mute.store (m); owned[(size_t) i]->btnM.store (bm); owned[(size_t) i]->btnS.store (bs); }
    }
    // the mixer strip of layer i (EQ dB LOW / MID / HIGH, FILTER -100..100, sends 0..1)
    void setStrip (int i, float lo, float mid, float hi, float flt, float sd, float sv, float sc = 0.0f, bool pre = false)
    {
        const juce::ScopedLock sl (lock);
        if (i < 0 || i >= (int) owned.size()) return;
        auto& st = owned[(size_t) i]->strip;
        st.eq[0].store (juce::jlimit (-12.0f, 12.0f, lo)); st.eq[1].store (juce::jlimit (-12.0f, 12.0f, mid)); st.eq[2].store (juce::jlimit (-12.0f, 12.0f, hi));
        st.flt.store (juce::jlimit (-100.0f, 100.0f, flt)); st.sendD.store (juce::jlimit (0.0f, 1.0f, sd)); st.sendR.store (juce::jlimit (0.0f, 1.0f, sv)); st.sendC.store (juce::jlimit (0.0f, 1.0f, sc)); st.pre.store (pre);
    }
    // the strip meter: the biggest peak (after the fader) since the last call
    float takePeak (int i) { const juce::ScopedLock sl (lock); return i >= 0 && i < count.load() && i < (int) owned.size() ? owned[(size_t) i]->strip.peak.exchange (0.0f) : 0.0f; }
    // the echo / reverb / comp returns with the live settings, for a render (its reverb is loaded on a background thread: wait for it)
    std::unique_ptr<loopmix::SendFx> offlineFx (int B)
    {
        auto f = std::make_unique<loopmix::SendFx>(); f->ds = fx.ds; f->prepare (sr, B); f->setDelay (fx.ds, false); setFxParams (*f);
        std::vector<float> c0 ((size_t) B, 0.0f), c1 ((size_t) B, 0.0f), cl ((size_t) B), cr ((size_t) B), z0 ((size_t) B, 0.0f), z1 ((size_t) B, 0.0f), z2 ((size_t) B, 0.0f), z3 ((size_t) B, 0.0f), o0 ((size_t) B), o1 ((size_t) B);
        for (int t = 0; t < 600 && f->irLength() == 0; ++t) { std::fill (z2.begin(), z2.end(), 0.0f); std::fill (z3.begin(), z3.end(), 0.0f); std::fill (c0.begin(), c0.end(), 0.0f); std::fill (c1.begin(), c1.end(), 0.0f); f->process (z0.data(), z1.data(), z2.data(), z3.data(), c0.data(), c1.data(), o0.data(), o1.data(), 64, bpm0.load()); juce::Thread::sleep (5); }      // the convolver loads its IR on a background thread
        f->reset();
        return f;
    }
    // WAV of the ARRANGE song (message thread, idle): every loop on its own bars through its strip, the returns once over the whole song, then their tail until it is silent (8 s at most).
    bool renderSong (const juce::StringArray& rows, int loopBars, std::vector<float>& L, std::vector<float>& R)
    {
        if (state.load() != Idle) return false;
        std::vector<std::shared_ptr<Layer>> snap;
        { const juce::ScopedLock sl (lock); for (int i = 0; i < count.load() && i < (int) owned.size(); ++i) snap.push_back (owned[(size_t) i]); }
        int end = 0; for (int i = 0; i < juce::jmin (rows.size(), (int) snap.size()); ++i) end = juce::jmax (end, juce::jmin (128, rows[i].lastIndexOfChar ('1') + 1));
        if (snap.empty() || end == 0) return false;
        const int N = snap[0]->N, B = 2048; const double bar = N / (double) juce::jmax (1, loopBars); const int S = (int) std::lround (end * bar), T = S + (int) (8 * sr);
        L.assign ((size_t) T, 0.0f); R.assign ((size_t) T, 0.0f);
        struct Lane { Layer* l; std::vector<char> on; std::unique_ptr<loopmix::StripDsp> d; float g; }; std::vector<Lane> lanes;
        for (int i = 0; i < juce::jmin (rows.size(), (int) snap.size()); ++i)
        {
            if (snap[(size_t) i]->mute.load() || ! rows[i].containsChar ('1')) continue;
            Lane a { snap[(size_t) i].get(), std::vector<char> ((size_t) end, 0), std::make_unique<loopmix::StripDsp>(), 0.0f };
            for (int b = 0; b < juce::jmin (end, rows[i].length()); ++b) a.on[(size_t) b] = rows[i][b] == '1';
            a.g = a.on[0] ? 1.0f : 0.0f; lanes.push_back (std::move (a));
        }
        if (lanes.empty() || mstMute.load()) return false;
        loopmix::StripDsp mA, mB; const float ms = mst.pre.load() ? 1.0f : mstVol.load(), mD = mst.sendD.load() * ms, mR = mst.sendR.load() * ms, mC = mst.sendC.load() * ms;      // MASTER, like live
        auto f = offlineFx (B); const float step = (float) (1.0 / (.005 * sr)); const double look = .006 * sr;
        std::vector<float> v[8]; for (auto& x : v) x.assign ((size_t) B, 0.0f); std::vector<float> a ((size_t) B), b ((size_t) B);
        for (int o = 0; o < T; o += B)
        {
            const int m = juce::jmin (B, T - o); for (auto& x : v) std::fill (x.begin(), x.end(), 0.0f);
            for (auto& q : lanes)
            {
                const Layer& l = *q.l; bool on = false;
                for (int i = 0; i < m; ++i)
                {
                    const int t = o + i; if ((i & 15) == 0) on = t + look < S && q.on[(size_t) juce::jmin (end - 1, (int) ((t + look) / bar))];
                    q.g = juce::jlimit (0.0f, 1.0f, q.g + (on ? step : -step)); const int k = t % N;
                    a[(size_t) i] = k < l.N ? l.d[0][(size_t) k] * q.g : 0.0f; b[(size_t) i] = k < l.N ? l.d[1][(size_t) k] * q.g : 0.0f;
                }
                q.d->process (l.strip, sr, a.data(), b.data(), m, false);
                const float vol = l.vol.load(), sg = l.strip.pre.load() ? 1.0f : vol, sd = l.strip.sendD.load() * sg, sv = l.strip.sendR.load() * sg, sc = l.strip.sendC.load() * sg;
                for (int i = 0; i < m; ++i)
                {
                    const size_t z = (size_t) i; const float x = a[z], y = b[z];
                    v[0][z] += x * sd; v[1][z] += y * sd; v[2][z] += x * sv; v[3][z] += y * sv; v[4][z] += x * sc; v[5][z] += y * sc; v[6][z] += x * vol; v[7][z] += y * vol;
                }
            }
            if (mD > 0 || mR > 0 || mC > 0)
            {
                a = v[6]; b = v[7]; mB.process (mst, sr, a.data(), b.data(), m, false);
                for (size_t z = 0; z < (size_t) m; ++z) { v[0][z] += a[z] * mD; v[1][z] += b[z] * mD; v[2][z] += a[z] * mR; v[3][z] += b[z] * mR; v[4][z] += a[z] * mC; v[5][z] += b[z] * mC; }
            }
            f->process (v[0].data(), v[1].data(), v[2].data(), v[3].data(), v[4].data(), v[5].data(), v[6].data(), v[7].data(), m, bpm0.load());
            mA.process (mst, sr, v[6].data(), v[7].data(), m, false);
            std::copy (v[6].begin(), v[6].begin() + m, L.begin() + o); std::copy (v[7].begin(), v[7].begin() + m, R.begin() + o);
        }
        float pk = 0; for (int i = 0; i < T; ++i) pk = juce::jmax (pk, std::abs (L[(size_t) i]), std::abs (R[(size_t) i]));
        int e = T; while (e > S && std::abs (L[(size_t) e - 1]) < pk * 3e-4f && std::abs (R[(size_t) e - 1]) < pk * 3e-4f) --e;
        L.resize ((size_t) e); R.resize ((size_t) e); return true;
    }
    // WAV mix export (message thread, idle): every audible layer through its EQ / FILTER (two loops in, the second out, so the filters are already running
    // at the seam), times its fader; the sends through a fresh delay + reverb over three loops, the last one out (the tails wrap round like they do live).
    bool renderMix (std::vector<float>& L, std::vector<float>& R)
    {
        if (state.load() != Idle) return false;
        std::vector<std::shared_ptr<Layer>> snap;
        { const juce::ScopedLock sl (lock); for (int i = 0; i < count.load() && i < (int) owned.size(); ++i) snap.push_back (owned[(size_t) i]); }
        if (snap.empty()) return false;
        const int N = snap[0]->N; const int B = 2048; L.assign ((size_t) N, 0.0f); R.assign ((size_t) N, 0.0f);
        std::vector<float> DL ((size_t) N, 0.0f), DR ((size_t) N, 0.0f), RL ((size_t) N, 0.0f), RR ((size_t) N, 0.0f), CL ((size_t) N, 0.0f), CR ((size_t) N, 0.0f), a ((size_t) 2 * N), b ((size_t) 2 * N);
        bool any = false, sends = false;
        for (auto& l : snap)
        {
            if (l->mute.load()) continue; any = true; const float v = l->vol.load();
            for (int i = 0; i < 2 * N; ++i) { const int k = (i % N) < l->N ? i % N : 0; a[(size_t) i] = l->d[0][(size_t) k]; b[(size_t) i] = l->d[1][(size_t) k]; }
            loopmix::StripDsp d; for (int o = 0; o < 2 * N; o += B) d.process (l->strip, sr, a.data() + o, b.data() + o, juce::jmin (B, 2 * N - o), false);
            const float sg = l->strip.pre.load() ? 1.0f : v, sd = l->strip.sendD.load() * sg, sv = l->strip.sendR.load() * sg, sc = l->strip.sendC.load() * sg; sends = sends || sd > 0 || sv > 0 || sc > 0;      // PRE sends ignore the fader
            for (int i = 0; i < N; ++i)
            {
                const float x = a[(size_t) (N + i)], y = b[(size_t) (N + i)];
                L[(size_t) i] += x * v; R[(size_t) i] += y * v; DL[(size_t) i] += x * sd; DR[(size_t) i] += y * sd; RL[(size_t) i] += x * sv; RR[(size_t) i] += y * sv; CL[(size_t) i] += x * sc; CR[(size_t) i] += y * sc;
            }
        }
        if (! any || mstMute.load()) return false;
        // MASTER, like live: its sends hear the loops, then the whole mix goes through its EQ / FILTER (its fader is undone by the -1 dB peak). Twice round: the filters are already running at the loop start
        auto master = [&] (std::vector<float>& x, std::vector<float>& y) { loopmix::StripDsp d; auto p = x, q = y; for (int t = 0; t < 2; ++t) { x = p; y = q; for (int o = 0; o < N; o += B) d.process (mst, sr, x.data() + o, y.data() + o, juce::jmin (B, N - o), false); } };
        if (mstSends())
        {
            auto x = L, y = R; master (x, y); const float s = mst.pre.load() ? 1.0f : mstVol.load(), sd = mst.sendD.load() * s, sv = mst.sendR.load() * s, sc = mst.sendC.load() * s; sends = true;
            for (size_t i = 0; i < (size_t) N; ++i) { DL[i] += x[i] * sd; DR[i] += y[i] * sd; RL[i] += x[i] * sv; RR[i] += y[i] * sv; CL[i] += x[i] * sc; CR[i] += y[i] * sc; }
        }
        if (sends)
        {
            auto f = offlineFx (B); std::vector<float> cl ((size_t) B), cr ((size_t) B);
            std::vector<float> dl ((size_t) B), dr ((size_t) B), rl ((size_t) B), rr ((size_t) B), ol ((size_t) B), orr ((size_t) B);
            for (int pass = 0; pass < 3; ++pass)
                for (int o = 0; o < N; o += B)
                {
                    const int m = juce::jmin (B, N - o);
                    for (int i = 0; i < m; ++i) { dl[(size_t) i] = DL[(size_t) (o + i)]; dr[(size_t) i] = DR[(size_t) (o + i)]; rl[(size_t) i] = RL[(size_t) (o + i)]; rr[(size_t) i] = RR[(size_t) (o + i)]; cl[(size_t) i] = CL[(size_t) (o + i)]; cr[(size_t) i] = CR[(size_t) (o + i)]; ol[(size_t) i] = orr[(size_t) i] = 0.0f; }
                    f->process (dl.data(), dr.data(), rl.data(), rr.data(), cl.data(), cr.data(), ol.data(), orr.data(), m, bpm0.load());
                    if (pass == 2) for (int i = 0; i < m; ++i) { L[(size_t) (o + i)] += ol[(size_t) i]; R[(size_t) (o + i)] += orr[(size_t) i]; }
                }
        }
        master (L, R);
        return true;
    }
    // layers for export (only while idle)
    int numLayers() const { return state.load() == Idle ? juce::jmin (count.load(), (int) owned.size()) : 0; }
    const Layer* layer (int i) const { return owned[(size_t) i].get(); }
    const Layer* layerIfAny (int i) const { return i >= 0 && i < count.load() && i < (int) owned.size() ? owned[(size_t) i].get() : nullptr; }
    double sampleRate() const { return sr; }
    // mixer waveform (owner 4 Dec 2026): nb peaks (0..1) of layer i as recorded, the loudest of L / R in each slice. Message thread, published layers only (never written again).
    std::vector<float> wave (int i, int nb = 200) const
    {
        std::vector<float> w ((size_t) nb, 0.0f); const Layer* l = layerIfAny (i); if (l == nullptr || l->N <= 0) return w;
        for (int k = 0; k < nb; ++k)
        {
            float m = 0; const int e = (int) ((int64_t) (k + 1) * l->N / nb);
            for (int s = (int) ((int64_t) k * l->N / nb); s < e; ++s) m = juce::jmax (m, std::abs (l->d[0][(size_t) s]), std::abs (l->d[1][(size_t) s]));
            w[(size_t) k] = m;
        }
        return w;
    }
    void purge()
    {
        const juce::ScopedLock sl (lock);
        const double now = juce::Time::getMillisecondCounterHiRes();
        for (size_t i = grave.size(); i-- > 0;) if (now - grave[i].second > 4000.0) grave.erase (grave.begin() + (long) i);
    }

    // ---------------- audio thread ----------------
    // L / R hold the instrument's output for this block; the looper records it, then adds the layers.
    // cycleOn / cyc0 / cyc1: the host's cycle (loop) region in PPQ, if it reports one.
    // MASTER (owner 24 Dec): everything you hear, the synth and drums you play AND the loops, goes through one last strip. Recording takes the sound before it, so it is never in a loop.
    void process (float* L, float* R, int n, double ppq0, double tempo, double barBeats, bool hostPlay, bool cycleOn = false, double cyc0 = 0, double cyc1 = 0)
    {
        ceil = false; processLoops (L, R, n, ppq0, tempo, barBeats, hostPlay, cycleOn, cyc0, cyc1);
        mstA.process (mst, sr, L, R, n);
        const float want = mstMute.load() ? 0.0f : mstVol.load();
        if (mstG != 1.0f || want != 1.0f)
        {
            const float a = 1.0f - (float) std::exp (-1.0 / (sr * .005));      // 5 ms: no click, no zipper
            for (int j = 0; j < n; ++j) { mstG += (want - mstG) * a; L[j] *= mstG; R[j] *= mstG; }
            if (std::abs (mstG - want) < 1.0e-5f) mstG = want;
        }
        float pk = 0; const bool soft = ceil || ! mstA.flat || mstG != 1.0f;
        for (int j = 0; j < n; ++j)
            for (float* x : { &L[j], &R[j] })
            {
                const float a = std::abs (*x); if (soft && a > 0.9f) *x = std::copysign (0.9f + 0.1f * std::tanh ((a - 0.9f) * 10.0f), *x);      // many layers add up: soft ceiling above 0.9
                pk = juce::jmax (pk, a);
            }
        if (pk > mst.peak.load (std::memory_order_relaxed)) mst.peak.store (pk, std::memory_order_relaxed);
    }
    // MASTER's DELAY / REVERB / COMP sends: the synth + loops through a copy of its EQ / FILTER, never the returns (no feedback). Adds to the send buses; true = something went in.
    bool mstSend (const float* L, const float* R, int n)
    {
        const float s = mstMute.load() ? 0.0f : mst.pre.load() ? 1.0f : mstVol.load(), sd = mst.sendD.load() * s, sv = mst.sendR.load() * s, sc = mst.sendC.load() * s;
        if (sd <= 0 && sv <= 0 && sc <= 0) return false;
        std::copy (L, L + n, tL.begin()); std::copy (R, R + n, tR.begin()); mstB.process (mst, sr, tL.data(), tR.data(), n);
        float pk = 0;
        for (int j = 0; j < n; ++j)
        {
            const size_t z = (size_t) j; const float a = tL[z], b = tR[z]; pk = juce::jmax (pk, std::abs (a), std::abs (b));
            sdL[z] += a * sd; sdR[z] += b * sd; srL[z] += a * sv; srR[z] += b * sv; scL[z] += a * sc; scR[z] += b * sc;
        }
        return pk > 1.0e-5f;
    }
    // the page's MASTER strip as JSON: eq [LOW, MID, HIGH] dB, flt, fx [DELAY, REVERB, COMP] %, vol, mute, pre; {} = flat
    void setMaster (const juce::var& v)
    {
        auto at = [&v] (const char* k, int i, float lo, float hi) { const juce::var a = v.getProperty (k, {}); const float x = a.isArray() && i < a.size() ? (float) (double) a[i] : 0.0f; return std::isfinite (x) ? juce::jlimit (lo, hi, x) : 0.0f; };
        for (int k = 0; k < 3; ++k) mst.eq[k].store (at ("eq", k, -12, 12));
        mst.sendD.store (at ("fx", 0, 0, 100) / 100.0f); mst.sendR.store (at ("fx", 1, 0, 100) / 100.0f); mst.sendC.store (at ("fx", 2, 0, 100) / 100.0f);
        mst.flt.store (juce::jlimit (-100.0f, 100.0f, (float) (double) v.getProperty ("flt", 0.0))); mst.pre.store ((bool) v.getProperty ("pre", false));
        mstVol.store (juce::jlimit (0.0f, 1.25f, (float) (double) v.getProperty ("vol", 1.0))); mstMute.store ((bool) v.getProperty ("mute", false));
    }
    bool mstSends() const { return mst.sendD.load() > 0 || mst.sendR.load() > 0 || mst.sendC.load() > 0; }
    loopmix::Strip mst; std::atomic<float> mstVol { 1.0f }; std::atomic<bool> mstMute { false };
    loopmix::StripDsp mstA, mstB; float mstG = 1.0f; bool ceil = false;

    void processLoops (float* L, float* R, int n, double ppq0, double tempo, double barBeats, bool hostPlay, bool cycleOn, double cyc0, double cyc1)
    {
        hostBpm.store (tempo); hostBarBeats.store (barBeats); hostPlaying.store (hostPlay);
        hostCycleOn.store (cycleOn); hostCycleStart.store (cyc0); hostCycleEnd.store (cyc1);
        int st = state.load (std::memory_order_acquire);
        if (pendOrigin.exchange (0)) { originPpq = patBeats > 0 ? patOrg : 0.0; recOrigin.store (originPpq); waitStart = false; }      // first FROZEN layer: from the pattern's step 1 (no pattern running: the clock's 0)
        if (st != Idle && cancelReq.exchange (false) && st != Tail) { toIdle (MCancelled); st = Idle; }
        if (! hostPlay)
        {
            playPos.store (-1.0f);
            if (st == Armed || st == Recording) toIdle (MHostStopped);
            else if (st == Tail) { fold (recIdx - recPtr.load()->N); toIdle (MDone); }
            wasPlaying = false; liveGain (L, R, n);
            ringOut (L, R, n, tempo);
            return;
        }
        const int cnt = count.load (std::memory_order_acquire);
        const double pps = tempo / 60.0 / sr; const bool began = ! wasPlaying;
        int from = 0, pubAt = -1; Layer* pub = nullptr; double pubBeats = 0.0;

        // PLAY ALWAYS GOES BACK TO 1 (owner 18 Nov: the loop "resumed" mid phrase when GarageBand played from elsewhere): when the host starts playing,
        // or jumps while playing (a locate, NOT the cycle wrapping round), the phrase starts again from its beginning at the bar line where playback
        // starts (the next one if it starts inside a bar; silent until then). All layers move together, so they never slide against each other.
        {
            bool restart = ! wasPlaying;
            if (wasPlaying && std::abs (ppq0 - lastEnd) > 0.05)
            {
                const bool wrap = cycleOn && cyc1 > cyc0 && lastEnd >= cyc1 - 0.05 && std::abs (ppq0 - (lastEnd - (cyc1 - cyc0))) < 0.05;
                if (! wrap) restart = true;
            }
            wasPlaying = true; lastEnd = ppq0 + n * pps;
            if (restart && cnt > 0 && freeClock.load()) waitStart = false;      // the app on its own: PLAY keeps the loop's place on its clock (web lpPlayLayer)
            else if (restart && cnt > 0)
            {
                if (st == Recording) { toIdle (MCancelled); st = Idle; }       // a locate in the middle of a layer: that take is dropped
                if (st == Idle || st == Armed)
                {
                    const double bb = barBeats > 0 ? barBeats : 4.0;
                    originPpq = std::ceil ((ppq0 - 1e-3) / bb) * bb; recOrigin.store (originPpq);
                    waitStart = ppq0 < originPpq - 1e-9;
                    if (st == Armed) beatsLeft = -1.0e30;                          // an armed layer counts in to the new phrase start
                }
            }
            if (restart) songOrg = originPpq;                                      // a song starts at its bar 1 with the phrase
        }
        const int sLen = songLen.load(); const double sBar = loopBeats / songBars.load();      // beats in one bar of the song
        if (const int to = songSeek.load(); to >= 0 && cnt > 0 && st == Idle && sBar > 0)
        {   // at once when the app is on its own; with a pattern or a DAW running, on the next bar line so everything stays together
            const bool grid = ! freeClock.load() || patBeats > 0;
            double at = ppq0; if (grid) { double d = std::fmod (ppq0 - originPpq, sBar); if (d < 0) d += sBar; at = ppq0 + (d < 1e-6 ? 0.0 : sBar - d); }
            if (grid ? at < ppq0 + n * pps : began || songDip) { originPpq = songOrg = at - to * sBar; recOrigin.store (originPpq); waitStart = false; songDip = false; songSeek.store (-1); for (int k = 0; k < cnt; ++k) slots[(size_t) k]->songG = 0; }
            else if (! grid) songDip = true;      // one block to fade out, then it jumps: no click
        }
        songPos.store (sLen > 0 && playing.load() && cnt > 0 ? (float) (wrapSong ((ppq0 - songOrg) / sBar, sLen)) : -1.0f);

        if (st == Armed)
        {
            // the loop start (first loop: the next bar line, or the cycle start when following the cycle; a layer: the loop start), at least a full
            // four-beat count-in away, like the web. Counted in played beats, so a cycle jump during the count-in does not move it.
            const bool lay = kindLayer.load();
            const bool pat = ! lay && ! useCycle && freeClock.load() && patBeats > 0;      // web lpStart: the first loop starts on the pattern's step 1
            const double grid = (lay || useCycle) ? loopBeats : pat ? patBeats : barBeats, org = lay ? originPpq : useCycle ? cycleOrg : pat ? patOrg : 0.0;
            if (beatsLeft < -1.0e29)
            {
                double p = std::fmod (ppq0 - org, grid); if (p < 0) p += grid;
                double left = grid - p; if (left > grid - 1e-6) left = 0.0;
                while (left < 4.1) left += grid;
                beatsLeft = left;
            }
            armTarget.store (ppq0 + beatsLeft);                                 // in this block's PPQ: the count-in clicks use it
            const double di = std::ceil (beatsLeft / pps - 1e-6);
            if (di < n)
            {
                from = juce::jmax (0, (int) di);
                if (! lay) { const double sp = ppq0 + from * pps; originPpq = org + std::round ((sp - org) / grid) * grid; }
                recOrigin.store (originPpq); recIdx = 0; lastIdx = -1; covered = 0; recBeats = 0.0;
                st = Recording; state.store (Recording);
            }
            else beatsLeft -= n * pps;
        }
        if (st == Recording || st == Tail)
        {
            Layer* r = recPtr.load(); const int N = r->N, total = N + (int) sr;
            const double spb = r->ospb;
            for (int j = from; j < n; ++j)
            {
                if (st == Recording)
                {
                    double lp = std::fmod (ppq0 + j * pps - originPpq, loopBeats); if (lp < 0) lp += loopBeats;      // where the host is in the loop
                    int idx = (int) std::floor (lp * spb + 0.5); if (idx >= N) idx -= N;
                    if (lastIdx >= 0 && (idx - lastIdx + N) % N == 2) put (r, (lastIdx + 1) % N, L[j], R[j]);       // rounding skipped one sample
                    put (r, idx, L[j], R[j]); lastIdx = idx; recBeats += pps;
                    if (covered >= N || recBeats >= 2.0 * loopBeats)
                    {
                        float pk = 0; for (int i = 0; i < N; ++i) pk = juce::jmax (pk, std::abs (r->d[0][(size_t) i]), std::abs (r->d[1][(size_t) i]));
                        if (pk < 1e-3f) { toIdle (MNothing); st = Idle; break; }
                        slots[(size_t) cnt] = r; count.store (cnt + 1, std::memory_order_release);   // it plays from the next sample on
                        pub = r; pubAt = j + 1; pubBeats = std::fmod (lp + pps, loopBeats);
                        st = Tail; state.store (Tail); recIdx = N;
                        countAtEnd = noteCounter ? noteCounter->load() : 0;
                        takeDone = true; if (cutLive) { liveCut = true; liveFrom = j + 1; }
                    }
                }
                else
                {
                    r->d[0][(size_t) recIdx] = L[j]; r->d[1][(size_t) recIdx] = R[j]; ++recIdx;     // the 1 s tail, in time order
                    if (recIdx >= total) { fold ((int) sr); toIdle (MDone); st = Idle; break; }
                }
            }
            if (st == Recording) pos.store ((float) covered / (float) N);
            else if (st == Tail) pos.store (1.0f);
        }
        else pos.store (0.0f);
        liveGain (L, R, n);

        if (playing.load() && (cnt > 0 || pub))
        {
            int m0 = 0;                                                    // after a restart inside a bar: silent until the phrase starts
            if (waitStart) { const double d = (originPpq - ppq0) / pps; if (d >= n) m0 = n; else { m0 = juce::jmax (0, (int) std::ceil (d - 1e-6)); waitStart = false; } }
            double p0 = std::fmod (ppq0 + m0 * pps - originPpq, loopBeats); if (p0 < 0) p0 += loopBeats;      // beats into the loop at sample m0
            const bool canMix = n <= cap; bool anySend = false;
            if (canMix) for (auto* v : { &sdL, &sdR, &srL, &srR, &scL, &scR }) std::fill (v->begin(), v->begin() + n, 0.0f);
            auto one = [&] (Layer* l, int row, int from, double beats)      // one layer: its buffer -> EQ + FILTER -> fader -> out, and into the sends
            {
                if (l->mute.load()) return;
                const float g = l->vol.load();
                if (! canMix) { mixLayer (l, L, R, n, from, beats, pps, g); return; }      // a block bigger than prepared for: no mixer this block
                std::fill (tL.begin(), tL.begin() + n, 0.0f); std::fill (tR.begin(), tR.begin() + n, 0.0f);
                mixLayer (l, tL.data(), tR.data(), n, from, beats, pps, 1.0f);
                songGate (l, row, from, n, ppq0, pps, sBar, sLen);
                l->dsp.process (l->strip, sr, tL.data(), tR.data(), n);
                const float sg = l->strip.pre.load (std::memory_order_relaxed) ? 1.0f : g, sd = l->strip.sendD.load (std::memory_order_relaxed) * sg, sv = l->strip.sendR.load (std::memory_order_relaxed) * sg, sc = l->strip.sendC.load (std::memory_order_relaxed) * sg; float pk = 0;      // PRE: the sends ignore the fader
                const float dry = anySolo.load (std::memory_order_relaxed) ? 0.0f : 1.0f;      // owner 15 Dec: no DRY / WET, the returns are 100 % wet; a soloed return = only the effects      // DRY / WET: right fades the loops' own sound, their sends stay
                for (int j = 0; j < n; ++j)
                {
                    const float a = tL[(size_t) j] * g, b = tR[(size_t) j] * g; L[j] += a * dry; R[j] += b * dry; pk = juce::jmax (pk, std::abs (a), std::abs (b));
                    if (sd > 0) { sdL[(size_t) j] += tL[(size_t) j] * sd; sdR[(size_t) j] += tR[(size_t) j] * sd; }
                    if (sv > 0) { srL[(size_t) j] += tL[(size_t) j] * sv; srR[(size_t) j] += tR[(size_t) j] * sv; }
                    if (sc > 0) { scL[(size_t) j] += tL[(size_t) j] * sc; scR[(size_t) j] += tR[(size_t) j] * sc; }
                }
                if (pk > l->strip.peak.load (std::memory_order_relaxed)) l->strip.peak.store (pk, std::memory_order_relaxed);
                anySend = anySend || sd > 0 || sv > 0 || sc > 0;
            };
            playPos.store (m0 < n ? (float) (p0 / loopBeats) : -1.0f);
            if (m0 < n) for (int k = 0; k < cnt; ++k) one (slots[(size_t) k], k, m0, p0);
            if (pub && pubAt < n) one (pub, cnt, pubAt, pubBeats);
            if (canMix)
            {
                anySend = mstSend (L, R, n) || anySend;
                if (anySend) fxTail = 1;      // something is sent: the effects run
                if (fxTail > 0) runFx (L, R, n, tempo, anySend);
            }
            ceil = true;
        }
        else { playPos.store (-1.0f); ringOut (L, R, n, tempo); }
    }

    // The loop took over from the pattern: what still rings from the pattern (long notes, echoes) is in the loop too, so it fades out in 5 ms; the next note opens the live sound again.
    void liveGain (float* L, float* R, int n)
    {
        if (liveCut && liveFrom == 0 && noteCounter && noteCounter->load() != countAtEnd) liveCut = false;
        if (! liveCut && liveG >= 1.0f) return;
        const float step = (float) (1.0 / ((liveCut ? .005 : .001) * sr));
        for (int j = liveFrom; j < n; ++j) { liveG = liveCut ? juce::jmax (0.0f, liveG - step) : juce::jmin (1.0f, liveG + step); L[j] *= liveG; R[j] *= liveG; }
        liveFrom = 0;
    }
    void ringOut (float* L, float* R, int n, double tempo)      // loops stopped: the ECHO / reverb keep ringing out like the website (owner 15 Dec)
    {
        if (n > cap || (fxTail <= 0 && ! mstSends())) return;
        for (auto* v : { &sdL, &sdR, &srL, &srR, &scL, &scR }) std::fill (v->begin(), v->begin() + n, 0.0f);
        const bool s = mstSend (L, R, n); if (s) fxTail = 1;      // the synth alone into MASTER's sends
        if (fxTail > 0) runFx (L, R, n, tempo, s);
    }
    void runFx (float* L, float* R, int n, double tempo, bool sending)      // echo + reverb; like Logic / Ableton (and the website) they ring until they are really silent
    {
        fx.ret = echoRet.load();      // RETURN fader x DRY / WET (left fades the echo)
        { const bool as = anySolo.load(); fx.eOut = as && ! echoSolo.load() ? 0.0f : 1.0f; fx.rOut = as && ! revSolo.load() ? 0.0f : 1.0f; }
        fx.d2r = echoToRev.load(); fx.r2d = revToDly.load() * .5f; fx.rret = revRet.load(); fx.preMs = revPre.load();
        setFxParams (fx);
        fx.process (sdL.data(), sdR.data(), srL.data(), srR.data(), scL.data(), scR.data(), L, R, n, tempo);
        float pk = 0; for (int j = 0; j < n; ++j) pk = juce::jmax (pk, std::abs (fx.yL[(size_t) j]) + std::abs (fx.yR[(size_t) j]), std::abs (srL[(size_t) j]) + std::abs (srR[(size_t) j]), std::abs (scL[(size_t) j]) + std::abs (scR[(size_t) j]));
        if (sending || pk > 1.0e-5f) quiet = 0; else quiet += n;      // -100 dB
        if (quiet > (int) (sr * 4.0)) fxTail = 0;      // 4 s of real silence (longer than the longest echo gap): switch the effects off to save CPU
    }
    int quiet = 0;
    void setFxParams (loopmix::SendFx& f)      // the returns' FILTER / PRE / COMP settings into an effects set (live, or the WAV export's own copy)
    {
        f.eFlt = echoFlt.load(); f.rFlt = revFlt.load(); f.cFlt = compFlt.load(); f.ePre = echoSPre.load(); f.rPre = revSPre.load(); f.cPre = compSPre.load();
        f.eMute = echoMute.load(); f.rMute = revMute.load(); f.cMute = compMute.load(); f.cOn = compOn.load();
        f.cThr = compThr.load(); f.cRatio = compRatio.load(); f.cKnee = compKnee.load(); f.cAtt = compAtt.load(); f.cRel = compRel.load(); f.cMk = compMk.load();
        f.cRet = compRet.load(); f.c2d = compToDly.load(); f.c2r = compToRev.load(); { const bool as = anySolo.load(); f.cOut = as && ! compSolo.load() ? 0.0f : 1.0f; }
    }

private:
    static constexpr int kSongRows = 64; std::atomic<uint64_t> songBits[kSongRows][2] {}; std::atomic<int> songLen { 0 }, songBars { 4 }, songSeek { -1 };
    double songOrg = 0; bool songDip = false;      // audio thread: host PPQ of the song's bar 1; fading out before a jump
    static constexpr int kMax = 1024;
public:
    const std::atomic<uint64_t>* noteCounter = nullptr;   // DubSynth::notesStarted (set by the processor)
private:
    uint64_t countAtEnd = 0;
    bool liveCut = false; int liveFrom = 0; float liveG = 1.0f;      // audio thread: liveGain
    void fold (int tailLen)
    {
        Layer* r = recPtr.load(); const int N = r->N; if (tailLen <= 0) return;
        if (liveCut || (noteCounter && noteCounter->load() != countAtEnd)) return;   // (the pattern was playing into the take: its ringing is at the loop's start already) notes kept starting after the end: that is the next bar of music, not a tail (folding it would double the start)
        for (int ch = 0; ch < 2; ++ch) for (int k = 0; k < tailLen; ++k) r->d[ch][(size_t) (k % N)] += r->d[ch][(size_t) (N + k)];   // the tail rings into the start of the loop
    }
    // plays one layer from sample `from` of the block; beats = position in the loop (in beats) at that sample. Reads its current buffer (stretched or the original);
    static double wrapSong (double b, int len) { b = std::fmod (b, (double) len); return b < 0 ? b + len : b; }
    // the loop's on / off gain over tL / tR: 5 ms ramps that end right before the bar line, so the first hit of a bar is whole
    void songGate (Layer* l, int row, int from, int n, double ppq0, double pps, double barB, int len)
    {
        const bool song = len > 0 && row < kSongRows; if (! song && ! songDip && l->songG >= 1.0f) return;
        const float step = (float) (1.0 / (.005 * sr)); const double look = .006 * sr * pps; float g = l->songG; bool on = true;
        for (int j = from; j < n; ++j)
        {
            if (((j - from) & 15) == 0)
            {
                on = ! songDip;
                if (on && song) { const int b = juce::jlimit (0, len - 1, (int) wrapSong ((ppq0 + j * pps + look - songOrg) / barB, len)); on = (songBits[row][b >> 6].load (std::memory_order_relaxed) >> (b & 63)) & 1; }
            }
            g = juce::jlimit (0.0f, 1.0f, g + (on ? step : -step));
            tL[(size_t) j] *= g; tR[(size_t) j] *= g;
        }
        l->songG = g;
    }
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

    loopmix::SendFx fx; int cap = 4096, fxTail = 0; std::vector<float> tL, tR, sdL, sdR, srL, srR, scL, scR;   // mixer: shared sends + scratch (audio thread)
    double patOrg = 0, patBeats = 0;
    std::atomic<bool> autoStopped { false };
    double sr = 48000, spb0 = 24000, loopBeats = 16, originPpq = 0;   // samples per beat at the first recording, loop length in beats, loop start (host PPQ)
    int recIdx = 0;
    // position-based recording (audio thread; cov is sized by request before Armed is published)
    void put (Layer* r, int i, float a, float b)
    {
        r->d[0][(size_t) i] = a; r->d[1][(size_t) i] = b;
        if (! cov[(size_t) i]) { cov[(size_t) i] = 1; ++covered; }
    }
    std::vector<uint8_t> cov; int covered = 0, lastIdx = -1; double recBeats = 0, beatsLeft = -1.0e30;
    bool useCycle = false; double cycleOrg = 0;                        // the loop follows the host cycle (set by request for the first loop)
    bool wasPlaying = false, waitStart = false; double lastEnd = -1.0e30;   // play-restart detection (audio thread)
    std::atomic<bool> hostCycleOn { false };
    std::atomic<double> hostCycleStart { 0 }, hostCycleEnd { 0 };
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
    std::vector<std::pair<std::shared_ptr<Layer>, int>> deleted;       // ⋯ DELETE / UNFREEZE, newest last, for UNDO (guarded by lock)
    std::atomic<int> pendOrigin { 0 };                                  // 1 = the first frozen layer: the audio thread sets the loop start
    // owned changed from index `from` on: the audio thread first stops reading there, then gets the new list (message thread, lock held)
    void publish (int from)
    {
        count.store (juce::jmin (from, count.load()), std::memory_order_release);
        for (size_t k = 0; k < owned.size(); ++k) slots[k] = owned[k].get();
        count.store ((int) owned.size(), std::memory_order_release);
    }
    static void copyStrip (const loopmix::Strip& a, loopmix::Strip& b)
    {
        for (int k = 0; k < 3; ++k) b.eq[(size_t) k].store (a.eq[(size_t) k].load());
        b.flt.store (a.flt.load()); b.sendD.store (a.sendD.load()); b.sendR.store (a.sendR.load()); b.sendC.store (a.sendC.load()); b.pre.store (a.pre.load());
    }
};

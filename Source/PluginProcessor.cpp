#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "PresetData.h"

using namespace DubParams;

DubChordsProcessor::DubChordsProcessor (bool offline)
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "DubChords", DubParams::createLayout())
{
   #if JUCE_WINDOWS
    constexpr bool shared = false;      // Windows: one program per MIDI device; the plugin must not take the keyboard from the DAW
   #else
    constexpr bool shared = true;
   #endif
    {   const bool app = wrapperType == wrapperType_Standalone;      // every app and plugin gets the page's MIDI section (owner 11 Dec: the Mac app had none; the plugin needs devices + the real Juno-106)
        if (! offline) appMidi = std::make_unique<AppMidi> (app, app || shared); }
    refs.bind (apvts);
    rebuildPatterns();
    setCurrentProgram (0);      // 2 Dec 2026: a new instance starts on the first preset (Basic stab); a saved project's state replaces it
}

// Same cleaning as the web app's cleanGroove / seqClean: anything malformed falls back to the app's defaults.
void DubChordsProcessor::rebuildPatterns()
{
    ArpPattern a; SeqPattern s;
    auto num = [] (const juce::var& v, double dflt) { return (v.isDouble() || v.isInt() || v.isInt64()) ? (double) v : (v.isBool() ? (double) (bool) v : dflt); };
    const auto g = juce::JSON::parse (patchGroove);
    if (auto* go = g.getDynamicObject())
        if (auto* st = go->getProperty ("steps").getArray())
            if (auto* mo = go->getProperty ("motif").getArray())
                if (st->size() == 16 && mo->size() >= 1 && mo->size() <= 16)
                {
                    for (int i = 0; i < 16; ++i)
                    {
                        auto& x = a.steps[i]; const auto& v = (*st)[i];
                        x.on = v.getProperty ("on", false);
                        const double vel = num (v.getProperty ("vel", .75), .75);
                        x.vel = (float) juce::jlimit (.2, 1.0, vel == 0 ? .75 : vel);
                        x.len = juce::jlimit (1, 16, (int) std::lround (num (v.getProperty ("len", 1), 1)));
                        x.oct = juce::jlimit (-1, 1, (int) std::lround (num (v.getProperty ("oct", 0), 0)));
                        x.n = v.hasProperty ("n") && ! v.getProperty ("n", juce::var()).isVoid() ? juce::jlimit (0, 8, (int) std::lround (num (v.getProperty ("n", 0), 0))) : -1;
                    }
                    for (int i = 0; i < 16; ++i)                      // fixTies: a tie can't run over the next hit
                    {
                        auto& x = a.steps[i]; if (! x.on) { x.len = 1; continue; }
                        int L = 1; while (L < x.len && i + L < 16 && ! a.steps[i + L].on) ++L; x.len = L;
                    }
                    a.motifLen = mo->size();
                    for (int i = 0; i < a.motifLen; ++i) a.motif[i] = juce::jlimit (-2, 8, (int) std::lround (num ((*mo)[i], 0)));
                }
    const auto q = juce::JSON::parse (patchSeq);
    auto parseSeq = [&num] (const juce::var& qv, SeqPattern& out) -> bool
    {
        auto* qo = qv.getDynamicObject(); if (! qo) return false;
        auto* st = qo->getProperty ("steps").getArray(); if (! st || st->size() < 1 || st->size() > SeqPattern::kSteps) return false;
        SeqPattern& s = out; for (auto& x : s.steps) x = SeqPattern::Step();      // older 16-step patterns are padded with empty steps
        for (int i = 0; i < st->size(); ++i)
        {
            const auto& v = (*st)[i]; auto& d = s.steps[i];
            d.s = juce::jlimit (0, 2, (int) std::lround (num (v.getProperty ("s", 0), 0)));
            d.d = juce::jlimit (-7, 14, (int) std::lround (num (v.getProperty ("d", 0), 0)));
            if (auto* na = v.getProperty ("n", juce::var()).getArray())
                for (int k = 0; k < juce::jmin (8, na->size()); ++k)
                    d.n[d.nCount++] = juce::jlimit (0, 127, (int) std::lround (num ((*na)[k], 0)));
            d.l = juce::jlimit (1, 16, (int) std::lround (num (v.getProperty ("l", 1), 1)));
            if (v.hasProperty ("p")) d.p = juce::jlimit (0, 100, (int) std::lround (num (v.getProperty ("p", 100), 100)));
            d.r = juce::jlimit (1, 4, (int) std::lround (num (v.getProperty ("r", 1), 1)));
            if (auto* aa = v.getProperty ("a", juce::var()).getArray())
                for (auto& pv : *aa) { const int pc = (int) std::lround (num (pv, -1)); if (pc >= 0 && pc < 12) d.a |= 1 << pc; }
        }
        const int ln = (int) std::lround (num (qo->getProperty ("len"), 16));
        s.len = juce::jlimit (1, SeqPattern::kSteps, ln == 0 ? 16 : ln);
        const auto rate = qo->getProperty ("rate").toString();
        static const char* rates[] = { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
        s.rate = 3; for (int i = 0; i < 6; ++i) if (rate == rates[i]) s.rate = i;
        const double gt = num (qo->getProperty ("gate"), .55); s.gate = (float) juce::jlimit (.1, 1.0, gt == 0 ? .55 : gt);
        const double sw = num (qo->getProperty ("swing"), 50); s.swing = (float) juce::jlimit (50.0, 72.0, sw == 0 ? 50.0 : sw);
        s.oct = juce::jlimit (-2, 2, (int) std::lround (num (qo->getProperty ("oct"), 0)));
        s.hum = juce::jlimit (0, 100, (int) std::lround (num (qo->getProperty ("hum"), 0)));
        const auto vo = qo->getProperty ("vo").toString(); s.vo = vo == "smooth" ? 1 : vo == "open" ? 2 : 0;
        return true;
    };
    auto sl = std::make_unique<SeqSlots>();
    { SeqPattern fresh; if (parseSeq (q, fresh)) s = fresh; }
    if (auto* qo = q.getDynamicObject())
        if (auto* so = qo->getProperty ("sl").getDynamicObject())      // slots B-D / SONG (web seqState.sl): the four slots, the live one, the order
        {
            sl->cur = juce::jlimit (0, 3, (int) std::lround (num (so->getProperty ("cur"), 0)));
            sl->song = num (so->getProperty ("song"), 0) != 0;
            if (auto* li = so->getProperty ("list").getArray())
                for (int k = 0; k < 4 && k < li->size(); ++k) { if (k == sl->cur) continue; SeqPattern t; if (parseSeq ((*li)[k], t)) { sl->list[k] = t; sl->has[k] = true; } }
            if (auto* ch = so->getProperty ("chain").getArray())
                for (int k = 0; k < ch->size() && sl->chainLen < 16; ++k) { const int c = (int) std::lround (num ((*ch)[k], -1)); if (c >= 0 && c < 4) sl->chain[sl->chainLen++] = c; }
        }
    { const juce::SpinLock::ScopedLockType l (patLock); arpPat = a; seqPat = s; seqSlots = *sl; }
    ++patVersion;
}

DubDelay::Settings DubChordsProcessor::delaySettings (double tempo) const
{
    DubDelay::Settings d;
    d.mode = settings.i (dMode); d.div = settings.i (DubParams::div); d.divR = settings.i (divR);
    d.hp = settings[dHp]; d.spreadMs = settings[dSpread]; d.fb = settings[dFb]; d.tone = settings[dTone]; d.mix = settings[dMix]; d.width = settings[dWidth];
    d.bpm = tempo;
    return d;
}

void DubChordsProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    if (appMidi) appMidi->collector.reset (sampleRate);
    sr = sampleRate;
    chunk = juce::jmax (64, samplesPerBlock);
    for (auto* v : { &mono, &side, &dl, &dr, &rl, &rr, &fxL, &fxR, &padD, &padR }) v->assign ((size_t) chunk, 0.0f);
    refs.read (settings);
    uiQ.reserve (256); uiEcho.reserve (256);
    synth.prepare (sampleRate, settings);
    chorus.prepare (sr, settings.i (chMode), settings[chMix], settings[chDepth], settings[chRate]);
    flanger.prepare (sr, settings[flMix]);
    flanger.set (settings.i (flMode), settings[flDepth], settings[flFb], settings[flMix]);
    delay.prepare (sr, delaySettings (bpm));
    reverb.prepare (sr, chunk, settings[rSize], settings[rDamp]);
    master.prepare (sr, chunk, settings[vol] * std::pow (10.0f, settings[boost] / 20.0f));
    { int sz = 1; while (sz < (int) (sr * .5) + 4) sz <<= 1; for (auto& b : preBuf) b.assign ((size_t) sz, 0.0f); preMask = sz - 1; preW = 0; }
    rPreT.setTau (.02, sr); rPreT.snap (settings[rPre]); rPreT.target = settings[rPre];
    rSend.setTau (.005, sr); rSend.snap (settings[rMix]);
    shimmer.prepare (sr); lush.prepare (sr);
    for (auto* v : { &shL, &shR, &luL, &luR }) v->assign ((size_t) chunk, 0.0f);
    { int sz = 1; while (sz < chunk * 2 + 4) sz <<= 1; for (auto& b : shRing) b.assign ((size_t) sz, 0.0f); shMask = sz - 1; shW = 0; }
    for (auto* g : { &shFbG, &shOutG, &rDryG, &lushG, &airG }) g->setTau (.05, sr);
    updateShine (true);
    for (auto& b : air) b.reset();
    airDb = -1; gateG = 0; gateX = 0; gateLeft = 0;
    freeTime = 0;
    looper.freeClock.store (wrapperType == wrapperType_Standalone);
    looper.prepare (sampleRate, juce::jmax (4096, samplesPerBlock)); clickGen.prepare (sampleRate); looper.noteCounter = &synth.notesStarted;
}

bool DubChordsProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void DubChordsProcessor::updateFx (double tempo)
{
    chorus.set (settings.i (chMode), settings[chMix], settings[chDepth], settings[chRate]);
    flanger.set (settings.i (flMode), settings[flDepth], settings[flFb], settings[flMix]);
    delay.set (delaySettings (tempo));
    looper.setDelay (delaySettings (tempo));      // the loop mixer's delay copies the synth's
    reverb.request (settings[rSize], settings[rDamp]);
    master.setVol (settings[vol] * std::pow (10.0f, settings[boost] / 20.0f));   // Volume x Boost (app: masterGain)
    rPreT.target = settings[rPre];
    rSend.target = settings[rMix];
    updateShine (false);
}

void DubChordsProcessor::updateShine (bool snap)        // web updShine
{
    const double s = settings[rShim], l = settings[rLush];
    const double t[5] = { kShimFb * std::sqrt (s), .7 * std::sqrt (s), 1 - .45 * l, .8 * l, 3 * l };
    wa::SetTarget* g[5] = { &shFbG, &shOutG, &rDryG, &lushG, &airG };
    for (int i = 0; i < 5; ++i) { g[i]->target = t[i]; if (snap) g[i]->snap (t[i]); }
}

// signal order (PORT_MAP): DC HPF + chorus -> flanger = post; post -> master, -> delay, -> reverb send;
// delay -> master and x.5 -> reverb; reverb x.8 -> master; master bus = vol, compressor, limiter
void DubChordsProcessor::renderFx (float* L, float* R, int n, double ppq, bool synced)
{
    chorus.process (mono.data(), L, R, n);
    for (int i = 0; i < n; ++i) { L[i] += side[(size_t) i]; R[i] -= side[(size_t) i]; }     // panned drum pads

    static constexpr double kBeats[7] = { 0, 1, 2, 4, 8, 16, 32 };   // Free, 1/4 ... 8 bars
    const int sync = settings.i (flSync);
    const double rate = sync == 0 ? (double) settings[flRate] : bpm / 60.0 / kBeats[sync];
    double ph0;
    if (sync != 0 && synced) ph0 = ppq / kBeats[sync];          // locked to the host's beat grid
    else                     ph0 = freeTime * rate;            // no transport: free-run from plugin start
    // POSITION (web updFlanger): Before delay = the flanger sits on the dry bus ahead of delay + reverb (as always);
    // After delay = it takes dry + echoes and goes straight to the master (delay + reverb sends stay clean), dry + echoes thinned by the same dry gain
    // switching position: duck ~12 ms, swap the routing at silence, come back up (no click; the web ramps 30 ms in parallel)
    const int posWant = settings.i (flPos);
    if (posWant != flPosApplied && posDuck <= 0.0) flPosApplied = posWant;
    const bool flAfter = flPosApplied == 1;
    if (! flAfter) flanger.process (L, R, n, ph0, rate / sr);
    freeTime += n / sr;

    delay.process (L, R, dl.data(), dr.data(), n, padD.data());
    if (flAfter)
    {
        for (int i = 0; i < n; ++i) { fxL[(size_t) i] = L[i] + dl[(size_t) i]; fxR[(size_t) i] = R[i] + dr[(size_t) i]; }
        flanger.process (fxL.data(), fxR.data(), n, ph0, rate / sr);      // = (dry + echoes) x dry gain + wet
    }
    for (int i = 0; i < n; ++i)
    {
        const float g = (float) rSend.tick();
        rl[(size_t) i] = L[i] * g + dl[(size_t) i] * .5f + padR[(size_t) i];
        rr[(size_t) i] = R[i] * g + dr[(size_t) i] * .5f + padR[(size_t) i];
    }
    for (int i = 0; i < n; ++i)                      // shimmer feedback (web rShimFb -> rIn), `chunk` samples late
    {
        const int r = (shW + i - chunk) & shMask;
        rl[(size_t) i] += shRing[0][(size_t) r]; rr[(size_t) i] += shRing[1][(size_t) r];
    }
    for (int i = 0; i < n; ++i)                      // reverb pre-delay (n.rPre), linear interpolation
    {
        const double d = rPreT.tick() * sr;
        preBuf[0][(size_t) preW] = rl[(size_t) i]; preBuf[1][(size_t) preW] = rr[(size_t) i];
        double rp = (double) preW - d; if (rp < 0) rp += (double) (preMask + 1);
        const int i0 = (int) rp; const float f = (float) (rp - i0);
        for (int ch = 0; ch < 2; ++ch)
        {
            const float a = preBuf[ch][(size_t) (i0 & preMask)], b = preBuf[ch][(size_t) ((i0 + 1) & preMask)];
            (ch == 0 ? rl : rr)[(size_t) i] = a + (b - a) * f;
        }
        preW = (preW + 1) & preMask;
    }
    reverb.process (rl.data(), rr.data(), n);
    // SHINE: conv -> rDry -> air shelf -> rOut; conv -> lush -> lushG -> air; conv -> shimmer -> rShimOut -> rOut and -> rShimFb -> reverb input
    const bool shOn = settings[rShim] > .001 || shOutG.v > 1e-4 || shFbG.v > 1e-4, luOn = settings[rLush] > .001 || lushG.v > 1e-4;
    if (shOn) { if (settings[rShim] > .001) shimmer.process (rl.data(), rr.data(), shL.data(), shR.data(), n);
                else { std::fill (shL.begin(), shL.begin() + n, 0.0f); std::fill (shR.begin(), shR.begin() + n, 0.0f); } }
    if (luOn) { if (settings[rLush] > .001) lush.process (rl.data(), rr.data(), luL.data(), luR.data(), n);
                else { std::fill (luL.begin(), luL.begin() + n, 0.0f); std::fill (luR.begin(), luR.begin() + n, 0.0f); } }
    for (int i = 0; i < n; ++i)
    {
        const double gD = rDryG.tick(), gL = lushG.tick(), gO = shOutG.tick(), gF = shFbG.tick(), aDb = airG.tick();
        if ((i & 31) == 0 && std::abs (aDb - airDb) > .01) { airDb = aDb; for (auto& b : air) b.highshelf (7000, aDb, sr); }
        double revL = gD * rl[(size_t) i], revR = gD * rr[(size_t) i];
        if (luOn) { revL += gL * luL[(size_t) i]; revR += gL * luR[(size_t) i]; }
        if (airDb > .01) { revL = air[0].process (revL); revR = air[1].process (revR); }
        float fbL = 0, fbR = 0;
        if (shOn) { revL += gO * shL[(size_t) i]; revR += gO * shR[(size_t) i]; fbL = (float) (gF * shL[(size_t) i]); fbR = (float) (gF * shR[(size_t) i]); }
        shRing[0][(size_t) ((shW + i) & shMask)] = fbL; shRing[1][(size_t) ((shW + i) & shMask)] = fbR;
        {   // GATED reverb (web DubGate): key = dry bus before the delay/reverb, hold = rGate s after the last loud moment, 1.5 ms open, 20 ms close;
            // gx crossfades the normal and the gated path over 30 ms (web updGate)
            const bool gOn = settings[rGate] > .005f;
            const double gxT = gOn ? 1.0 : 0.0, step = 1.0 / (.03 * sr);
            gateX += gateX < gxT ? std::min (step, gxT - gateX) : -std::min (step, gateX - gxT);
            if (gateX > 0)
            {
                if (gOn)
                {
                    const int H = (int) std::lround (juce::jlimit (.02f, 2.0f, settings[rGate]) * sr);
                    if (std::max (std::abs (L[i]), std::abs (R[i])) > .25f) gateLeft = H;
                    if (gateLeft > 0) { --gateLeft; gateG = std::min (1.0, gateG + 1.0 / (.0015 * sr)); }
                    else gateG = std::max (0.0, gateG - 1.0 / (.02 * sr));
                }
                else { gateG = 0; gateLeft = 0; }
                const double m = (1 - gateX) + gateX * gateG;
                revL *= m; revR *= m;
            }
        }
        if (flAfter) { L[i] = fxL[(size_t) i] + .8f * (float) revL; R[i] = fxR[(size_t) i] + .8f * (float) revR; }
        else         { L[i] += dl[(size_t) i] + .8f * (float) revL; R[i] += dr[(size_t) i] + .8f * (float) revR; }
    }
    shW = (shW + n) & shMask;
    {
        const double step = 1.0 / (.012 * sr);
        for (int i = 0; i < n; ++i)
        {
            posDuck = posWant != flPosApplied ? std::max (0.0, posDuck - step) : std::min (1.0, posDuck + step);
            L[i] *= (float) posDuck; R[i] *= (float) posDuck;
        }
    }
    master.process (L, R, n);
}

void DubChordsProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    refs.read (settings);
    synth.setSettings (settings);
    if (patSeen != patVersion.load())
    {
        const juce::SpinLock::ScopedTryLockType l (patLock);
        if (l.isLocked()) { synth.setPatterns (arpPat, seqPat, seqSlots); patSeen = patVersion.load(); }
    }

    double ppq = 0, barBeats = 4, cyc0 = 0, cyc1 = 0; bool synced = false, hostDriven = false, cycOn = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (pos->getIsPlaying())
                if (auto b = pos->getBpm()) if (*b > 1) { manualBpm.store (*b, std::memory_order_relaxed); hostDriven = true; }
            if (auto ts = pos->getTimeSignature()) if (ts->denominator > 0) barBeats = ts->numerator * 4.0 / ts->denominator;
            if (auto p = pos->getPpqPosition()) { ppq = *p; synced = pos->getIsPlaying(); }
            if (pos->getIsLooping()) if (auto lp = pos->getLoopPoints()) { cycOn = lp->ppqEnd > lp->ppqStart; cyc0 = lp->ppqStart; cyc1 = lp->ppqEnd; }      // the host's cycle: the looper follows it
        }
    bpm = manualBpm.load (std::memory_order_relaxed);      // the box's tempo; the host's while it plays (copied in above)
    bool seqRun = synced, loopRun = synced;      // in a host both follow its transport
    const bool app = wrapperType == wrapperType_Standalone, host = synced;
    const int on = settings.i (DubParams::seqOn) != 0 ? 1 : 0, was = seqWas.exchange (on);
    if (on == 0 || was == -1) synth.seqEnd = 1.0e30;      // PLAY again: the pattern runs
    if (host != hostWas) { looper.transport (host, ! app, ownRan); seqFree = false; hostWas = host; }
    looper.freeClock.store (app || ! host);
    ownRan = false;
    if (! host)      // no host transport (the app on its own, or the DAW stopped): our clock runs while the step sequencer OR the looper needs it,
    {                // and each plays only on its own PLAY (owner 4 Dec). In a DAW the sequencer must be started while it is stopped.
        if (! on) seqFree = false; else if (was == 0 || seqRecArm.load()) seqFree = true;
        seqRun = on != 0 && (app || seqFree); loopRun = looper.wantsClock();
        if (seqRun || loopRun) { ppq = ownPpq; synced = true; ownRan = true; ownPpq += buf.getNumSamples() / sr * bpm / 60.0; }
        else { ownPpq = 0; looper.clockReset(); }
    }
    hostLock.store (hostDriven, std::memory_order_relaxed);
    updateFx (bpm);

    auto* l = buf.getWritePointer (0);
    auto* r = buf.getWritePointer (1);
    const int n = buf.getNumSamples();
    const int hapMode = app ? haptic.mode.load() : HapticBeat::off; const double hapNow = hapMode != HapticBeat::off ? juce::Time::getMillisecondCounterHiRes() : 0.0; synth.kickAt = -1;
    if (hapMode == HapticBeat::beat && seqRun) haptic.block (ppq, bpm / 60.0 / sr, n, sr, hapNow);
    if (appMidi && app) { midi.clear(); appMidi->collector.removeNextBlockOfMessages (midi, n); }      // the app: our own keyboard inputs (input + channel the page picked) replace the standalone wrapper's
    for (const auto ev : midi)      // before the page's own keys join: those the page already shows
    {
        const auto m = ev.getMessage();
        if (m.isAllNotesOff() || m.isAllSoundOff()) { playedLo.store (0, std::memory_order_relaxed); playedHi.store (0, std::memory_order_relaxed); continue; }
        if (! m.isNoteOnOrOff()) continue;
        const int k = m.getNoteNumber(); auto& w = k < 64 ? playedLo : playedHi; const uint64_t bit = uint64_t (1) << (k & 63);
        if (m.isNoteOn()) w.fetch_or (bit, std::memory_order_relaxed); else w.fetch_and (~bit, std::memory_order_relaxed);
    }
    uiEcho.clear();
    { const juce::SpinLock::ScopedTryLockType l (uiLock); if (l.isLocked()) { for (auto& m : uiQ) { midi.addEvent (m, 0); uiEcho.push_back (m); } uiQ.clear(); } }
    int moCh = 0; bool moClk = false, moOne = false; const bool moOn = appMidi && appMidi->outWanted (moCh, moClk, moOne);      // the app's MIDI out (page: MIDI out device, channel, clock)
    outMidi.clear(); synth.outBuf = moOn ? &outMidi : nullptr; synth.outCh = moCh + 1; synth.outOne = moOne;
    auto it = midi.begin();
    for (int start = 0; start < n; start += chunk)
    {
        const int len = juce::jmin (chunk, n - start), end = start + len;
        int pos = start;
        double lOrgNow = 0; const double lLen = looper.freeClock.load() ? looper.playingLoop (lOrgNow) : 0.0;      // not while a host plays: it owns the phrase
        synth.setLoop (lOrgNow, lLen);
        synth.setTransport (ppq + start / sr * bpm / 60.0, bpm, seqRun, barBeats);
        // owner 25 Dec: a finished take stops the pattern (both at once = flanger) and the loop plays on. No step may fire on the loop's first sample: it is in the loop already
        const bool pat = on != 0 && seqRun && synth.seqEnd > -1.0e29;
        if (pat) synth.seqEnd = looper.takeEnd (ppq + start / sr * bpm / 60.0, len, bpm);
        looper.cutLive = pat && ! synth.keysHeld();
        for (; it != midi.end() && (*it).samplePosition < end; ++it)
        {
            const auto m = *it;
            const int at = juce::jlimit (pos, end, m.samplePosition);
            if (at > pos) { synth.outBase = pos; synth.render (mono.data() + (pos - start), side.data() + (pos - start), at - pos, padD.data() + (pos - start), padR.data() + (pos - start)); pos = at; }
            synth.outHere = at; synth.handleMidi (m.getMessage());      // a played key's chord goes out at its own sample
        }
        synth.outBase = pos; if (end > pos) synth.render (mono.data() + (pos - start), side.data() + (pos - start), end - pos, padD.data() + (pos - start), padR.data() + (pos - start));
        const double ppqHere = ppq + start / sr * bpm / 60.0;
        renderFx (l + start, r + start, len, ppqHere, synced);
        const int lst = looper.state.load();
        const double lTgt = looper.armTarget.load(), lOrg = looper.recOrigin.load(), pps = bpm / 60.0 / sr;
        double pOrg = 0; const double pBeats = synth.patternBeats (pOrg); looper.setPattern (pOrg, pBeats);
        looper.process (l + start, r + start, len, ppqHere, bpm, barBeats, loopRun, cycOn, cyc0, cyc1);
        if (looper.takeDone) { looper.takeDone = false; if (pat) { synth.seqEnd = -1.0e30; seqStopOut.store (true); } }
        if (synced)       // count-in + metronome: after the looper, so the clicks are heard but not recorded
        {
            const bool cOn = clickOn.load();
            if (seqRecArm.load() && seqRun)      // sequencer REC: four clicks, then recording starts at the next step 1 (a full count-in away)
            {
                if (recTarget < -1.0e29) recTarget = synth.nextPatternStart (ppqHere + 4.1);
                for (int k = 4; k >= 1; --k)
                {
                    const double b = recTarget - k;
                    if (b >= ppqHere - 1e-9 && b < ppqHere + len * pps - 1e-9)
                        clickGen.start (std::max (0, (int) std::lround ((b - ppqHere) / pps)), k == 4 ? 1500 : 1000, .22);
                }
                if (recTarget < ppqHere + len * pps) { seqRecArm.store (false); recTarget = -1.0e30; seqRecOut.store (1); }
            }
            else recTarget = -1.0e30;
            if (lst == HostLooper::Armed && lTgt > -1.0e29)
            {
                for (int k = 4; k >= (cOn ? 0 : 1); --k)
                {
                    const double b = lTgt - k;
                    if (b >= ppqHere - 1e-9 && b < ppqHere + len * pps - 1e-9)
                        clickGen.start (std::max (0, (int) std::lround ((b - ppqHere) / pps)), k == 4 || k == 0 ? 1500 : 1000, k == 0 ? .12 : .22);
                }
            }
            else if (cOn && lst == HostLooper::Recording)
                clickGen.forBeats (ppqHere, pps, len, lOrg + 1, 1.0, [&] (double b, int off)
                    { clickGen.start (off, std::fmod (b - lOrg, barBeats) < 1e-6 ? 1500 : 1000, .12); });
            else if (cOn && metroSeq.load())
                clickGen.forBeats (ppqHere, pps, len, 0.0, 1.0, [&] (double b, int off)
                    { clickGen.start (off, std::fmod (b, barBeats) < 1e-6 ? 1500 : 1000, .12); });
        }
        if (! seqRun && seqRecArm.exchange (false)) { recTarget = -1.0e30; seqRecOut.store (0); }
        clickGen.process (l + start, r + start, len);
    }
    if (hapMode == HapticBeat::kick && synth.kickAt >= 0) haptic.at (synth.kickAt, n, sr, hapNow);
    for (; it != midi.end(); ++it) synth.handleMidi ((*it).getMessage());   // events past the end (shouldn't happen)
    for (int ch = 2; ch < buf.getNumChannels(); ++ch) buf.clear (ch, 0, n);
#if JucePlugin_ProducesMidiOutput
    midi.clear();                                           // out: only the on-screen keys' notes, so the host can record them (host MIDI is not echoed back)
    for (auto& m : uiEcho) midi.addEvent (m, 0);
#endif
    for (int ch = 0; ch < 2; ++ch)
    {
        const float pk = buf.getMagnitude (ch, 0, n);
        if (pk > peak[ch].load (std::memory_order_relaxed)) peak[ch].store (pk, std::memory_order_relaxed);
    }
    if (buf.getNumChannels() > 0)
    {
        const float* d = buf.getReadPointer (0); int w = scopePos.load (std::memory_order_relaxed);
        for (int k = 0; k < n; ++k) { scope[w].store (d[k], std::memory_order_relaxed); w = (w + 1) % scopeLen; }
        scopePos.store (w, std::memory_order_relaxed);
    }
    if (moOn)      // MIDI clock: 24 ticks a beat while the sequencer runs, Start on its first block, Stop when it stops
    {
        const double pps = bpm / 60.0 / sr;
        if (moClk && seqRun && synced)
        {
            if (! clkRunning) { outMidi.addEvent (juce::MidiMessage::midiStart(), 0); clkRunning = true; }
            for (double k = std::ceil (ppq * 24.0 - 1e-9); k < (ppq + n * pps) * 24.0 - 1e-9; k += 1.0)
                outMidi.addEvent (juce::MidiMessage::midiClock(), juce::jlimit (0, n - 1, (int) std::lround ((k / 24.0 - ppq) / pps)));
        }
        else if (clkRunning) { outMidi.addEvent (juce::MidiMessage::midiStop(), 0); clkRunning = false; }
        if (! outMidi.isEmpty()) appMidi->sendOut (outMidi, sr);
    }
    synth.outBuf = nullptr;
}

int DubChordsProcessor::getNumPrograms() { return DubPresets::kNumPatches; }

const juce::String DubChordsProcessor::getProgramName (int i)
{
    return i >= 0 && i < DubPresets::kNumPatches ? juce::String::fromUTF8 (DubPresets::kPatches[i].name) : juce::String();
}

// Loads patch i onto the existing params (all of the patch's keys, like the web app's applyParams).
// Right after a state restore, a replay of the restored index is ignored so a host replaying "current program" after a state restore can't wipe saved edits.
void DubChordsProcessor::setCurrentProgram (int i)
{
    if (i < 0 || i >= DubPresets::kNumPatches) return;
    if (justRestored && i == currentProgram) { justRestored = false; return; }
    justRestored = false;
    presetName = getProgramName (i).fromFirstOccurrenceOf (": ", false, false);      // program names are "Bank: name"
    currentProgram = i;
    const auto& p = DubPresets::kPatches[i];
    for (int k = 0; k < DubPresets::kNumKeys; ++k)
        if (auto* prm = apvts.getParameter (DubPresets::kKeys[k]))
            prm->setValueNotifyingHost (prm->convertTo0to1 (p.v[k]));   // clamps to the param's range
}

// True while the sound is still the untouched built-in start: the page may then load its opening demo (Groove 04) over it.
// A song a DAW restored always keeps its own sound; the standalone app saves its state on every quit, so there only the values count.
bool DubChordsProcessor::isOpeningSound() const
{
    // A song we saved always has a pattern (the page sends one as soon as it is up). GarageBand also "restores" a brand-new instance
    // (no pattern): that one still gets the opening demo, or Groove 04's pattern played on the plain start sound (owner 11 Dec).
    if (everRestored && wrapperType != wrapperType_Standalone && (patchGroove.isNotEmpty() || patchSeq.isNotEmpty())) return false;
    const auto& p = DubPresets::kPatches[0];
    for (int k = 0; k < DubPresets::kNumKeys; ++k)
        if (auto* prm = apvts.getParameter (DubPresets::kKeys[k]))
        {
            const auto& r = prm->getNormalisableRange();
            if (std::abs (prm->getValue() - r.convertTo0to1 (r.snapToLegalValue (juce::jlimit (r.start, r.end, p.v[k])))) > 0.002f) return false;
        }
    return true;
}

juce::AudioProcessorEditor* DubChordsProcessor::createEditor() { return new DubChordsEditor (*this); }

juce::String DubChordsProcessor::exportPatchJson (const juce::String& name) const
{
    auto* p = new juce::DynamicObject();
    for (auto* pp : getParameters())
    {
        auto* prm = dynamic_cast<juce::RangedAudioParameter*> (pp);
        if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (prm)) p->setProperty (ch->paramID, ch->getCurrentChoiceName());
        else if (auto* b = dynamic_cast<juce::AudioParameterBool*> (prm)) p->setProperty (b->paramID, b->get());
        else if (prm != nullptr) p->setProperty (prm->paramID, (double) apvts.getRawParameterValue (prm->paramID)->load());
    }
    auto addJson = [&] (const char* key, const juce::String& s) { if (s.isNotEmpty()) p->setProperty (key, juce::JSON::parse (s)); };
    addJson ("groove", patchGroove); addJson ("seq", patchSeq);
    if (patchView.isNotEmpty()) p->setProperty ("view", patchView);
    auto* patches = new juce::DynamicObject(); patches->setProperty (name.isEmpty() ? "Plugin patch" : name, juce::var (p));
    auto* root = new juce::DynamicObject();
    root->setProperty ("app", "dub-chords-106"); root->setProperty ("version", 2);
    root->setProperty ("saved", (double) juce::Time::currentTimeMillis());
    root->setProperty ("patches", juce::var (patches)); root->setProperty ("extra", juce::var (new juce::DynamicObject()));
    return juce::JSON::toString (juce::var (root));
}

juce::String DubChordsProcessor::importPatchJson (const juce::String& text)
{
    const auto v = juce::JSON::parse (text);
    juce::var patch; juce::String name = "Imported patch";
    if (auto* o = v.getDynamicObject())
    {
        if (o->hasProperty ("patches") && o->getProperty ("patches").getDynamicObject() != nullptr)
        {
            auto& props = o->getProperty ("patches").getDynamicObject()->getProperties();
            if (props.size() > 0) { name = props.getName (0).toString(); patch = props.getValueAt (0); }
        }
        else patch = v;
    }
    auto* po = patch.getDynamicObject();
    if (po == nullptr) return {};
    int n = 0;
    for (auto& nv : po->getProperties())
    {
        auto* prm = apvts.getParameter (nv.name.toString());
        if (prm == nullptr) continue;
        float val = 0; bool ok = true;
        if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (prm))
        {
            const int idx = nv.value.isString() ? ch->choices.indexOf (nv.value.toString()) : (int) nv.value;
            if (idx < 0) ok = false; else val = (float) idx;
        }
        else if (nv.value.isBool()) val = nv.value ? 1.f : 0.f;
        else if (nv.value.isDouble() || nv.value.isInt() || nv.value.isInt64()) val = (float) (double) nv.value;
        else ok = false;
        if (ok) { prm->setValueNotifyingHost (prm->convertTo0to1 (val)); ++n; }
    }
    patchGroove = po->hasProperty ("groove") ? juce::JSON::toString (po->getProperty ("groove"), true) : juce::String();
    patchSeq    = po->hasProperty ("seq")    ? juce::JSON::toString (po->getProperty ("seq"), true)    : juce::String();
    patchView   = po->getProperty ("view").toString();
    rebuildPatterns();
    return n > 0 ? name : juce::String();
}

void DubChordsProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    state.setProperty ("patchGroove", patchGroove, nullptr);
    state.setProperty ("patchSeq", patchSeq, nullptr);
    state.setProperty ("patchView", patchView, nullptr);
    state.setProperty ("drumProg", drumProgJson, nullptr);
    state.setProperty ("drumName", drumName, nullptr);
    state.setProperty ("presetName", presetName, nullptr);
    state.setProperty ("synthSweep", (double) getSynthSweep(), nullptr);
    state.setProperty ("inScale", getInScale(), nullptr);
    state.setProperty ("master", mstJson, nullptr);
    if (songMine.isNotEmpty()) state.setProperty ("songMine", songMine, nullptr);      // closed while skipping through SONGS: your own sound + pattern are still there (loops are never in the state)
    state.setProperty ("stateVersion", 1, nullptr);   // bump when the saved layout changes; older versions load by param ID
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void DubChordsProcessor::setStateInformation (const void* data, int size)
{
    seqWas.store (-1);
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            // version 1 (or untagged, pre-step-4b): params stored by ID, nothing to migrate
            state.setProperty ("stateVersion", 1, nullptr);
            currentProgram = juce::jlimit (0, DubPresets::kNumPatches - 1, (int) state.getProperty ("program", 0));
            patchGroove = state.getProperty ("patchGroove").toString();
            patchSeq = state.getProperty ("patchSeq").toString();
            patchView = state.getProperty ("patchView").toString();
            if (state.hasProperty ("drumProg")) setDrumProgJson (state.getProperty ("drumProg").toString());   // an older state keeps the current kit
            if (state.hasProperty ("drumName")) drumName = state.getProperty ("drumName").toString();
            setSynthSweep (state.hasProperty ("synthSweep") ? (float) (double) state.getProperty ("synthSweep") : -1.0f);
            setInScale ((bool) state.getProperty ("inScale", false));      // an older song: off, as it sounded
            songMine = state.getProperty ("songMine").toString();
            setMaster (state.getProperty ("master").toString());      // an older song: flat
            rebuildPatterns();
            apvts.replaceState (state);
            presetName = state.getProperty ("presetName").toString();      // an older song: blank, as before
            justRestored = true;
            everRestored = true;
        }
}

std::unique_ptr<DubChordsProcessor> DubChordsProcessor::freezeCopy()
{
    juce::MemoryBlock st; getStateInformation (st);
    auto c = std::make_unique<DubChordsProcessor> (true);
    c->setStateInformation (st.getData(), (int) st.getSize());
    c->setMaster ({});      // a frozen loop goes through MASTER when it plays: baked in here it would count twice
    c->apvts.getParameter ("seqOn")->setValueNotifyingHost (1.0f);      // the pattern plays in the copy even when it is stopped here
    c->seqWas.store (0);                                                  // ... from its first block (a restored state waits for PLAY otherwise)
    c->manualBpm.store (manualBpm.load());
    c->setPlayConfigDetails (0, 2, sr, 512); c->prepareToPlay (sr, 512);
    return c;
}

bool DubChordsProcessor::renderFreeze (double loopNow, std::vector<float>& L, std::vector<float>& R, double& beats, double& tempo)
{
    for (int t = 0; t < 600 && reverb.irLength() == 0; ++t) juce::Thread::sleep (5);      // the convolver loads its IR on a background thread
    constexpr int B = 512;
    tempo = manualBpm.load(); const double spb = sr * 60.0 / tempo;
    juce::AudioBuffer<float> b (2, B); juce::MidiBuffer m;
    std::vector<float> aL, aR; double org = 0, pat = 0; size_t need = 0;
    for (int blk = 0; blk < 200000; ++blk)      // 200000 blocks: ~35 min of sound at 48 kHz, far past 2 x 64 bars
    {
        b.clear(); m.clear(); processBlock (b, m);
        aL.insert (aL.end(), b.getReadPointer (0), b.getReadPointer (0) + B); aR.insert (aR.end(), b.getReadPointer (1), b.getReadPointer (1) + B);
        if (pat <= 0)
        {
            pat = synth.patternBeats (org);
            if (pat > 0)
            {
                const double g = loopNow > 0 ? pat / loopNow : 1.0;
                beats = loopNow <= 0 ? pat : (g > 1.5 && std::abs (g - std::round (g)) < 1e-3 ? pat : loopNow);      // longer by a whole number: the loop grows; else the loop's length
                need = (size_t) std::ceil ((org + 2.0 * beats) * spb) + 1;
            }
            else if (blk > 20) return false;      // the sequencer never started
        }
        else if (aL.size() >= need) break;
    }
    if (pat <= 0 || aL.size() < need) return false;
    const size_t a0 = (size_t) std::lround ((org + beats) * spb), N = (size_t) juce::jmax (16L, std::lround (beats * spb));
    if (a0 + N > aL.size()) return false;
    L.assign (aL.begin() + (long) a0, aL.begin() + (long) (a0 + N)); R.assign (aR.begin() + (long) a0, aR.begin() + (long) (a0 + N));
    float pk = 0; for (size_t i = 0; i < N; ++i) pk = juce::jmax (pk, std::abs (L[i]), std::abs (R[i]));
    return pk >= 1e-3f;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DubChordsProcessor(); }

// ---------- a double-clicked .dub (24 Dec 2026) ----------
juce::String& dubPending() { static juce::String path; return path; }      // the file waiting for the page; message thread only
namespace juce { void dubOpenFile (const String& commandLine) { const auto f = StringArray::fromTokens (commandLine, true)[0].unquoted(); if (File::isAbsolutePath (f) && File (f).hasFileExtension ("dub;json")) dubPending() = f; } }      // Mac + iPhone: patches/juce-open-file.patch calls it
#if JUCE_WINDOWS
extern "C" __declspec (dllimport) void __stdcall SHChangeNotify (long, unsigned int, const void*, const void*);
#endif
void dubAppStart()      // the app only, once: the file it was started with, and on Windows .dub files get our logo and open this app (this user only; there is no installer)
{
    static bool done = false; if (std::exchange (done, true)) return;
   #if ! JUCE_MAC && ! JUCE_IOS
    juce::dubOpenFile (juce::JUCEApplicationBase::getCommandLineParameters());
   #endif
   #if JUCE_WINDOWS
    const juce::String root ("HKEY_CURRENT_USER\\Software\\Classes\\"), key (root + "DubChords106.dub"), exe (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName()), cmd (exe.quoted() + " \"%1\"");
    if (juce::WindowsRegistry::getValue (key + "\\shell\\open\\command\\") == cmd) return;
    juce::WindowsRegistry::setValue (root + ".dub\\", "DubChords106.dub"); juce::WindowsRegistry::setValue (key + "\\", "Dub Chords song");
    juce::WindowsRegistry::setValue (key + "\\DefaultIcon\\", exe.quoted() + ",0"); juce::WindowsRegistry::setValue (key + "\\shell\\open\\command\\", cmd);
    SHChangeNotify (0x08000000, 0, nullptr, nullptr);      // SHCNE_ASSOCCHANGED: Explorer shows the logo right away
   #endif
}

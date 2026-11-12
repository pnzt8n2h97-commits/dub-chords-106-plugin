#pragma once
// Dub delay: two delay lines with tone filters, self and cross feedback (index.html L1812-1825, updDelay L1918-1942).
// As in WebAudio, each line carries the full stereo signal (the send comes from the stereo `post` bus) and ends
// in a StereoPannerNode. Time = 60/bpm x division, bpm from the host; time changes glide (tau .12 s).
#include "WebAudioDsp.h"
#include <vector>

class DubDelay
{
public:
    static constexpr double kDivs[6] = { 2, 1, .75, .5, 1.0 / 3.0, .25 };   // 1/2, 1/4, Dotted 1/8, 1/8, 1/8 triplet, 1/16

    struct Settings { int mode = 2, div = 2, divR = 0; float fb = .68f, tone = 2200, mix = .4f, width = .85f, hp = 180, spreadMs = 0; double bpm = 120; };

    void prepare (double sampleRate, const Settings& s)
    {
        sr = sampleRate;
        int size = 1; while (size < (int) (sr * 5.0) + 4) size <<= 1;
        for (auto& ln : line)
        {
            for (auto& b : ln.buf) b.assign ((size_t) size, 0.0f);
            for (auto& f : ln.lp) f.reset();
            for (auto& f : ln.hp) { f.highpass (s.hp, 1, sr); f.reset(); }
            ln.time.setTau (.001, sr);
            for (auto* g : { &ln.inG, &ln.self, &ln.cross, &ln.out, &ln.pan }) g->setTau (.02, sr);
        }
        mask = size - 1; w = 0;
        send.setTau (.02, sr); tone.setTau (.02, sr); hpF.setTau (.02, sr);
        set (s);
        for (auto& ln : line)
            for (auto* g : { &ln.time, &ln.inG, &ln.self, &ln.cross, &ln.out, &ln.pan }) g->snap (g->target);
        send.snap (send.target); tone.snap (tone.target); hpF.snap (hpF.target);
        setTone (tone.v); hpSet = hpF.v;
        for (auto& ln : line) ln.time.setTau (.12, sr);
    }

    void set (const Settings& s)
    {
        const double tl = wa::clampd (60.0 / s.bpm * kDivs[s.div], .01, 4.9);
        const double tr = wa::clampd (60.0 / s.bpm * kDivs[s.divR == 0 ? s.div : s.divR - 1], .01, 4.9);
        auto& L = line[0]; auto& R = line[1];
        const double fb = s.fb, wd = s.width;
        L.time.target = tl;
        R.time.target = s.mode == 2 ? tl : wa::clampd (tr + (s.mode == 1 ? s.spreadMs / 1000.0 : 0.0), .01, 4.95);   // R offset: Stereo mode only
        auto g = [] (Line& ln, double in, double self, double cross, double out, double pan)
        { ln.inG.target = in; ln.self.target = self; ln.cross.target = cross; ln.out.target = out; ln.pan.target = pan; };
        if (s.mode == 0)      { g (L, 1, fb, 0, 1, 0);    g (R, 0, 0, 0, 0, 0); }        // Mono
        else if (s.mode == 1) { g (L, 1, fb, 0, .8, -wd); g (R, 1, fb, 0, .8, wd); }     // Stereo
        else                  { g (L, 1, 0, fb, .9, -wd); g (R, 0, 0, fb, .9, wd); }     // Ping-pong
        send.target = s.mix;
        tone.target = s.tone;
        hpF.target = s.hp;
    }

    // in: the stereo post bus; out: delay output (dOut), written not added
    void process (const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            if ((count++ & 15) == 0 && std::abs (tone.v - toneSet) > 1e-3 * toneSet) setTone (tone.v);
            tone.tick();
            hpF.tick();
            if ((count & 15) == 1 && std::abs (hpF.v - hpSet) > 1e-3 * hpSet) setHp (hpF.v);
            const double sg = send.tick();
            const double x[2] = { inL[i] * sg, inR[i] * sg };
            double h[2][2];
            for (int k = 0; k < 2; ++k)
            {
                auto& ln = line[k];
                const double d = ln.time.tick() * sr;
                for (int c = 0; c < 2; ++c)
                    h[k][c] = ln.hp[c].process (ln.lp[c].process (read (ln.buf[c], d)));
            }
            double oL = 0, oR = 0;
            double selfG[2], crossG[2], inG[2];
            for (int k = 0; k < 2; ++k)
            {
                auto& ln = line[k];
                inG[k] = ln.inG.tick(); selfG[k] = ln.self.tick(); crossG[k] = ln.cross.tick();
                const double og = ln.out.tick(), pn = ln.pan.tick();
                double l = h[k][0] * og, r = h[k][1] * og;
                wa::panStereo (l, r, pn);
                oL += l; oR += r;
            }
            for (int k = 0; k < 2; ++k)
                for (int c = 0; c < 2; ++c)
                {
                    double v = inG[k] * x[c] + selfG[k] * h[k][c] + crossG[1 - k] * h[1 - k][c];
                    // the Q 1 dB filters peak ~+2 dB, so fb above ~.8 self-oscillates (as in the app);
                    // WebAudio floats would grow without bound, here a far-off soft ceiling stops inf/NaN
                    if (std::abs (v) > 2) v = (v > 0 ? 1 : -1) * (2 + 2 * std::tanh ((std::abs (v) - 2) / 2));
                    line[k].buf[c][(size_t) w] = (float) v;
                }
            w = (w + 1) & mask;
            outL[i] = (float) oL; outR[i] = (float) oR;
        }
    }

private:
    struct Line
    {
        std::vector<float> buf[2];
        wa::RbjBiquad lp[2], hp[2];
        wa::SetTarget time, inG, self, cross, out, pan;
    };

    void setHp (double f)
    {
        hpSet = f;
        for (auto& ln : line)
            for (auto& hp : ln.hp)
            {
                const double x1 = hp.x1, x2 = hp.x2, y1 = hp.y1, y2 = hp.y2;
                hp.highpass (f, 1, sr);
                hp.x1 = x1; hp.x2 = x2; hp.y1 = y1; hp.y2 = y2;
            }
    }

    void setTone (double f)
    {
        toneSet = f;
        for (auto& ln : line)
            for (auto& lp : ln.lp)
            {
                const double x1 = lp.x1, x2 = lp.x2, y1 = lp.y1, y2 = lp.y2;
                lp.lowpass (f, 1, sr);
                lp.x1 = x1; lp.x2 = x2; lp.y1 = y1; lp.y2 = y2;
            }
    }

    double read (const std::vector<float>& b, double d) const
    {
        double rp = (double) w - d;
        while (rp < 0) rp += (double) (mask + 1);
        const int i0 = (int) rp; const double f = rp - i0;
        const float a = b[(size_t) (i0 & mask)], c = b[(size_t) ((i0 + 1) & mask)];
        return a + (c - a) * f;
    }

    double sr = 48000, toneSet = 2200;
    Line line[2];
    wa::SetTarget send, tone, hpF;
    double hpSet = 180;
    int mask = 0, w = 0;
    unsigned count = 0;
};

#pragma once
// The JunoVCF AudioWorklet (index.html L1963-1997), ported line for line.
#include <cmath>
#include <cstdint>

inline double resK (double fq)       // Res slider -> ladder feedback (4 = self-oscillation), L2009
{
    const double x = (fq < 0 ? 0 : fq > 20 ? 20 : fq) / 20.0;
    return 4.1 * std::sqrt (x) + 0.4 * std::pow (x, 8.0);
}

struct JunoLadder
{
    double s1 = 0, s2 = 0, s3 = 0, s4 = 0;
    double G = 0, B = 0, G2 = 0, G3 = 0, G4 = 0;
    uint32_t rnd = 22222;

    void reset() { s1 = s2 = s3 = s4 = 0; rnd = 22222; }

    void setCutoff (double fc, double sr)
    {
        const double fmax = sr * 0.45;
        fc = fc < 8 ? 8 : fc > fmax ? fmax : fc;
        const double g = std::tan (3.14159265358979323846 / sr * fc);
        G = g / (1 + g); B = 1 / (1 + g); G2 = G * G; G3 = G2 * G; G4 = G3 * G;
    }

    double process (double in, double k)
    {
        // JS: r=(r*1103515245+12345)&0x7fffffff in doubles (product rounded to 53 bits, then ToInt32)
        double pr = (double) rnd * 1103515245.0;
        pr += 12345.0;
        rnd = (uint32_t) ((uint64_t) pr & 0x7fffffffu);
        const double x = in + ((double) rnd / 2147483647.0 - 0.5) * 2e-5;    // tiny noise floor: lets resonance self-start
        const double S = B * (G3 * s1 + G2 * s2 + G * s3 + s4);
        const double y4lin = (G4 * x + S) / (1 + k * G4);
        const double u = std::tanh (x - k * y4lin);
        double v = (u - s1) * G;  const double y1 = v + s1; s1 = y1 + v;
        v = (y1 - s2) * G;        const double y2 = v + s2; s2 = y2 + v;
        v = (y2 - s3) * G;        const double y3 = v + s3; s3 = y3 + v;
        v = (y3 - s4) * G;        const double y4 = v + s4; s4 = y4 + v;
        return y4 * 1.5 * std::sqrt (1 + k);     // partial make-up for the bass the resonance takes
    }
};

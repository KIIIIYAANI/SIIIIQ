#pragma once
#include <cmath>

// High-quality sample reading between samples: a 16-tap Kaiser-windowed sinc, 512 phases (linearly blended).
// Flat to ~19 kHz at 44.1 kHz, and an exact copy when the position is on a sample. Linear (or 4-point) reading
// at a fixed in-between offset acts as a low-pass: it dulled slices and synced decks.
namespace interp
{
constexpr int taps = 16, half = taps / 2, phases = 512;

struct Table
{
    float c[phases + 1][taps];
    Table()
    {
        auto bessel0 = [] (double x)
        {
            double s = 1.0, t = 1.0;
            for (int k = 1; k < 30; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; }
            return s;
        };
        const double beta = 7.5, fc = 0.97, pi = 3.14159265358979323846;
        for (int p = 0; p <= phases; ++p)
        {
            const double frac = (double) p / phases;
            double sum = 0.0, h[taps];
            for (int k = 0; k < taps; ++k)
            {
                const double x = (double) (k - (half - 1)) - frac;          // taps at i-7 .. i+8
                const double s = std::abs (x) < 1.0e-9 ? fc : std::sin (pi * fc * x) / (pi * x);
                const double w = std::abs (x) >= half ? 0.0 : bessel0 (beta * std::sqrt (1.0 - (x / half) * (x / half))) / bessel0 (beta);
                h[k] = s * w;
                sum += h[k];
            }
            for (int k = 0; k < taps; ++k) c[p][k] = (float) (h[k] / sum);   // unity gain at DC for every phase
        }
    }
};

inline const Table& table() { static const Table t; return t; }

// at(k) returns sample k (the caller wraps or clamps)
template <typename At>
inline float read (At&& at, double pos)
{
    const double fl = std::floor (pos);
    const int i = (int) fl;
    const double t = pos - fl;
    if (t < 1.0e-7) return at (i);
    const auto& tb = table();
    const double fp = t * phases;
    const int p = (int) fp;
    const float a = (float) (fp - p);
    const float* c0 = tb.c[p];
    const float* c1 = tb.c[p + 1];
    float acc = 0.f;
    for (int k = 0; k < taps; ++k)
        acc += at (i - (half - 1) + k) * (c0[k] + a * (c1[k] - c0[k]));
    return acc;
}
} // namespace interp

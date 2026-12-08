// =============================================================================
//  PLEXIS ODS - DspCommon.h
//  Petits utilitaires DSP sans dependance JUCE (testables seuls).
// =============================================================================
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace ods::dsp
{
constexpr double kPi = 3.14159265358979323846;

// Test de finitude par masque binaire : survit a /fp:fast (MSVC) et -ffast-math.
inline bool isFiniteValue (double x) noexcept
{
    return (std::bit_cast<std::uint64_t> (x) & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
}


inline double clampd (double x, double lo, double hi) noexcept { return x < lo ? lo : (x > hi ? hi : x); }
inline double lerp (double a, double b, double t) noexcept { return a + (b - a) * t; }

// softplus(x) = ln(1+e^x), stable aux deux extremes.
inline double softplus (double x) noexcept
{
    if (x > 30.0)  return x;
    if (x < -40.0) return std::exp (x);
    return std::log1p (std::exp (x));
}

// sigmoid(x) = 1/(1+e^-x), stable.
inline double sigmoid (double x) noexcept
{
    if (x >= 0.0) { const double e = std::exp (-x); return 1.0 / (1.0 + e); }
    const double e = std::exp (x);
    return e / (1.0 + e);
}

// -----------------------------------------------------------------------------
//  Condensateur, compagnon trapezoidal :  i_n = G*v_n - h_n,  h_{n+1} = 2*G*v_n - h_n
// -----------------------------------------------------------------------------
struct TrapCap
{
    double G = 0.0, h = 0.0;

    void prepare (double C, double T, double vInit = 0.0) noexcept
    {
        G = 2.0 * C / T;
        h = G * vInit;            // etat DC : courant nul, tension vInit
    }
    void update (double v) noexcept { h = 2.0 * G * v - h; }
};

// -----------------------------------------------------------------------------
//  Lissage de potentiometre (un pole). Appele a cadence "controle".
// -----------------------------------------------------------------------------
struct ControlSmoother
{
    double value = 0.0, target = 0.0, coef = 0.0;

    void prepare (double controlRateHz, double timeConstantSec, double initial) noexcept
    {
        coef   = 1.0 - std::exp (-1.0 / (controlRateHz * timeConstantSec));
        value  = target = initial;
    }
    void setTarget (double t) noexcept { target = t; }
    double tick() noexcept { value += coef * (target - value); return value; }
    void snap() noexcept { value = target; }
};

// -----------------------------------------------------------------------------
//  Courbes de potentiometres. position p dans [0,1] -> fraction de resistance x.
// -----------------------------------------------------------------------------
// Taper "A" (log audio) : x(0.5) ~= 0.15, comme un 15% standard.
inline double taperA (double p) noexcept
{
    constexpr double k = 3.4663;   // e^(k/2) = 5.667  =>  x(0.5) = 0.15
    p = clampd (p, 0.0, 1.0);
    return (std::exp (k * p) - 1.0) / (std::exp (k) - 1.0);
}
inline double taperB (double p) noexcept { return clampd (p, 0.0, 1.0); }

// -----------------------------------------------------------------------------
//  Filtre IIR d'ordre N (forme transposee II) + transformee bilineaire
//     H(s) = sum b_k s^k / sum a_k s^k       (N <= 3)
//  La variable est normalisee (s = w0 * p) pour ameliorer le conditionnement.
// -----------------------------------------------------------------------------
template <int N>
struct IirN
{
    static_assert (N >= 1 && N <= 3);

    std::array<double, N + 1> b {}, a {};
    std::array<double, N>     z {};

    IirN() { b[0] = 1.0; a[0] = 1.0; }

    void reset() noexcept { z.fill (0.0); }

    // Initialise l'etat pour une entree DC constante x0 (evite le transitoire de demarrage).
    void settleTo (double x0) noexcept
    {
        // Sortie DC y = x0 * H(1). Etat TDF-II stationnaire.
        double sb = 0.0, sa = 0.0;
        for (int k = 0; k <= N; ++k) { sb += b[k]; sa += a[k]; }
        const double y = x0 * sb / sa;
        for (int i = 0; i < N; ++i)
        {
            double acc = 0.0;
            for (int k = i + 1; k <= N; ++k) acc += b[k] * x0 - a[k] * y;
            z[i] = acc;
        }
    }

    double process (double x) noexcept
    {
        const double y = b[0] * x + z[0];
        for (int i = 0; i < N - 1; ++i)
            z[i] = b[i + 1] * x - a[i + 1] * y + z[i + 1];
        z[N - 1] = b[N] * x - a[N] * y;
        return y;
    }

    // Coefficients analogiques (ordre croissant en s), puis bilineaire a fs.
    void setFromAnalog (const double* bs, const double* as, double fs, double refHz = 1000.0) noexcept
    {
        const double w0 = 2.0 * kPi * refHz;
        const double c  = 2.0 * fs / w0;       // s/w0 = c (1-z^-1)/(1+z^-1)

        // pb[k] = (1-z^-1)^k (1+z^-1)^(N-k)  (polynomes en z^-1, degre N)
        std::array<std::array<double, N + 1>, N + 1> pb {};
        for (int k = 0; k <= N; ++k)
        {
            std::array<double, N + 1> poly {};
            poly[0] = 1.0;
            int deg = 0;
            auto mul = [&] (double c0, double c1)   // poly *= (c0 + c1 z^-1)
            {
                for (int i = deg + 1; i >= 0; --i)
                    poly[i] = c0 * poly[i] + (i > 0 ? c1 * poly[i - 1] : 0.0);
                ++deg;
            };
            for (int i = 0; i < k; ++i)     mul (1.0, -1.0);
            for (int i = 0; i < N - k; ++i) mul (1.0,  1.0);
            pb[k] = poly;
        }

        std::array<double, N + 1> nb {}, na {};
        double w0k = 1.0, ck = 1.0;
        for (int k = 0; k <= N; ++k)
        {
            const double cb = bs[k] * w0k * ck;
            const double ca = as[k] * w0k * ck;
            for (int i = 0; i <= N; ++i) { nb[i] += cb * pb[k][i]; na[i] += ca * pb[k][i]; }
            w0k *= w0;
            ck  *= c;
        }
        // b_k s^k = b_k (w0 p)^k avec p = c (1-z^-1)/(1+z^-1) : somme ci-dessus exacte.
        const double inv = 1.0 / na[0];
        for (int i = 0; i <= N; ++i) { b[i] = nb[i] * inv; a[i] = na[i] * inv; }
    }
};

} // namespace ods::dsp

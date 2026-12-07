// =============================================================================
//  PLEXIS ODS - Oversampler.h
//
//  Sur-echantillonnage polyphase par cascade de filtres demi-bande FIR
//  (fenetre de Kaiser, ~80 dB), phase lineaire, facteurs 1 / 2 / 4 / 8.
//  Aucune allocation dans le chemin audio. Independant de JUCE.
// =============================================================================
#pragma once

#include <cmath>
#include <vector>

#include "DspCommon.h"

namespace ods::dsp
{
// Fonction de Bessel modifiee I0 (serie).
inline double besselI0 (double x) noexcept
{
    double sum = 1.0, term = 1.0;
    const double q = 0.25 * x * x;
    for (int k = 1; k < 60; ++k) { term *= q / (double (k) * double (k)); sum += term; if (term < 1e-18 * sum) break; }
    return sum;
}

// Etage demi-bande 2x. Longueur L = 4J - 1, coefficients impairs c[j] (j = 0..J-1).
class HalfbandStage
{
public:
    static constexpr int kMaxJ = 40;

    // fpNorm : bord de bande passante normalise a la frequence HAUTE de l'etage (0 < fp < 0.25)
    void design (double fpNorm, double attenuationDb = 80.0)
    {
        const double delta = 0.5 - 2.0 * fpNorm;                         // largeur de transition normalisee
        const double Lraw  = (attenuationDb - 8.0) / (14.357 * delta);   // formule de Kaiser
        J = std::clamp (int (std::ceil ((Lraw + 1.0) / 4.0)), 2, kMaxJ);
        const int M = 2 * J - 1;
        const double beta = 0.1102 * (attenuationDb - 8.7);
        const double i0b  = besselI0 (beta);

        for (int j = 0; j < J; ++j)
        {
            const int m = 2 * j + 1;                                      // decalage impair
            const double sinc = std::sin (kPi * m * 0.5) / (kPi * m * 0.5);
            const double r = double (m) / double (M + 1);                 // (M+1) : fenetre nulle aux bords
            const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
            c[j] = 0.5 * sinc * w;
        }
        reset();
    }

    void reset() noexcept { upBuf.fill (0.0); dnBuf.fill (0.0); upPos = dnPos = 0; }

    int  order() const noexcept { return J; }
    // Latence en echantillons de la frequence BASSE (entree montee + sortie descendue)
    double latencyLow() const noexcept { return double (J) + 0.5 * double (2 * J - 1); }

    // ---- montee : 1 echantillon bas -> 2 echantillons hauts
    void up (double x, double& y0, double& y1) noexcept
    {
        constexpr int N = 2 * kMaxJ;                 // tampon circulaire (puissance de 2 non requise)
        upBuf[upPos] = x;
        upPos = (upPos + 1) % N;
        // centre n' = n - J : x[n'] = upBuf[(upPos - 1 - J)]
        auto at = [&] (int k) { return upBuf[(upPos - 1 - k + 4 * N) % N]; };   // k = 0 : le plus recent
        y0 = at (J);                                 // gain 2 * h0 = 1
        double acc = 0.0;
        for (int j = 0; j < J; ++j)                  // x[n'-j] + x[n'+1+j]
            acc += c[j] * (at (J + j) + at (J - 1 - j));
        y1 = 2.0 * acc;
    }

    // ---- descente : 2 echantillons hauts -> 1 echantillon bas
    double down (double a, double b) noexcept
    {
        constexpr int N = 4 * kMaxJ;
        dnBuf[dnPos] = a; dnPos = (dnPos + 1) % N;
        dnBuf[dnPos] = b; dnPos = (dnPos + 1) % N;
        auto at = [&] (int k) { return dnBuf[(dnPos - 1 - k + 4 * N) % N]; };    // k = 0 : b
        const int Mo = 2 * J - 1;                    // centre : v[t - M]
        double acc = 0.5 * at (Mo);
        for (int j = 0; j < J; ++j)
            acc += c[j] * (at (Mo - (2 * j + 1)) + at (Mo + (2 * j + 1)));
        return acc;
    }

private:
    int J = 4;
    std::array<double, kMaxJ> c {};
    std::array<double, 2 * kMaxJ> upBuf {};
    std::array<double, 4 * kMaxJ> dnBuf {};
    int upPos = 0, dnPos = 0;
};

// -----------------------------------------------------------------------------
class Oversampler
{
public:
    static constexpr int kMaxStages = 3;   // 8x

    void prepare (double baseSampleRate, int log2Factor)
    {
        baseFs = baseSampleRate;
        setFactor (log2Factor);
    }

    // log2Factor : 0 (1x), 1 (2x), 2 (4x), 3 (8x)
    void setFactor (int log2Factor)
    {
        nStages = std::clamp (log2Factor, 0, kMaxStages);
        for (int s = 0; s < kMaxStages; ++s)
        {
            // bord de bande passante : 0.41 * fs_base, normalise a la frequence haute de l'etage s
            const double fHigh = baseFs * double (1 << (s + 1));
            const double fp = std::min (0.41 * baseFs, 0.2375 * fHigh) / fHigh;
            stage[s].design (fp);
        }
    }

    int    factor() const noexcept { return 1 << nStages; }
    double osRate() const noexcept { return baseFs * double (factor()); }

    // Latence totale (echantillons a la frequence de base), arrondie.
    int latencySamples() const noexcept
    {
        double lat = 0.0;
        for (int s = 0; s < nStages; ++s) lat += stage[s].latencyLow() / double (1 << s);
        return int (std::lround (lat));
    }

    void reset() noexcept { for (auto& s : stage) s.reset(); }

    // Traite un echantillon : fn(double) -> double est appele factor() fois a la frequence haute.
    template <class F>
    double process (double x, F& fn) noexcept { return run<0> (x, fn); }

private:
    // Profondeur S connue a la compilation : pas d'acces hors limites possible.
    template <int S, class F>
    double run (double x, F& fn) noexcept
    {
        if constexpr (S >= kMaxStages)
        {
            return fn (x);
        }
        else
        {
            if (S >= nStages) return fn (x);
            double a, b;
            stage[S].up (x, a, b);
            const double ya = run<S + 1> (a, fn);
            const double yb = run<S + 1> (b, fn);
            return stage[S].down (ya, yb);
        }
    }

    double baseFs = 44100.0;
    int nStages = 2;
    std::array<HalfbandStage, kMaxStages> stage;
};

} // namespace ods::dsp

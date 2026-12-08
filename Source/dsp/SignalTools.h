// =============================================================================
//  PLEXIS ODS - SignalTools.h
//
//  Outils de confort, independants du circuit Dumble (sans JUCE) :
//    - NoiseGate : en tete de chaine, avant tout le reste.
//    - Cleaner   : "Rumbling" (passe-haut 12 dB/oct) avant le preampli,
//                  "Harsh"    (passe-bas  12 dB/oct) en fin de chaine.
//
//  Tous tournent a la frequence de base (pas sur-echantillonnee) et sont strictement transparents
//  (echantillon renvoye tel quel, aucun calcul) quand ils sont a leur valeur "Off" :
//    gate : seuil <= kGateOffDb ; rumbling <= kRumbleOffHz ; harsh >= kHarshOffHz.
// =============================================================================
#pragma once

#include "DspCommon.h"

namespace ods::dsp
{
// Biquad Butterworth (Q = 1/sqrt2), forme transposee II, passe-haut ou passe-bas.
class Butter2
{
public:
    void set (double fc, double fs, bool highPass) noexcept
    {
        fc = clampd (fc, 1.0, 0.45 * fs);
        const double w = std::tan (kPi * fc / fs), q = 0.7071067811865476;
        const double n = 1.0 / (1.0 + w / q + w * w);
        if (highPass) { b0 = n; b1 = -2.0 * n; b2 = n; }
        else          { b0 = w * w * n; b1 = 2.0 * w * w * n; b2 = w * w * n; }
        a1 = 2.0 * (w * w - 1.0) * n;
        a2 = (1.0 - w / q + w * w) * n;
    }
    double process (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() noexcept { z1 = z2 = 0.0; }

private:
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
};

// ----------------------------------------------------------------------------- Cleaner
class Cleaner
{
public:
    static constexpr double kRumbleOffHz = 20.0,    kRumbleMaxHz = 250.0;
    static constexpr double kHarshMinHz  = 4000.0,  kHarshOffHz  = 20000.0;

    void prepare (double sampleRate) noexcept { fs = sampleRate; hp.reset(); lp.reset(); hpOn = lpOn = false; hpHz = lpHz = -1.0; }

    void setRumbling (double hz) noexcept
    {
        hpOn = hz > kRumbleOffHz + 0.01;
        if (hpOn && hz != hpHz) { hp.set (hz, fs, true); }
        if (! hpOn) hp.reset();
        hpHz = hz;
    }
    void setHarsh (double hz) noexcept
    {
        lpOn = hz < kHarshOffHz - 1.0;
        if (lpOn && hz != lpHz) { lp.set (hz, fs, false); }
        if (! lpOn) lp.reset();
        lpHz = hz;
    }

    double processLow (double x) noexcept  { return hpOn ? hp.process (x) : x; }    // avant le preampli
    double processHigh (double x) noexcept { return lpOn ? lp.process (x) : x; }    // fin de chaine

private:
    double fs = 48000.0, hpHz = -1.0, lpHz = -1.0;
    bool hpOn = false, lpOn = false;
    Butter2 hp, lp;
};

// ----------------------------------------------------------------------------- NoiseGate
// Detecteur de crete (attaque 0,1 ms, relache 25 ms : ondulation < 2 dB meme sur un Mi grave) -> hysteresis 4 dB -> maintien 25 ms ->
// gain lisse : ouverture 90 % en ~0,6 ms (< 1 ms, sans clic), fermeture ~120 ms (pas de pompage).
class NoiseGate
{
public:
    static constexpr double kOffDb = -89.5;     // seuil <= kOffDb : gate desactivee

    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        auto coef = [this] (double tau) { return 1.0 - std::exp (-1.0 / (tau * fs)); };
        cEnvAtk = coef (0.0001); cEnvRel = coef (0.025);
        cOpen = coef (0.00025);   cClose = coef (0.12);
        holdSamples = int (0.025 * fs);
        env = 0.0; gain = 1.0; open = true; hold = holdSamples;
    }

    void setThresholdDb (double db) noexcept
    {
        const bool en = db > kOffDb;
        if (en && ! enabled) { open = true; hold = holdSamples; }     // activation : on part ouvert, avec maintien
        enabled = en;
        thrOpen  = std::pow (10.0, db / 20.0);
        thrClose = std::pow (10.0, (db - 4.0) / 20.0);
    }
    void setRangeDb (double db) noexcept { floorGain = std::pow (10.0, -clampd (db, 0.0, 60.0) / 20.0); }

    double process (double x) noexcept
    {
        if (! enabled && gain >= 1.0) return x;           // transparent : aucun calcul

        const double a = std::fabs (x);
        env += (a > env ? cEnvAtk : cEnvRel) * (a - env);

        if (enabled)
        {
            if (env > thrOpen)       { open = true; hold = holdSamples; }
            else if (open)
            {
                if (env < thrClose && --hold <= 0) open = false;
            }
        }
        else open = true;

        const double target = open ? 1.0 : floorGain;
        gain += (target > gain ? cOpen : cClose) * (target - gain);
        if (open && 1.0 - gain < 1.0e-7) gain = 1.0;
        return x * gain;
    }

    double currentGain() const noexcept { return gain; }
    bool isOpen() const noexcept { return open; }

private:
    double fs = 48000.0, env = 0.0, gain = 1.0, floorGain = 0.01;
    double cEnvAtk = 0.1, cEnvRel = 0.01, cOpen = 0.05, cClose = 0.0002;
    double thrOpen = 0.0, thrClose = 0.0;
    int holdSamples = 1200, hold = 0;
    bool enabled = false, open = true;
};

} // namespace ods::dsp

// =============================================================================
//  PLEXIS ODS - JfetStage.h
//
//  Entree "FET" du schema #124 : etage source commune a JFET (NTE452) alimente
//  en 12 V (LM7812), polarisation automatique (Rs = 8.2k decouplee par 4.7 uF),
//  charge de drain Rd, grille tiree par 3.3 MOhm, sortie par 4.7 uF vers un
//  trimpot de niveau.
//
//  ATTENTION : les parametres du NTE452 (Idss, Vp) sont des ESTIMATIONS
//  (le schema ne donne pas la fiche) - voir README, section "Hypotheses".
// =============================================================================
#pragma once

#include "DspCommon.h"

namespace ods::dsp
{
struct JfetConfig
{
    double vdd  = 12.0;       // LM7812
    double Rd   = 10.0e3;     // charge de drain
    double Rs   = 8.2e3;      // resistance de source
    double Cs   = 4.7e-6;     // decouplage de source
    double Idss = 6.0e-3;     // estimation
    double Vp   = -3.0;       // tension de pincement (estimation)
    double Cout = 4.7e-6;     // liaison de sortie
    double Rtrim = 10.0e3;    // trimpot de niveau apres la liaison
};

class JfetStage
{
public:
    void prepare (const JfetConfig& cfg, double sampleRate) noexcept
    {
        c = cfg;
        T = 1.0 / sampleRate;

        // Point de repos : Id = Idss (1 - Vgs/Vp)^2 avec Vgs = -Id*Rs
        double lo = 0.0, hi = std::fabs (c.Vp) / c.Rs;
        for (int i = 0; i < 80; ++i)
        {
            const double id = 0.5 * (lo + hi);
            (idOf (-id * c.Rs) > id ? lo : hi) = id;
        }
        idQ = 0.5 * (lo + hi);
        vs  = idQ * c.Rs;
        vdQ = c.vdd - c.Rd * idQ;
        kTauS = std::exp (-T / (c.Rs * c.Cs));

        // Sortie : passe-haut Cout / Rtrim (un pole), applique sur la tension de drain.
        const double wc = 1.0 / (c.Cout * c.Rtrim);
        kHp = std::exp (-wc * T);
        hpX = vdQ; hpY = 0.0;
    }

    void resetState() noexcept { vs = idQ * c.Rs; hpX = vdQ; hpY = 0.0; }

    double quiescentDrainVoltage() const noexcept { return vdQ; }
    double smallSignalGain() const noexcept
    {
        const double vgs = -idQ * c.Rs;
        const double gm  = -2.0 * c.Idss / c.Vp * (1.0 - vgs / c.Vp);
        return -gm * c.Rd;
    }

    // x : tension a la grille (V) ; retourne la composante alternative du drain apres Cout (avant trimpot).
    double process (double x) noexcept
    {
        // Conduction de grille : ecretage doux a ~ +0.7 V (jonction grille-canal).
        const double vg = (x > 0.0) ? 0.7 * std::tanh (x / 0.7) : x;
        const double vgs = vg - vs;
        double id = idOf (vgs);

        // Tension de drain, saturation douce entre (vs + 0.3) et vdd.
        double vd = c.vdd - c.Rd * id;
        const double vmin = vs + 0.3;
        vd = vmin + softplusScaled (vd - vmin, 0.15);
        vd = c.vdd - softplusScaled (c.vdd - vd, 0.05);
        id = (c.vdd - vd) / c.Rd;

        const double vsInf = id * c.Rs;
        vs = vsInf + (vs - vsInf) * kTauS;

        // passe-haut 1 pole : y[n] = k (y[n-1] + x[n] - x[n-1])
        const double y = kHp * (hpY + vd - hpX);
        hpX = vd; hpY = y;
        return y;
    }

private:
    double idOf (double vgs) const noexcept
    {
        const double u = 1.0 - vgs / c.Vp;       // Vp < 0 : Id = Idss (1 - Vgs/Vp)^2
        return (u <= 0.0) ? 0.0 : c.Idss * u * u;
    }
    static double softplusScaled (double x, double s) noexcept { return s * softplus (x / s); }

    JfetConfig c;
    double T = 1.0 / 176400.0;
    double idQ = 0.0, vs = 0.0, vdQ = 0.0, kTauS = 0.0, kHp = 0.0, hpX = 0.0, hpY = 0.0;
};

} // namespace ods::dsp

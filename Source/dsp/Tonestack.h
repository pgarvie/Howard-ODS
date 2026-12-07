// =============================================================================
//  PLEXIS ODS - Tonestack.h
//
//  1) OdsTonestack : pile Treble/Middle/Bass du schema #124 (topologie
//     Bassman/TMB). Fonction de transfert dérivee symboliquement par
//     tools/derive_tonestack.py (analyse nodale), voir TonestackCoeffs.inc.
//        C1 = 330 pF, C2 = 0.1 uF, C3 = 0.05 uF, R4 (pente) = 100k,
//        Treble 250k, Bass 250k (+1.8k), Middle 100k, charge = Volume 1 MOhm.
//     - Rock / Jazz : voir TonestackConfig::jazz*
//     - PAB : les references de masse (Bass / Middle) sont levees -> resistances
//             de 22 MOhm vers la masse. Aucun "boost" ajoute artificiellement :
//             l'absence de perte d'insertion + la bande passante du reseau
//             produisent le gain et les mediums.
//
//  2) VolumeNetwork : Volume 1MA + capa Bright 300 pF + reseau Deep
//     (270k + (0.01uF // 1M) + 10k vers la masse), tension a vide du curseur.
// =============================================================================
#pragma once

#include "DspCommon.h"

namespace ods::dsp
{
// -----------------------------------------------------------------------------
struct TonestackConfig
{
    double C1 = 330.0e-12, C2 = 0.1e-6, C3 = 0.05e-6;
    double R1 = 250.0e3;       // Treble
    double R2 = 250.0e3;       // Bass
    double R3 = 100.0e3;       // Middle
    double R4 = 100.0e3;       // pente (slope)
    double bassFloor = 1.8e3;  // 1.8k sous le potentiometre Bass
    double RL = 1.0e6;         // Volume 1MA
    double rLift = 22.0e6;     // references de masse quand le PAB est actif

    // Mode Jazz (modele comportemental du commutateur Rock/Jazz) :
    // pente plus raide (R4 + 100k du commutateur) et condensateur de pont reduit.
    double jazzR4Add = 100.0e3;
    double jazzC1Scale = 0.15;
};

class OdsTonestack
{
public:
    // Position des potentiometres dans [0,1] (0 = minimum, 1 = maximum).
    // pabAmount dans [0,1] (0 = normal, 1 = PAB engage ; interpolation logarithmique)
    // jazzAmount dans [0,1].
    void update (double treble, double middle, double bass,
                 double pabAmount, double jazzAmount, double fs) noexcept
    {
        const double eps = 200.0;
        const double Rtt = (1.0 - treble) * cfg.R1 + eps;
        const double Rtb = treble * cfg.R1 + eps;
        double Rbass = bass   * cfg.R2 + cfg.bassFloor;
        double Rmid  = middle * cfg.R3 + 100.0;

        // Interpolation log vers 22M (relais PAB)
        Rbass = std::exp (lerp (std::log (Rbass), std::log (cfg.rLift), pabAmount));
        Rmid  = std::exp (lerp (std::log (Rmid),  std::log (cfg.rLift), pabAmount));

        const double R4  = cfg.R4 + jazzAmount * cfg.jazzR4Add;
        const double C1  = cfg.C1 * lerp (1.0, cfg.jazzC1Scale, jazzAmount);

        double b[4], a[4];
        coefficients (C1, cfg.C2, cfg.C3, R4, Rtt, Rtb, Rbass, Rmid, cfg.RL, b, a);
        iir.setFromAnalog (b, a, fs);
        lastB = { b[0], b[1], b[2], b[3] };
        lastA = { a[0], a[1], a[2], a[3] };
    }

    void reset() noexcept { iir.reset(); }
    void settleTo (double x0) noexcept { iir.settleTo (x0); }
    double process (double x) noexcept { return iir.process (x); }

    // Reponse analogique exacte |H(jw)| (pour les tests et l'affichage).
    double analogMagnitude (double freqHz) const noexcept
    {
        const double w = 2.0 * kPi * freqHz;
        auto poly = [&] (const std::array<double, 4>& p, double& re, double& im)
        {
            re = p[0] - p[2] * w * w;
            im = p[1] * w - p[3] * w * w * w;
        };
        double nr, ni, dr, di;
        poly (lastB, nr, ni); poly (lastA, dr, di);
        return std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
    }

    TonestackConfig cfg;

private:
    static void coefficients (double C1, double C2, double C3, double R4,
                              double Rtt, double Rtb, double Rbass, double Rmid, double RL,
                              double* b, double* a) noexcept
    {
#include "TonestackCoeffs.inc"
    }

    IirN<3> iir;
    std::array<double, 4> lastB { 1, 0, 0, 0 }, lastA { 1, 0, 0, 0 };
};

// -----------------------------------------------------------------------------
//  Volume (1MA) + Bright (300 pF) + Deep, tension a vide au curseur.
//  Fournit aussi la resistance de Thevenin basse frequence au curseur.
// -----------------------------------------------------------------------------
struct VolumeConfig
{
    double Rpot = 1.0e6;
    double Cbright = 300.0e-12;
    double Rdeep1 = 270.0e3, Rdeep2 = 10.0e3, Rdeep3 = 1.0e6, Cdeep = 0.01e-6;
};

class VolumeNetwork
{
public:
    // position : rotation du potentiometre [0,1] ; bright/deep : 0/1 (lisses ok)
    void update (double position, bool bright, bool deep, double fs) noexcept
    {
        const double x = std::max (taperA (position), 1.0e-4);
        const double Rbot = x * cfg.Rpot;
        const double Rtop = std::max ((1.0 - x) * cfg.Rpot, 100.0);

        // Admittances : Y(s) = (p0 + p1 s) / (q0 + q1 s [+ q2 s^2])
        // Top : (1 + s Rtop Cb)/Rtop  (Cb = 0 si bright coupe)
        const double Cb = bright ? cfg.Cbright : 0.0;
        // Bot : 1/Rbot
        // Deep : Y = (1 + s tauD) / (Ra + R3 + s Ra tauD)   avec tauD = R3*Cd, Ra = R1+R2
        const double Ra = cfg.Rdeep1 + cfg.Rdeep2;
        const double tauD = cfg.Rdeep3 * cfg.Cdeep;

        // H = Ytop / (Ytop + Ybot + Ydeep)
        // Ytop = (1 + s tb)/Rtop ; Ydeep = (1 + s tauD)/(Ra + R3 + s Ra tauD) [si deep]
        const double tb = Rtop * Cb;
        double b[3], a[3];
        if (deep)
        {
            const double dd0 = Ra + cfg.Rdeep3, dd1 = Ra * tauD;
            // Num = (1 + s tb) * (dd0 + dd1 s) / Rtop
            // Den = (Ytop + Ybot)(dd0 + dd1 s) + (1 + s tauD)
            const double yt0 = 1.0 / Rtop, yt1 = tb / Rtop, yb0 = 1.0 / Rbot;
            b[0] = yt0 * dd0;
            b[1] = yt0 * dd1 + yt1 * dd0;
            b[2] = yt1 * dd1;
            const double s0 = yt0 + yb0, s1 = yt1;
            a[0] = s0 * dd0 + 1.0;
            a[1] = s0 * dd1 + s1 * dd0 + tauD;
            a[2] = s1 * dd1;
        }
        else
        {
            const double yt0 = 1.0 / Rtop, yt1 = tb / Rtop, yb0 = 1.0 / Rbot;
            b[0] = yt0; b[1] = yt1; b[2] = 0.0;
            a[0] = yt0 + yb0; a[1] = yt1; a[2] = 0.0;
        }

        // Ordre 1 ou 2 : on passe par IirN<2> (un polynome d'ordre 1 laisse b2=a2=0).
        iir.setFromAnalog (b, a, fs);

        // Resistance de Thevenin en continu au curseur (Rtop || Rbot || Rdeep(DC))
        const double Gdeep = deep ? 1.0 / (Ra + cfg.Rdeep3) : 0.0;
        thevenin = 1.0 / (1.0 / Rtop + 1.0 / Rbot + Gdeep);
    }

    void reset() noexcept { iir.reset(); }
    void settleTo (double x0) noexcept { iir.settleTo (x0); }
    double process (double x) noexcept { return iir.process (x); }
    double theveninResistance() const noexcept { return thevenin; }

    VolumeConfig cfg;

private:
    IirN<2> iir;
    double thevenin = 100.0e3;
};

} // namespace ods::dsp

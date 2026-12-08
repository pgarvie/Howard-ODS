// =============================================================================
//  PLEXIS ODS - TriodeStage.h
//
//  Etage a triode "white-box" : modele de Norman Koren (courant de plaque),
//  courant de grille (type Dempwolf/Zolzer), et resolution nodale implicite
//  a chaque echantillon (Newton 1D, condensateurs en compagnon trapezoidal).
//
//        Vs --Rs//Cbp--+--- grille (Cin = Cgk + Miller, Rg, Ig)
//                      |
//     B+ --Rp--+-------+--- plaque (Cpl, snubber Rsn+Csn) --Cc--+--Rl-- GND
//              |                                               |
//            Ip(Ep,Vgk)                                       Vout = tension aux bornes de Rl
//              |
//     cathode : Rk // Ck  (Vk suit un exponentiel exact entre deux echantillons)
//
//  Unites SI (V, A, ohm, F). Entree : source de Thevenin (Vs, Rs).
//  Sortie : tension alternative aux bornes de la charge Rl (apres Cc).
// =============================================================================
#pragma once

#include "DspCommon.h"

namespace ods::dsp
{
// -----------------------------------------------------------------------------
//  Modele de tube (Koren) + courant de grille
// -----------------------------------------------------------------------------
struct TriodeModel
{
    // 12AX7 / 7025 (valeurs Koren d'origine)
    double mu = 100.0, ex = 1.4, kg1 = 1060.0, kp = 600.0, kvb = 300.0;
    // Courant de grille : Ig = Gg * ( softplus(Cg*Vgk) / Cg )^xi
    double Gg = 6.06e-4, Cg = 11.5, xi = 1.2;

    struct PlateEval { double ip, dIp_dEp, dIp_dVgk; };

    PlateEval plate (double ep, double vgk) const noexcept
    {
        if (ep < 1.0e-3) ep = 1.0e-3;
        const double s    = std::sqrt (kvb + ep * ep);
        const double arg  = kp * (1.0 / mu + vgk / s);
        const double L    = softplus (arg);
        const double sg   = sigmoid (arg);
        const double E1   = ep / kp * L;
        if (E1 <= 1.0e-12) return { 0.0, 0.0, 0.0 };

        const double dE1dVgk = ep * sg / s;
        const double dE1dEp  = L / kp - ep * ep * vgk * sg / (s * s * s);
        const double E1ex1   = std::pow (E1, ex - 1.0);
        const double k2      = 2.0 / kg1;
        return { k2 * E1ex1 * E1, k2 * ex * E1ex1 * dE1dEp, k2 * ex * E1ex1 * dE1dVgk };
    }

    // Courant de grille (entrant dans la grille) et sa derivee.
    void grid (double vgk, double& ig, double& dig) const noexcept
    {
        const double u = softplus (Cg * vgk) / Cg;
        if (u < 1.0e-9) { ig = 0.0; dig = 0.0; return; }
        const double up = std::pow (u, xi - 1.0);
        ig  = Gg * up * u;
        dig = Gg * xi * up * sigmoid (Cg * vgk);
    }
};

// -----------------------------------------------------------------------------
//  Configuration d'un etage
// -----------------------------------------------------------------------------
struct TriodeStageConfig
{
    TriodeModel tube;

    double Rp       = 100.0e3;   // charge de plaque
    double Rk       = 1.5e3;     // resistance de cathode
    double Ck       = 10.0e-6;   // condensateur de decouplage de cathode (0 = non decouple)
    double epTarget = 190.0;     // tension de plaque mesuree (fixe B+ par resolution du point de repos)

    double Rg       = 10.0e6;    // fuite de grille
    double Cgk      = 4.0e-12;   // capacite grille-cathode + cablage
    double Cgp      = 1.7e-12;   // capacite grille-plaque (effet Miller)
    double Cbp      = 0.0;       // condensateur en parallele sur la resistance serie (bleed)
    double Rfb      = 0.0;       // retour plaque->grille (0 = aucun), ajoute un Miller resistif

    double Cpl      = 8.0e-12;   // capacite parasite de plaque
    double Rsn      = 1.0e3;     // snubber : resistance serie
    double Csn      = 0.0;       // snubber : capacite (270 pF sur V2A/V2B), 0 = absent

    double Cc       = 0.05e-6;   // condensateur de liaison
    double Rl       = 1.0e6;     // charge resistive vue apres Cc
};

// -----------------------------------------------------------------------------
//  Etage
// -----------------------------------------------------------------------------
class TriodeStage
{
public:
    // Resolution du point de repos : trouve Vk et Ik tels que Vk = Rk * Ip(epTarget, -Vk).
    struct Quiescent { double vk, ip, bplus; };

    static Quiescent solveQuiescent (const TriodeStageConfig& c) noexcept
    {
        double lo = 0.0, hi = 20.0;                    // Vk dans [0, 20] V
        for (int i = 0; i < 80; ++i)
        {
            const double vk = 0.5 * (lo + hi);
            const double ip = c.tube.plate (c.epTarget, -vk).ip;
            (vk < c.Rk * ip ? lo : hi) = vk;
        }
        const double vk = 0.5 * (lo + hi);
        const double ip = c.tube.plate (c.epTarget, -vk).ip;
        return { vk, ip, c.epTarget + c.Rp * ip };
    }

    void prepare (const TriodeStageConfig& cfg, double sampleRate, double RsInit = 33.0e3) noexcept
    {
        c = cfg;
        T = 1.0 / sampleRate;

        const auto q = solveQuiescent (c);
        vkQ = q.vk;  ipQ = q.ip;  bplus = q.bplus;
        vk = vkQ;    ep = c.epTarget;
        kTau = (c.Ck > 0.0) ? std::exp (-T / (c.Rk * c.Ck)) : 0.0;

        // Gain petit signal au repos -> capacite de Miller et retour plaque-grille.
        const auto pe = c.tube.plate (c.epTarget, -vkQ);
        const double Rac = 1.0 / (1.0 / c.Rp + 1.0 / c.Rl);
        const double gm = pe.dIp_dVgk, ga = pe.dIp_dEp;
        const double cathodeFb = (c.Ck > 0.0) ? 1.0 : (1.0 + gm * c.Rk);
        smallSignalGain = -gm * Rac / ((1.0 + ga * Rac) * cathodeFb);
        const double Cin = c.Cgk + c.Cgp * (1.0 + std::fabs (smallSignalGain));
        cinMiller = Cin;
        GrFb = (c.Rfb > 0.0) ? (1.0 + std::fabs (smallSignalGain)) / c.Rfb : 0.0;

        // Compagnons : etat initial = point de repos DC.
        capIn .prepare (Cin,    T, 0.0);
        capBp .prepare (c.Cbp,  T, 0.0);
        capPl .prepare (c.Cpl,  T, ep);
        capSn .prepare (c.Csn,  T, ep);
        capCc .prepare (c.Cc,   T, ep);

        Rs = RsInit;
        refreshSource();
        refreshPlateLinear();
    }

    // Retour au point de repos sans re-resoudre le point de polarisation (leger, sans allocation).
    void resetState() noexcept
    {
        vk = vkQ;  ep = c.epTarget;  vgLast = 0.0;
        capIn .prepare (cinMiller, T, 0.0);
        capBp .prepare (c.Cbp,    T, 0.0);
        capPl .prepare (c.Cpl,    T, ep);
        capSn .prepare (c.Csn,    T, ep);
        capCc .prepare (c.Cc,     T, ep);
        refreshSource();
        refreshPlateLinear();
    }

    void setSourceResistance (double r) noexcept { Rs = std::max (r, 50.0); refreshSource(); }
    void setLoadResistance   (double r) noexcept { c.Rl = std::max (r, 1.0e3); refreshPlateLinear(); }

    double quiescentPlateVoltage() const noexcept { return c.epTarget; }
    double supplyVoltage()  const noexcept { return bplus; }
    double smallSignalVoltageGain() const noexcept { return smallSignalGain; }
    double plateVoltage()   const noexcept { return ep; }
    double cathodeVoltage() const noexcept { return vk; }
    double lastGridVoltage() const noexcept { return vgLast; }

    // vs : tension de la source de Thevenin (V). Retourne la tension AC aux bornes de Rl.
    double process (double vs) noexcept
    {
        // ------------------------------------------------------------- grille
        const double Gleak = 1.0 / c.Rg + GrFb + capIn.G;
        const double num0  = G1 * vs - capBp.h + capIn.h;      // courants "forces" cote grille
        double vg = num0 / (G1 + Gleak);                        // solution sans courant de grille

        double ig = 0.0;
        if (vg - vk > -0.6)
        {
            // f(vg) = num0 - G1*vg - Gleak*vg - Ig(vg-vk) ;  Newton monotone depuis la droite
            for (int it = 0; it < 6; ++it)
            {
                double d;
                c.tube.grid (vg - vk, ig, d);
                const double f  = num0 - (G1 + Gleak) * vg - ig;
                const double fp = -(G1 + Gleak) - d;
                const double dx = f / fp;
                vg -= dx;
                if (std::fabs (dx) < 1.0e-5) break;
            }
            double dummy;
            c.tube.grid (vg - vk, ig, dummy);
        }
        vgLast = vg;

        // ------------------------------------------------------------- plaque
        const double vgk = vg - vk;
        const double Hsum = capPl.h + capSn.h * snubScale + capCc.h * coupScale;
        const double Gtot = capPl.G + snubG + coupG;
        const double B    = bplus;

        double lo = 1.0e-3, hi = B * 1.5 + 50.0;
        double x  = clampd (ep, lo, hi);
        double ipLast = 0.0;
        for (int it = 0; it < 8; ++it)
        {
            const auto pe = c.tube.plate (x, vgk);
            ipLast = pe.ip;
            const double f  = (B - x) * invRp - pe.ip - Gtot * x + Hsum;
            const double fp = -invRp - pe.dIp_dEp - Gtot;
            if (f > 0.0) lo = x; else hi = x;
            double xn = x - f / fp;
            // Garde-fou (bissection) seulement pour un grand pas qui sort du crochet. Un pas minuscule
            // (solution deja atteinte, typique au repos) est accepte : sinon on bissectait 20 fois pour rien.
            if (std::fabs (xn - x) >= 1.0e-6 && ! (xn > lo && xn < hi)) xn = 0.5 * (lo + hi);
            else if (xn < lo) xn = lo;
            else if (xn > hi) xn = hi;
            const double dx = xn - x;
            x = xn;
            ipLast += pe.dIp_dEp * dx;          // Ip au point converge (evite une evaluation de plus)
            if (std::fabs (dx) < 1.0e-5) break;
        }
        ep = x;

        // ------------------------------------------------- sortie et etats
        const double iCc = (capCc.G * ep - capCc.h) * coupScale;   // courant dans Cc -> Rl
        const double vo  = iCc * c.Rl;

        const double ipNow = ipLast;

        capIn.update (vg);
        capBp.update (vs - vg);
        capPl.update (ep);
        if (c.Csn > 0.0)
        {
            const double iSn = (capSn.G * ep - capSn.h) * snubScale;
            capSn.update (ep - iSn * c.Rsn);
        }
        capCc.update (ep - vo);

        // cathode : exponentiel exact (courant gele sur l'echantillon)
        const double ik = ipNow + ig;
        const double vkInf = ik * c.Rk;
        vk = (c.Ck > 0.0) ? vkInf + (vk - vkInf) * kTau : vkInf;

        return vo;
    }

private:
    void refreshSource() noexcept
    {
        G1 = 1.0 / Rs + capBp.G;
    }
    void refreshPlateLinear() noexcept
    {
        invRp     = 1.0 / c.Rp;
        snubScale = (c.Csn > 0.0) ? 1.0 / (1.0 + capSn.G * c.Rsn) : 0.0;
        snubG     = capSn.G * snubScale;
        coupScale = 1.0 / (1.0 + capCc.G * c.Rl);
        coupG     = capCc.G * coupScale;
    }

    TriodeStageConfig c;
    double T = 1.0 / 176400.0;
    double bplus = 300.0, vkQ = 1.3, ipQ = 1.0e-3;
    double vk = 1.3, ep = 190.0, vgLast = 0.0;
    double kTau = 0.0;
    double Rs = 33.0e3, G1 = 0.0, GrFb = 0.0;
    double invRp = 1.0e-5, snubScale = 0.0, snubG = 0.0, coupScale = 1.0, coupG = 0.0;
    double smallSignalGain = -50.0, cinMiller = 0.0;
    TrapCap capIn, capBp, capPl, capSn, capCc;
};

} // namespace ods::dsp

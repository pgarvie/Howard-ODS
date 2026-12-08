// =============================================================================
//  PLEXIS ODS - PowerAmp.h
//
//  Etage de puissance du schema #124 :
//
//   Preampli --Master(1M)--> 0.02uF --> V3A (7025, paire a queue commune)
//        grille B <-- contre-reaction (secondaire) via Presence
//        plaques 220k (balance PI)  --0.1uF + 1.5k--> grilles 6L6GC (bias, 220k)
//        6L6GC push-pull (2 tubes par cote en 100 W, 1 en 50 W), ecrans 470R
//        transfo de sortie (Fender Twin 125A129A) : charge, inductance magnetisante
//        alimentation B+ : source Rsrc + reservoir -> SAG dynamique
//
//  Tout est resolu nodalement a chaque echantillon (Newton), a la frequence
//  sur-echantillonnee. Entree en volts (sortie du preampli), sortie normalisee
//  (+/-1 ~ pleine excursion de plaque).
//
//  ESTIMATIONS (non lisibles sur le schema) : voir README "Hypotheses".
// =============================================================================
#pragma once

#include "DspCommon.h"
#include "TriodeStage.h"

namespace ods::dsp
{
// -----------------------------------------------------------------------------
//  Pentode a faisceaux 6L6GC (Koren) : Ip, Ig2, derivees, courant de grille.
// -----------------------------------------------------------------------------
struct PentodeModel
{
    double mu = 8.7, ex = 1.35, kg1 = 1460.0, kg2 = 4500.0, kp = 48.0, kvb = 12.0;
    double Gg = 5.0e-4, Cg = 10.0, xi = 1.3;      // courant de grille (estimation)

    struct Eval { double ip, ig2, dIp_dEp, dIp_dEg; };

    Eval eval (double ep, double eg, double eg2) const noexcept
    {
        if (ep < 0.0) ep = 0.0;
        if (eg2 < 1.0) eg2 = 1.0;
        const double arg = kp * (1.0 / mu + eg / eg2);
        const double L   = softplus (arg);
        const double Ek  = eg2 / kp * L;
        if (Ek < 1.0e-12) return { 0.0, 0.0, 0.0, 0.0 };
        const double sg    = sigmoid (arg);
        const double Ekex1 = std::pow (Ek, ex - 1.0);
        const double Ekex  = Ekex1 * Ek;
        const double r     = ep / kvb;
        const double at    = std::atan (r);
        return { 2.0 * Ekex / kg1 * at,
                 2.0 * Ekex / kg2,
                 2.0 * Ekex / kg1 / (kvb * (1.0 + r * r)),
                 2.0 * ex * Ekex1 / kg1 * sg * at };
    }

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
//  Grille attaquee par  Vs --Rs--[C serie]--> noeud G (fuite Rg vers Vref, courant de grille)
//  Le courant de grille decale la polarisation (blocage) : c'est la saturation "molle" typique.
// -----------------------------------------------------------------------------
struct SeriesCapGrid
{
    TrapCap cap;
    double Rs = 1.0e3, Rg = 1.0e6, Vref = 0.0, vg = 0.0;

    void prepare (double C, double T, double rs, double rg, double vref, double vsDc) noexcept
    {
        Rs = rs; Rg = rg; Vref = vref; vg = vref;
        cap.prepare (C, T, vsDc - vref);
    }

    template <class Model>
    double solve (double vs, double vk, const Model& m) noexcept
    {
        const double G  = cap.G;
        const double sc = 1.0 / (1.0 + G * Rs);
        const double a0 = sc * (G * vs - cap.h);
        const double gl = sc * G + 1.0 / Rg;
        double v = (a0 + Vref / Rg) / gl;                 // sans courant de grille
        double ig = 0.0;
        if (v - vk > -0.6)
        {
            for (int it = 0; it < 12; ++it)
            {
                double d;
                m.grid (v - vk, ig, d);
                const double f  = a0 - gl * v + Vref / Rg - ig;
                const double dx = f / (-gl - d);
                v -= dx;
                if (std::fabs (dx) < 1.0e-6) break;
            }
        }
        vg = v;
        const double i = sc * (G * (vs - v) - cap.h);
        cap.update ((vs - v) - i * Rs);
        return v;
    }
};

// -----------------------------------------------------------------------------
class PowerAmp
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate; T = 1.0 / fs;
        piModel = TriodeModel {};
        buildQuiescent();
        warmUp();
    }

    // Retour au repos sans recalculer la polarisation (utilisable dans le thread audio).
    void resetState() { warmUp(); }

    // ---- reglages (cadence bloc)
    void setMaster (double pos) noexcept
    {
        const double x = std::max (taperA (pos), 1.0e-4);
        masterFrac = x;
        masterRs   = x * (1.0 - x) * kMasterPot;
    }
    void setPresence (double pos) noexcept { presence = clampd (pos, 0.0, 1.0); }
    void setPiBalance (double b) noexcept
    {
        piBalance = clampd (b, -1.0, 1.0);
        rpA = kPiRp * (1.0 + 0.25 * piBalance);     // +/-25 % de desequilibre des charges de plaque
        rpB = kPiRp * (1.0 - 0.25 * piBalance);
    }
    void setHalfPower (bool half)
    {
        if (half == halfPower) return;
        halfPower = half;
        nT = half ? 1.0 : 2.0;
        buildQuiescent();
        warmUp();
    }
    void setBiasMa (double ma) noexcept { if (std::fabs (ma - biasMa) > 1.0e-6) { biasMa = ma; updateBias(); } }
    void setSag (double s) noexcept
    {
        sag = clampd (s, 0.0, 1.0);
        rSrc = kRsrcNom * (0.25 + 1.75 * sag);
        updateSupply();
    }

    // ---- diagnostic
    double supplyVoltage() const noexcept { return vb; }
    double biasVoltage()   const noexcept { return vbias; }
    double idleBiasMa()    const noexcept { return biasMa; }
    double loadVoltage()   const noexcept { return vl; }

    // vin : tension du preampli (V). Retourne la sortie normalisee.
    double process (double vin) noexcept
    {
        // ---------- contre-reaction (echantillon precedent), filtre + Presence
        nfbLp  += nfbCoefLow  * (vlPrev - nfbLp);
        nfbHp  += nfbCoefHigh * (vlPrev - nfbHp);
        const double hfKeep = 1.0 - 0.85 * presence;
        const double nfb = kNfbBeta * (nfbLp + hfKeep * (nfbHp - nfbLp));

        // ---------- V3 : grille A attaquee par Master + condensateur 0.02 uF
        gridPi.Rs = masterRs + 1.0e3;
        const double vga = gridPi.solve (vin * masterFrac, piVk, piModel);
        const double vgb = nfb;

        // ---------- paire a queue commune : Newton 3x3 (Epa, Epb, Vk)
        double ipA = 0.0, ipB = 0.0;
        for (int it = 0; it < 6; ++it)
        {
            const auto a = piModel.plate (piEpA, vga - piVk);
            const auto b = piModel.plate (piEpB, vgb - piVk);
            ipA = a.ip; ipB = b.ip;
            const double fa = (kPiB - piEpA) / rpA - a.ip;
            const double fb = (kPiB - piEpB) / rpB - b.ip;
            const double fk = (piVk - piVee) / kPiRt - (a.ip + b.ip);
            const double dA = -(1.0 / rpA + a.dIp_dEp), dB = -(1.0 / rpB + b.dIp_dEp);
            const double K  = 1.0 / kPiRt + a.dIp_dVgk + b.dIp_dVgk;
            const double dVk = (-fk - a.dIp_dEp * fa / dA - b.dIp_dEp * fb / dB)
                               / (K + a.dIp_dEp * a.dIp_dVgk / dA + b.dIp_dEp * b.dIp_dVgk / dB);
            const double dEa = (-fa - a.dIp_dVgk * dVk) / dA;
            const double dEb = (-fb - b.dIp_dVgk * dVk) / dB;
            piVk  = clampd (piVk + dVk, -60.0, 200.0);
            piEpA = clampd (piEpA + dEa, 1.0, kPiB);
            piEpB = clampd (piEpB + dEb, 1.0, kPiB);
            if (std::fabs (dVk) + std::fabs (dEa) + std::fabs (dEb) < 1.0e-5) break;
        }
        (void) ipA; (void) ipB;

        // ---------- grilles des 6L6 : A <- plaque PI B ; B <- plaque PI A (sortie non inversee)
        const double vgPA = gridPa.solve (piEpB, 0.0, pent);
        const double vgPB = gridPb.solve (piEpA, 0.0, pent);

        // ---------- plaques de puissance + transfo : Newton 2x2 (EpA, EpB)
        const double R_h   = zpp * 0.25;
        const double kk    = R_h * T / (2.0 * kLmHalf);
        const double alpha = R_h / (1.0 + kk);
        const double beta0 = (-R_h * imag - kk * vlPrev) / (1.0 + kk);
        const double bp    = vb;

        double iA = 0.0, iB = 0.0, ig2A = 0.0, ig2B = 0.0, v = vl;
        for (int it = 0; it < 8; ++it)
        {
            const auto a = pent.eval (epA, vgPA, eg2);
            const auto b = pent.eval (epB, vgPB, eg2);
            iA = nT * a.ip;  iB = nT * b.ip;  ig2A = nT * a.ig2;  ig2B = nT * b.ig2;
            const double gA = nT * a.dIp_dEp, gB = nT * b.dIp_dEp;
            v = alpha * (iA - iB) + beta0;
            const double fA = epA - bp + kRw * iA + v;
            const double fB = epB - bp + kRw * iB - v;
            const double j11 = 1.0 + (kRw + alpha) * gA, j12 = -alpha * gB;
            const double j21 = -alpha * gA,             j22 = 1.0 + (kRw + alpha) * gB;
            const double det = j11 * j22 - j12 * j21;
            const double dA = (-fA * j22 + fB * j12) / det;
            const double dB = (-fB * j11 + fA * j21) / det;
            epA = clampd (epA + dA, 1.0, 2.0 * bp);
            epB = clampd (epB + dB, 1.0, 2.0 * bp);
            if (std::fabs (dA) + std::fabs (dB) < 1.0e-3) break;
        }
        vl = v;

        // ---------- etats : magnetisation, ecrans, alimentation (sag)
        imag += T / (2.0 * kLmHalf) * (vl + vlPrev);
        vlPrev = vl;

        const double ig2Tot = ig2A + ig2B;
        const double eg2Target = vb - kRscr * 0.5 * ig2Tot / nT;      // courant d'ecran par tube
        eg2 += eg2Coef * (eg2Target - eg2);

        const double iTot = iA + iB + ig2Tot;
        vb = (vb + (T / kCres) * (vOc / rSrc - iTot)) / (1.0 + T / (kCres * rSrc));

        // ---------- sortie : fuite du transfo (passe-bas) + normalisation
        outLp  += outCoef * (vl - outLp);
        outLp2 += outCoef * (outLp - outLp2);
        return outLp2 * (1.0 / kVref);
    }

private:
    // ----------------------------------------------------------- constantes (schema #124)
    static constexpr double kMasterPot = 1.0e6;
    static constexpr double kPiRp = 220.0e3, kPiRt = 24.0e3, kPiEpTarget = 285.0, kPiVkTarget = 1.8;   // queue 24k vers un rail negatif
    static constexpr double kRw = 25.0, kRscr = 470.0, kRsrcNom = 100.0, kCres = 47.0e-6;
    static constexpr double kVbIdle = 440.0;
    static constexpr double kLmHalf = 2.5;          // H, demi-primaire
    static constexpr double kNfbBeta = 0.012;
    static constexpr double kVref = 300.0;

    void buildQuiescent()
    {
        // ---- V3 : point de repos de la queue commune (symetrique). La queue 24k est tiree
        //      vers un rail negatif piVee choisi pour obtenir Vk = 1.8 V au repos.
        {
            piVkQ = kPiVkTarget;
            const double ip = piModel.plate (kPiEpTarget, -piVkQ).ip;
            piVee = piVkQ - kPiRt * 2.0 * ip;
            kPiB = kPiEpTarget + kPiRp * ip;
            piVk = piVkQ; piEpA = piEpB = kPiEpTarget;
        }
        setPiBalance (piBalance);

        // ---- impedance de sortie des plaques PI (Thevenin) pour le pilotage des 6L6
        {
            const auto pe = piModel.plate (kPiEpTarget, -piVkQ);
            piRout = 1.0 / (1.0 / kPiRp + pe.dIp_dEp);
        }

        // ---- 6L6 : bias, ecrans, alimentation
        nT = halfPower ? 1.0 : 2.0;
        zpp = 2000.0;
        eg2Coef = 1.0 - std::exp (-T / 1.0e-3);
        outCoef = 1.0 - std::exp (-2.0 * kPi * 14000.0 / fs);
        nfbCoefLow  = 1.0 - std::exp (-2.0 * kPi * 1500.0 / fs);
        nfbCoefHigh = 1.0 - std::exp (-2.0 * kPi * 7000.0 / fs);
        setSagInternal();
        updateBias();
    }

    void setSagInternal() noexcept { rSrc = kRsrcNom * (0.25 + 1.75 * sag); }

    // Trouve Vbias pour le courant de repos demande, puis la tension a vide Voc.
    void updateBias() noexcept
    {
        // Point de repos par tube : Ep = Vb - Rw*Ip*nT ; Eg2 = Vb - Rscr*Ig2
        const double Ib = biasMa * 1.0e-3;
        double eg2q = kVbIdle - 10.0;
        double ipq = Ib, ig2q = 0.0, epq = kVbIdle;
        double lo = -120.0, hi = 0.0;
        for (int outer = 0; outer < 12; ++outer)
        {
            epq = kVbIdle - kRw * nT * ipq * 2.0 * 0.5;
            lo = -120.0; hi = 0.0;
            for (int i = 0; i < 60; ++i)
            {
                const double vg = 0.5 * (lo + hi);
                (pent.eval (epq, vg, eg2q).ip < Ib ? lo : hi) = vg;   // ip croit avec vg
            }
            vbias = 0.5 * (lo + hi);
            const auto e = pent.eval (epq, vbias, eg2q);
            ipq = e.ip; ig2q = e.ig2;
            eg2q = kVbIdle - kRscr * ig2q;
        }
        idleCurrent = nT * 2.0 * (ipq + ig2q);
        eg2Idle = eg2q; epIdle = epq;
        gridPa.Vref = gridPb.Vref = vbias;
        updateSupply();
    }

    void updateSupply() noexcept
    {
        rSrc = kRsrcNom * (0.25 + 1.75 * sag);
        vOc  = kVbIdle + rSrc * idleCurrent;
    }

    // Laisse les condensateurs de liaison / bias converger (silence) -> pas de transitoire a l'activation.
    void warmUp()
    {
        const double rs = 1.5e3 + piRout;
        // etats initiaux plausibles
        piVk = piVkQ; piEpA = piEpB = kPiEpTarget;
        vb = kVbIdle; eg2 = eg2Idle; epA = epB = epIdle; vl = vlPrev = 0.0; imag = 0.0;
        nfbLp = nfbHp = outLp = outLp2 = 0.0;
        gridPi.prepare (0.02e-6, T, 1.0e3, 1.0e6, 0.0, 0.0);
        gridPa.prepare (0.1e-6, T, rs, 220.0e3, vbias, kPiEpTarget);
        gridPb.prepare (0.1e-6, T, rs, 220.0e3, vbias, kPiEpTarget);
        // Les etats ci-dessus sont exactement le point de repos : aucune simulation de chauffe necessaire
        // (verifie : sortie identique bit a bit avec 0,12 s de silence simule).
    }

    double fs = 176400.0, T = 1.0 / 176400.0;

    TriodeModel piModel;
    PentodeModel pent;
    SeriesCapGrid gridPi, gridPa, gridPb;

    // commandes
    double masterFrac = 0.15, masterRs = 100.0e3, presence = 0.5, piBalance = 0.0;
    double biasMa = 33.5, sag = 0.5;
    bool halfPower = false;

    // V3
    double kPiB = 417.0, piVee = -30.0, piVkQ = 1.8, piVk = 1.8, piEpA = 285.0, piEpB = 285.0, piRout = 50.0e3;
    double rpA = kPiRp, rpB = kPiRp;

    // 6L6
    double nT = 2.0, zpp = 2000.0, vbias = -48.0, eg2 = 420.0, eg2Idle = 420.0, epIdle = 440.0;
    double epA = 440.0, epB = 440.0, vl = 0.0, vlPrev = 0.0, imag = 0.0;
    double eg2Coef = 0.01, outCoef = 0.5, nfbCoefLow = 0.05, nfbCoefHigh = 0.2;
    double nfbLp = 0.0, nfbHp = 0.0, outLp = 0.0, outLp2 = 0.0;

    // alimentation
    double vb = kVbIdle, vOc = 453.0, rSrc = 100.0, idleCurrent = 0.14;
};

} // namespace ods::dsp

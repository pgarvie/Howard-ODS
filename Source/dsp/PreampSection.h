// =============================================================================
//  PLEXIS ODS - PreampSection.h
//
//  Chaine de preamplification du schema #124 (version 1984), en volts :
//
//   Normal (33k) ---------------------------------+
//   FET (JFET 12 V -> trim 10k -> 33k) -----------+--> V1A (7025, Rk 1.5k, 190 V)
//        --> Tonestack Treble/Middle/Bass (Bright 300 pF, Rock/Jazz, PAB)
//        --> Volume 1MA (+ Bright, Deep)
//        --> V1B (7025, 220k//500p, retour plaque-grille 4x10M) -->  sortie "clean"
//                                       |
//                                       +-- relais OD --> trimmer 100k (+220k, 68k)
//                                           --> V2A (snubber 270p+1k)
//                                           --> Level 100kA (+100k, 180k)
//                                           --> V2B (snubber 270p+1k)
//                                           --> Ratio 100kB (+150k) --> sortie "OD"
//
//  Tous les etages non lineaires tournent a la frequence sur-echantillonnee.
// =============================================================================
#pragma once

#include "DspCommon.h"
#include "JfetStage.h"
#include "Tonestack.h"
#include "TriodeStage.h"

namespace ods::dsp
{
// Positions de potentiometres dans [0,1] et commutateurs.
struct PreampParams
{
    double volume = 0.5, treble = 0.5, middle = 0.5, bass = 0.5;
    double odLevel = 0.5, odRatio = 0.5, odTrimmer = 0.5, fetTrim = 0.5;
    bool bright = false, deep = false, jazz = false, pab = false;
    bool odOn = false, fetInput = false;
};

class PreampSection
{
public:
    static constexpr int kControlInterval = 32;     // echantillons OS entre deux mises a jour des coefficients

    // Charge vue par V1A : entree du tonestack (125 kOhm normal, ~1.08 MOhm en PAB, cf. derive_tonestack.py)
    static constexpr double kStackLoadNormal = 125.0e3;
    static constexpr double kStackLoadPab    = 1.08e6;
    // Charge vue par V1B : OD actif = 220k + trimmer 100k ; OD coupe = vers Master / dephaseur
    static constexpr double kV1bLoadOdOn  = 320.0e3;
    static constexpr double kV1bLoadOdOff = 1.0e6;

    void prepare (double osSampleRate)
    {
        fs = osSampleRate;
        const double ctlRate = fs / double (kControlInterval);

        // ------------------------------------------------------------ V1A
        TriodeStageConfig a;
        a.Rp = 100.0e3; a.Rk = 1.5e3; a.Ck = 10.0e-6; a.epTarget = 190.0;
        a.Cgk = 4.0e-12; a.Cgp = 1.7e-12; a.Cpl = 8.0e-12;
        a.Cc = 22.0e-6; a.Rl = kStackLoadNormal;      // pas de liaison propre : C1/C2/C3 du tonestack bloquent le DC
        v1a.prepare (a, fs, 33.0e3);

        // ------------------------------------------------------------ V1B
        TriodeStageConfig b;
        b.Rp = 100.0e3; b.Rk = 1.5e3; b.Ck = 10.0e-6; b.epTarget = 190.0;
        b.Cgk = 4.0e-12; b.Cgp = 1.7e-12; b.Cpl = 8.0e-12;
        b.Cbp = 500.0e-12;            // 500p en parallele sur la 220k
        b.Rfb = 40.0e6;               // 4 x 10M plaque -> grille
        b.Cc = 0.05e-6; b.Rl = kV1bLoadOdOff;
        v1b.prepare (b, fs, 220.0e3);

        // ------------------------------------------------------------ V2A / V2B (OD)
        TriodeStageConfig o;
        o.Rp = 100.0e3; o.Rk = 1.5e3; o.Ck = 4.7e-6; o.epTarget = 200.0;
        o.Cgk = 4.0e-12; o.Cgp = 1.7e-12; o.Cpl = 8.0e-12;
        o.Csn = 270.0e-12; o.Rsn = 0.0;      // snubber : condensateur pur 270 pF, "1k" = tension nominale 1 kV (X5F)

        TriodeStageConfig oa = o;  oa.Cc = 0.01e-6;  oa.Rl = 200.0e3;   // 100k serie + Level 100kA
        v2a.prepare (oa, fs, 110.0e3);

        TriodeStageConfig ob = o;  ob.Cc = 0.005e-6; ob.Rl = 250.0e3;   // 150k serie + Ratio 100kB
        v2b.prepare (ob, fs, 200.0e3);

        jfet.prepare (JfetConfig {}, fs);

        // Lissages
        const double tcPot = 0.015, tcRelay = 0.006;
        for (auto* s : { &sVol, &sTre, &sMid, &sBas, &sTrim, &sLevel, &sRatio, &sFet })
            s->prepare (ctlRate, tcPot, 0.5);
        for (auto* s : { &sPab, &sJazz, &sOd })
            s->prepare (ctlRate, tcRelay, 0.0);

        applyControl (true);
        ctlCounter = 0;
    }

    void setParams (const PreampParams& p) noexcept
    {
        params = p;
        sVol.setTarget (p.volume);   sTre.setTarget (p.treble); sMid.setTarget (p.middle); sBas.setTarget (p.bass);
        sTrim.setTarget (p.odTrimmer); sLevel.setTarget (p.odLevel); sRatio.setTarget (p.odRatio); sFet.setTarget (p.fetTrim);
        sPab.setTarget (p.pab ? 1.0 : 0.0);
        sJazz.setTarget (p.jazz ? 1.0 : 0.0);
        sOd.setTarget (p.odOn ? 1.0 : 0.0);
    }

    // vin : tension du signal d'entree (V). Retourne la tension en sortie de preampli (V).
    double process (double vin) noexcept
    {
        if (++ctlCounter >= kControlInterval) { ctlCounter = 0; applyControl (false); }

        // ---- entree : Normal ou FET
        double vs, rs;
        if (params.fetInput)
        {
            const double f = jfet.process (vin);
            vs = f * fetFrac;
            rs = 33.0e3 + fetFrac * (1.0 - fetFrac) * 10.0e3;
        }
        else { vs = vin; rs = 33.0e3; }
        v1a.setSourceResistance (rs);

        const double p1 = v1a.process (vs);
        const double t  = stack.process (p1);
        const double w  = volume.process (t);

        const double clean = v1b.process (w);

        // ---- relais OD (fondu 6 ms) : les etages V2 ne tournent que si necessaire
        const double mix = odMix;
        if (mix <= 1.0e-5 && ! params.odOn) return clean;

        const double a  = v2a.process (clean * odDivA);
        const double lv = v2b.process (a * levelFrac * 0.5);
        const double od = lv * ratioFrac * 0.4;

        return clean + mix * (od - clean);
    }

    // Applique immediatement les reglages courants (pas de glissement au chargement).
    void snapControls() noexcept { applyControl (true); }

    void reset() noexcept { prepare (fs); }

    // Remise a zero legere (thread audio) : etats au repos, sans resolution de point de polarisation.
    void softReset() noexcept
    {
        v1a.resetState(); v1b.resetState(); v2a.resetState(); v2b.resetState();
        jfet.resetState();
        stack.reset(); volume.reset();
    }

    // Acces pour les tests / diagnostic
    const TriodeStage& stageV1A() const noexcept { return v1a; }
    const TriodeStage& stageV1B() const noexcept { return v1b; }
    const TriodeStage& stageV2A() const noexcept { return v2a; }
    const TriodeStage& stageV2B() const noexcept { return v2b; }
    const JfetStage&   fet()      const noexcept { return jfet; }
    OdsTonestack&      tonestack() noexcept { return stack; }

private:
    void applyControl (bool snap) noexcept
    {
        auto tick = [snap] (ControlSmoother& s) { if (snap) s.snap(); return s.tick(); };
        const double vol = tick (sVol), tre = tick (sTre), mid = tick (sMid), bas = tick (sBas);
        const double trm = tick (sTrim), lvl = tick (sLevel), rat = tick (sRatio), fet = tick (sFet);
        const double pab = tick (sPab), jaz = tick (sJazz);
        odMix = tick (sOd);

        // Charge de V1A : suit le relais PAB (1.08 MOhm quand la masse du tonestack est levee)
        v1a.setLoadResistance (std::exp (lerp (std::log (kStackLoadNormal), std::log (kStackLoadPab), pab)));

        // Tonestack (Rock/Jazz + PAB)
        stack.update (tre, mid, bas, pab, jaz, fs);
        if (snap) stack.reset();

        // Volume / Bright / Deep
        volume.update (vol, params.bright, params.deep, fs);
        if (snap) volume.reset();
        v1b.setSourceResistance (220.0e3 + volume.theveninResistance());

        // Charge de V1B : bascule avec le relais OD
        const double Gl = odMix / kV1bLoadOdOn + (1.0 - odMix) / kV1bLoadOdOff;
        v1b.setLoadResistance (1.0 / Gl);

        // Trimmer OD 100k : 220k -> pot 100k a la masse, curseur a la fraction w
        const double w = clampd (trm, 0.002, 1.0);
        odDivA = w * 100.0e3 / 320.0e3;
        const double rthA = 1.0 / (1.0 / (w * 100.0e3) + 1.0 / ((1.0 - w) * 100.0e3 + 220.0e3));
        v2a.setSourceResistance (rthA + 68.0e3);

        // Level 100kA : 100k serie -> pot 100k a la masse (A), puis 180k vers la grille de V2B
        levelFrac = std::max (taperA (lvl), 1.0e-4);
        const double rthL = 1.0 / (1.0 / (levelFrac * 100.0e3) + 1.0 / ((1.0 - levelFrac) * 100.0e3 + 100.0e3));
        v2b.setSourceResistance (rthL + 180.0e3);

        // Ratio 100kB : 150k serie -> pot 100k (lineaire)
        ratioFrac = taperB (rat);

        // Trimpot du FET
        fetFrac = clampd (fet, 0.0, 1.0);
    }

    double fs = 176400.0;
    PreampParams params;

    JfetStage jfet;
    TriodeStage v1a, v1b, v2a, v2b;
    OdsTonestack stack;
    VolumeNetwork volume;

    ControlSmoother sVol, sTre, sMid, sBas, sTrim, sLevel, sRatio, sFet, sPab, sJazz, sOd;
    double odMix = 0.0;
    double odDivA = 0.15, levelFrac = 0.15, ratioFrac = 0.5, fetFrac = 0.5;
    int ctlCounter = 0;
};

} // namespace ods::dsp

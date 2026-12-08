// =============================================================================
//  PLEXIS ODS - DspTests.cpp
//  Tests du coeur DSP avec des signaux synthetiques (sans JUCE, sans audio reel).
//  Code retour != 0 si un test echoue (utilise par la CI).
// =============================================================================
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../Source/dsp/AmpEngine.h"

using namespace ods::dsp;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond, ...)                                                          \
    do {                                                                          \
        if (cond) { ++g_pass; }                                                   \
        else { ++g_fail; std::printf ("  [FAIL] %s:%d  %s  -- ", __FILE__, __LINE__, #cond); \
               std::printf (__VA_ARGS__); std::printf ("\n"); }                   \
    } while (0)

static double db (double x) { return 20.0 * std::log10 (std::max (x, 1e-30)); }

// Amplitude et phase d'une composante a la frequence f (Goertzel sur un nombre entier de periodes).
static double toneAmp (const std::vector<double>& x, double f, double fs, size_t start = 0)
{
    const size_t n = x.size() - start;
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double ph = 2.0 * kPi * f * double (i) / fs;
        re += x[start + i] * std::cos (ph);
        im -= x[start + i] * std::sin (ph);
    }
    return 2.0 * std::sqrt (re * re + im * im) / double (n);
}

// Frequence exactement periodique sur nCycles : retourne la frequence ajustee.
static double snapFreq (double f, double fs, int nSamples)
{
    const double cycles = std::round (f * nSamples / fs);
    return cycles * fs / nSamples;
}

// Fait tourner un etage/chaine sur un sinus et retourne la sortie (apres rodage).
template <class F>
static std::vector<double> runSine (F&& fn, double f, double amp, double fs, int settle, int measure)
{
    std::vector<double> out (measure);
    for (int i = 0; i < settle; ++i) fn (amp * std::sin (2.0 * kPi * f * double (i) / fs));
    for (int i = 0; i < measure; ++i)
        out[i] = fn (amp * std::sin (2.0 * kPi * f * double (settle + i) / fs));
    return out;
}

// ----------------------------------------------------------------------------
static void testQuiescent()
{
    std::printf ("[1] Points de repos (tension de plaque mesuree -> B+)\n");
    struct Case { const char* name; double ep, rk; } cases[] = { { "V1A/V1B", 190.0, 1.5e3 }, { "V2A/V2B", 200.0, 1.5e3 } };
    for (auto& c : cases)
    {
        TriodeStageConfig cfg; cfg.epTarget = c.ep; cfg.Rk = c.rk;
        const auto q = TriodeStage::solveQuiescent (cfg);
        std::printf ("    %s : Ep=%.0f V  Vk=%.2f V  Ip=%.3f mA  => B+ = %.1f V\n", c.name, c.ep, q.vk, q.ip * 1e3, q.bplus);
        CHECK (q.vk > 0.8 && q.vk < 2.5, "Vk hors plage plausible (%g)", q.vk);
        CHECK (q.ip > 0.4e-3 && q.ip < 2.0e-3, "Ip hors plage (%g)", q.ip);
        CHECK (q.bplus > 250.0 && q.bplus < 320.0, "B+ = %g", q.bplus);
    }
}

static void testTriodeGainAndDistortion()
{
    std::printf ("[2] Triode V1A : gain petit signal, harmoniques, courant de grille\n");
    const double fs = 176400.0;
    TriodeStage st;
    TriodeStageConfig cfg; cfg.epTarget = 190.0; cfg.Cc = 22e-6; cfg.Rl = 125e3;
    st.prepare (cfg, fs, 33e3);
    std::printf ("    gain petit signal predit : %.1f (%.1f dB)\n", st.smallSignalVoltageGain(), db (std::fabs (st.smallSignalVoltageGain())));

    const int N = 1 << 16;
    const double f = snapFreq (1000.0, fs, N);
    double g[3]; double h2[3]; double dcshift[3]; double ampList[3] = { 0.02, 0.5, 2.0 };
    for (int k = 0; k < 3; ++k)
    {
        st.prepare (cfg, fs, 33e3);
        auto y = runSine ([&] (double x) { return st.process (x); }, f, ampList[k], fs, N, N);
        double mean = 0; for (double v : y) mean += v; mean /= y.size();
        g[k] = toneAmp (y, f, fs) / ampList[k];
        h2[k] = toneAmp (y, 2 * f, fs) / std::max (toneAmp (y, f, fs), 1e-12);
        dcshift[k] = mean;
        std::printf ("    in %.2f V : gain %.1f  H2/H1 = %.2f %%  decalage DC %.3f V\n", ampList[k], g[k], 100 * h2[k], mean);
    }
    CHECK (g[0] > 35.0 && g[0] < 70.0, "gain V1A petit signal %g", g[0]);
    CHECK (std::fabs (g[0] - std::fabs (st.smallSignalVoltageGain())) / g[0] < 0.1, "gain mesure vs predit");
    CHECK (g[1] < g[0], "compression attendue a 0.5 V");
    CHECK (h2[0] < 0.01, "THD petit signal trop haute");
    CHECK (h2[2] > 0.02, "H2 attendue (saturation asymetrique) a 2 V : %g", h2[2]);
    CHECK (std::fabs (dcshift[2]) > std::fabs (dcshift[0]), "polarisation dynamique (grille) attendue");
}

static void testTonestack()
{
    std::printf ("[3] Tonestack ODS : reponses (|H| en dB, charge 1M incluse)\n");
    const double fs = 176400.0;
    const double freqs[] = { 50, 100, 200, 400, 800, 1600, 3200, 6400 };
    auto row = [&] (const char* label, OdsTonestack& ts)
    {
        std::printf ("    %-22s", label);
        for (double f : freqs) std::printf ("%7.1f", db (ts.analogMagnitude (f)));
        std::printf ("\n");
    };
    std::printf ("    %-22s", "Hz");
    for (double f : freqs) std::printf ("%7.0f", f);
    std::printf ("\n");

    OdsTonestack ts;
    ts.update (0.5, 0.5, 0.5, 0, 0, fs);      row ("Rock  T5 M5 B5", ts);
    const double rockMid = db (ts.analogMagnitude (800));
    ts.update (0.5, 0.5, 0.5, 0, 1, fs);      row ("Jazz  T5 M5 B5", ts);
    const double jazzHi = db (ts.analogMagnitude (3200)) - db (ts.analogMagnitude (400));
    ts.update (0.5, 0.5, 0.5, 0, 0, fs);
    const double rockHi = db (ts.analogMagnitude (3200)) - db (ts.analogMagnitude (400));
    ts.update (1.0, 0.5, 0.5, 0, 0, fs);      row ("Rock  T10", ts);
    ts.update (0.0, 0.5, 0.5, 0, 0, fs);      row ("Rock  T0", ts);
    ts.update (0.5, 0.5, 1.0, 0, 0, fs);      row ("Rock  B10", ts);
    ts.update (0.5, 0.5, 0.0, 0, 0, fs);      row ("Rock  B0", ts);
    ts.update (0.5, 1.0, 0.5, 0, 0, fs);      row ("Rock  M10", ts);
    ts.update (0.5, 0.0, 0.5, 0, 0, fs);      row ("Rock  M0", ts);
    ts.update (0.5, 0.5, 0.5, 1, 0, fs);      row ("PAB   T5 M5 B5", ts);
    const double pabMid = db (ts.analogMagnitude (800));
    std::printf ("    perte d'insertion mediums normal : %.1f dB ; PAB : %.1f dB  (gain PAB : +%.1f dB)\n", rockMid, pabMid, pabMid - rockMid);

    CHECK (rockMid < -6.0 && rockMid > -35.0, "perte d'insertion Rock plausible (%g)", rockMid);
    CHECK (pabMid - rockMid > 6.0, "le PAB doit lever la perte d'insertion de >6 dB (%g)", pabMid - rockMid);
    CHECK (jazzHi < rockHi - 1.0, "Jazz doit etre plus sombre : %.1f vs %.1f dB", jazzHi, rockHi);

    // Controle de la discretisation : reponse numerique (impulsion) vs analogique, sur 3 reglages.
    struct S { double t, m, b, pab, jazz; } sets[] = { { 0.5, 0.5, 0.5, 0, 0 }, { 0.8, 0.2, 0.9, 0, 1 }, { 0.3, 0.7, 0.1, 1, 0 } };
    double worst = 0;
    for (auto& s : sets)
    {
        OdsTonestack t; t.update (s.t, s.m, s.b, s.pab, s.jazz, fs);
        for (double f : { 100.0, 400.0, 1500.0, 5000.0 })
        {
            const int N = 1 << 17; const double fr = snapFreq (f, fs, N);
            auto y = runSine ([&] (double x) { return t.process (x); }, fr, 1.0, fs, N, N);
            worst = std::max (worst, std::fabs (db (toneAmp (y, fr, fs)) - db (t.analogMagnitude (fr))));
        }
    }
    std::printf ("    ecart max numerique / analogique : %.3f dB\n", worst);
    CHECK (worst < 0.5, "ecart discretisation %g dB", worst);
}

static void testVolume()
{
    std::printf ("[4] Volume 1MA + Bright (300 pF) + Deep\n");
    const double fs = 176400.0;
    auto resp = [&] (double pos, bool br, bool dp, double f)
    {
        VolumeNetwork v; v.update (pos, br, dp, fs);
        const int N = 1 << 17; const double fr = snapFreq (f, fs, N);
        auto y = runSine ([&] (double x) { return v.process (x); }, fr, 1.0, fs, N, N);
        return db (toneAmp (y, fr, fs));
    };
    const double hiNo = resp (0.3, false, false, 4000) - resp (0.3, false, false, 200);
    const double hiBr = resp (0.3, true,  false, 4000) - resp (0.3, true,  false, 200);
    const double loNo = resp (0.5, false, false, 40) - resp (0.5, false, false, 2000);
    const double loDp = resp (0.5, false, true,  40) - resp (0.5, false, true,  2000);
    std::printf ("    Bright (vol 3) : tilt aigu 4k/200 : %.1f dB -> %.1f dB\n", hiNo, hiBr);
    std::printf ("    Deep   (vol 5) : tilt grave 40/2k : %.1f dB -> %.1f dB\n", loNo, loDp);
    CHECK (hiBr > hiNo + 3.0, "Bright doit relever les aigus a bas volume");
    CHECK (loDp > loNo + 1.0, "Deep doit etendre/relever les graves");
    CHECK (resp (1.0, true, false, 4000) - resp (1.0, false, false, 4000) < 0.5, "Bright sans effet a plein volume");
}

static void testOversampler()
{
    std::printf ("[5] Oversampler demi-bande (80 dB)\n");
    for (int lg = 1; lg <= 3; ++lg)
    {
        for (double base : { 44100.0, 48000.0, 96000.0 })
        {
            Oversampler os; os.prepare (base, lg);
            auto passthrough = [] (double x) { return x; };

            // Latence mesuree (impulsion)
            std::vector<double> imp (4096, 0.0);
            for (size_t i = 0; i < imp.size(); ++i) imp[i] = os.process (i == 100 ? 1.0 : 0.0, passthrough);
            size_t pk = 0; for (size_t i = 0; i < imp.size(); ++i) if (std::fabs (imp[i]) > std::fabs (imp[pk])) pk = i;
            const int measured = int (pk) - 100;

            // Gain en bande passante
            double worstPass = 0;
            for (double f : { 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 18000.0 })
            {
                if (f > 0.42 * base) continue;
                os.reset();
                const int N = 1 << 14; const double fr = snapFreq (f, base, N);
                auto y = runSine ([&] (double x) { return os.process (x, passthrough); }, fr, 1.0, base, 2048, N);
                worstPass = std::max (worstPass, std::fabs (db (toneAmp (y, fr, base))));
            }
            std::printf ("    %dx @ %6.0f Hz : latence mesuree %d (annoncee %d), ondulation max %.4f dB\n",
                         1 << lg, base, measured, os.latencySamples(), worstPass);
            CHECK (worstPass < 0.05, "ondulation bande passante %g dB", worstPass);
            CHECK (std::abs (measured - os.latencySamples()) <= 1, "latence annoncee %d vs mesuree %d", os.latencySamples(), measured);
        }
    }

    // Test d'aliasing : ecreteur dur sur un sinus de 9.7 kHz, 44.1 kHz.
    const double base = 44100.0;
    const int N = 1 << 15;
    auto aliasLevel = [&] (int lg)
    {
        Oversampler os; os.prepare (base, lg);
        auto clip = [] (double x) { return std::tanh (6.0 * x); };
        const double f = snapFreq (9700.0, base, N);
        auto y = runSine ([&] (double x) { return os.process (x, clip); }, f, 0.8, base, 4096, N);
        // composantes inharmoniques : 3f = 29.1k -> replie a 15.0k ; 5f = 48.5k -> 4.4k ; 7f = 67.9 -> 23.8
        double worstAlias = 0; double fund = toneAmp (y, f, base);
        for (double fa : { base - 3 * f, 5 * f - base, base * 2 - 7 * f })
            worstAlias = std::max (worstAlias, toneAmp (y, fa, base));
        return db (worstAlias / fund);
    };
    const double a1 = aliasLevel (0), a4 = aliasLevel (2), a8 = aliasLevel (3);
    std::printf ("    repliement (tanh x6, 9.7 kHz) : 1x %.1f dB | 4x %.1f dB | 8x %.1f dB\n", a1, a4, a8);
    CHECK (a4 < a1 - 25.0, "4x doit reduire fortement le repliement");
    CHECK (a8 <= a4 + 3.0, "8x au moins aussi bon que 4x");
}

static void configure (PreampSection& p, PreampParams pr, double fs)
{
    p.prepare (fs);
    p.setParams (pr);
    p.prepare (fs);               // re-snap
    p.setParams (pr);
    for (int i = 0; i < int (fs * 0.2); ++i) p.process (0.0);   // laisse les lissages converger
}

static double gainDb (PreampSection& p, double vin, double f, double fs)
{
    const int N = 1 << 16; const double fr = snapFreq (f, fs, N);
    auto y = runSine ([&] (double x) { return p.process (x); }, fr, vin, fs, N, N);
    return db (toneAmp (y, fr, fs) / vin);
}

static void testPreamp()
{
    std::printf ("[6] Preampli complet (176.4 kHz)\n");
    const double fs = 176400.0;
    PreampParams base;  base.volume = 0.5; base.treble = base.middle = base.bass = 0.5;

    PreampSection p;
    configure (p, base, fs);
    std::printf ("    V1A gain predit %.1f | V1B gain predit %.1f | V2A %.1f | V2B %.1f  (B+ V1 %.0f V, V2 %.0f V)\n",
                p.stageV1A().smallSignalVoltageGain(), p.stageV1B().smallSignalVoltageGain(),
                p.stageV2A().smallSignalVoltageGain(), p.stageV2B().smallSignalVoltageGain(),
                p.stageV1A().supplyVoltage(), p.stageV2A().supplyVoltage());

    // --- gain en fonction du volume, clean, 1 kHz, entree 20 mV crete (jeu doux)
    std::printf ("    gain clean 1 kHz (20 mVc) vs Volume : ");
    double gPrev = -1e9; bool mono = true;
    for (double v : { 0.1, 0.3, 0.5, 0.7, 0.9 })
    {
        PreampParams q = base; q.volume = v; configure (p, q, fs);
        const double g = gainDb (p, 0.02, 1000, fs);
        std::printf ("V%.0f:%.1f dB  ", v * 10, g);
        if (g < gPrev) { mono = false; }
        gPrev = g;
    }
    std::printf ("\n");
    CHECK (mono, "le gain doit croitre avec Volume");

    // --- harmoniques clean vs entree (V=5)
    for (double vin : { 0.05, 0.3, 1.0 })
    {
        configure (p, base, fs);
        const int N = 1 << 16; const double f = snapFreq (1000.0, fs, N);
        auto y = runSine ([&] (double x) { return p.process (x); }, f, vin, fs, N, N);
        const double h1 = toneAmp (y, f, fs);
        std::printf ("    clean V5, in %.2f V : out %.1f V crete, H2 %.1f dB, H3 %.1f dB\n", vin, h1,
                     db (toneAmp (y, 2 * f, fs) / h1), db (toneAmp (y, 3 * f, fs) / h1));
    }

    // --- Bright / Jazz / PAB / OD / FET : effets sur le niveau
    PreampParams q = base; q.volume = 0.4;
    configure (p, q, fs); const double gRef = gainDb (p, 0.02, 1000, fs);
    q.pab = true;  configure (p, q, fs); const double gPab = gainDb (p, 0.02, 1000, fs);
    q = base; q.volume = 0.4; q.jazz = true; configure (p, q, fs); const double gJazz = gainDb (p, 0.02, 1000, fs);
    q = base; q.volume = 0.4; q.fetInput = true; configure (p, q, fs); const double gFet = gainDb (p, 0.02, 1000, fs);
    q = base; q.volume = 0.4; q.odOn = true; q.odLevel = 0.5; q.odRatio = 0.5; q.odTrimmer = 0.5; configure (p, q, fs);
    const double gOd = gainDb (p, 0.02, 1000, fs);
    std::printf ("    gain @1k (V4, 20 mV) : normal %.1f | PAB %.1f (%+.1f) | Jazz %.1f (%+.1f) | FET %.1f (%+.1f) | OD %.1f (%+.1f) dB\n",
                gRef, gPab, gPab - gRef, gJazz, gJazz - gRef, gFet, gFet - gRef, gOd, gOd - gRef);
    CHECK (gPab > gRef + 8.0, "PAB : boost massif attendu (%g dB)", gPab - gRef);
    CHECK (gFet > gRef + 3.0, "FET : boost attendu (%g dB)", gFet - gRef);
    CHECK (gOd > gRef + 3.0, "OD : gain supplementaire attendu (%g dB)", gOd - gRef);

    // --- OD : saturation et harmoniques, avec/sans snubber (270 pF) -> adoucit les aigus
    {
        q = base; q.volume = 0.5; q.odOn = true; q.odLevel = 0.8; q.odRatio = 0.5; q.odTrimmer = 0.7;
        configure (p, q, fs);
        const int N = 1 << 16; const double f = snapFreq (1000.0, fs, N);
        auto y = runSine ([&] (double x) { return p.process (x); }, f, 0.25, fs, N, N);
        const double h1 = toneAmp (y, f, fs);
        double thd = 0; for (int k = 2; k <= 9; ++k) { const double a = toneAmp (y, k * f, fs); thd += a * a; }
        std::printf ("    OD fort (250 mVc, 1 kHz) : sortie %.1f Vc, H2 %.1f dB, H3 %.1f dB, THD %.1f %%\n",
                     h1, db (toneAmp (y, 2 * f, fs) / h1), db (toneAmp (y, 3 * f, fs) / h1), 100 * std::sqrt (thd) / h1);
        CHECK (std::sqrt (thd) / h1 > 0.1, "OD fort : THD > 10 %% attendue");
        // lissage des aigus : H9 doit etre bien plus faible que H3 (snubber + Miller)
        const double h3 = toneAmp (y, 3 * f, fs), h9 = toneAmp (y, 9 * f, fs);
        std::printf ("    lissage des aigus : H9 - H3 = %.1f dB\n", db (h9 / h3));
        CHECK (db (h9 / h3) < -10.0, "H9 insuffisamment attenuee");
    }

    // --- Bascule des relais : pas de discontinuite enorme
    {
        q = base; configure (p, q, fs);
        double maxStep = 0, last = 0; const double f = 1000.0;
        for (int i = 0; i < int (fs * 0.4); ++i)
        {
            if (i == int (fs * 0.1)) { q.odOn = true; p.setParams (q); }
            if (i == int (fs * 0.2)) { q.pab = true; p.setParams (q); }
            if (i == int (fs * 0.3)) { q.pab = false; q.odOn = false; p.setParams (q); }
            const double y = p.process (0.05 * std::sin (2 * kPi * f * double (i) / fs));
            maxStep = std::max (maxStep, std::fabs (y - last)); last = y;
            CHECK (isFiniteValue (y), "NaN pendant la bascule des relais");
        }
        std::printf ("    bascule OD/PAB : saut max echantillon a echantillon %.2f V\n", maxStep);
    }
}

static void testStability()
{
    std::printf ("[7] Stabilite : bruit, impulsions, reglages extremes, balayage aleatoire\n");
    const double fs = 176400.0;
    std::mt19937 rng (1234);
    std::uniform_real_distribution<double> u (0.0, 1.0), n11 (-1.0, 1.0);
    PreampSection p; p.prepare (fs);
    int bad = 0; double worst = 0;
    for (int trial = 0; trial < 40; ++trial)
    {
        PreampParams q;
        q.volume = u (rng); q.treble = u (rng); q.middle = u (rng); q.bass = u (rng);
        q.odLevel = u (rng); q.odRatio = u (rng); q.odTrimmer = u (rng); q.fetTrim = u (rng);
        q.bright = u (rng) > .5; q.deep = u (rng) > .5; q.jazz = u (rng) > .5; q.pab = u (rng) > .5;
        q.odOn = u (rng) > .5; q.fetInput = u (rng) > .5;
        const double level = std::pow (10.0, -3.0 + 3.7 * u (rng));        // 1 mV .. 5 V
        p.prepare (fs); p.setParams (q);
        for (int i = 0; i < 20000; ++i)
        {
            if (i % 5000 == 0 && i) { q.pab = ! q.pab; q.odOn = ! q.odOn; q.volume = u (rng); p.setParams (q); }
            double x = (trial % 3 == 0) ? level * n11 (rng)
                     : (trial % 3 == 1) ? level * std::sin (2 * kPi * 440.0 * i / fs) * ((i / 3000) % 2 ? 1.0 : 0.1)
                                        : ((i % 4000 == 0) ? level * 20 : 0.0);
            const double y = p.process (x);
            if (! isFiniteValue (y) || std::fabs (y) > 2000.0) { ++bad; break; }
            worst = std::max (worst, std::fabs (y));
        }
    }
    std::printf ("    40 essais aleatoires : %d divergences, sortie max %.0f V\n", bad, worst);
    CHECK (bad == 0, "%d essais ont diverge", bad);
}


static void testPowerAmp()
{
    std::printf ("[9] Etage de puissance : V3 LTP, 6L6GC push-pull, transfo, NFB, sag\n");
    const double fs = 176400.0;
    auto make = [&] (double master, double pres, bool half, double bal, double sag, double bias = 33.5)
    {
        auto p = std::make_unique<PowerAmp>();
        p->prepare (fs); p->setMaster (master); p->setPresence (pres); p->setHalfPower (half);
        p->setPiBalance (bal); p->setBiasMa (bias); p->setSag (sag);
        for (int i = 0; i < int (0.1 * fs); ++i) p->process (0.0);
        return p;
    };
    auto sweep = [&] (PowerAmp& p, double f, double amp, int cycles = 60)
    {
        const int N = 1 << 16; const double fr = snapFreq (f, fs, N);
        return runSine ([&] (double x) { return p.process (x); }, fr, amp, fs, N, N);
    };

    {   // repos
        auto p = make (0.5, 0.5, false, 0.0, 0.5);
        std::printf ("    repos 100 W : B+ = %.1f V, Vbias = %.1f V, bias = %.1f mA/tube\n", p->supplyVoltage(), p->biasVoltage(), p->idleBiasMa());
        CHECK (std::fabs (p->supplyVoltage() - 440.0) < 3.0, "B+ au repos %g", p->supplyVoltage());
        CHECK (p->biasVoltage() < -35.0 && p->biasVoltage() > -65.0, "Vbias %g", p->biasVoltage());
    }

    // --- courbe d'entree/sortie a 1 kHz (Master fixe), puissance, THD
    std::printf ("    entree (V crete) ->  sortie (V crete primaire), H2, H3, THD, chute de B+\n");
    double outHi = 0, thdHi = 0, sagDrop = 0;
    for (double vin : { 0.5, 2.0, 8.0, 30.0, 120.0 })
    {
        auto p = make (1.0, 0.5, false, 0.0, 0.5);
        double vbMin = 1e9;
        const int N = 1 << 16; const double f = snapFreq (1000.0, fs, N);
        auto y = runSine ([&] (double x) { const double r = p->process (x); vbMin = std::min (vbMin, p->supplyVoltage()); return r; }, f, vin, fs, N, N);
        const double h1 = toneAmp (y, f, fs);
        double thd = 0; for (int k = 2; k <= 9; ++k) { const double a = toneAmp (y, k * f, fs); thd += a * a; }
        thd = std::sqrt (thd) / h1;
        std::printf ("      %7.1f V -> %7.1f V   H2 %6.1f dB  H3 %6.1f dB  THD %5.1f %%  B+ min %.0f V\n", vin, h1 * 300.0,
                     db (toneAmp (y, 2 * f, fs) / h1), db (toneAmp (y, 3 * f, fs) / h1), 100 * thd, vbMin);
        if (vin == 120.0) { outHi = h1; thdHi = thd; sagDrop = 440.0 - vbMin; }
    }
    CHECK (outHi > 0.5, "pleine puissance atteignable (sortie norm. %g)", outHi);
    CHECK (thdHi > 0.1, "saturation attendue a fort niveau (THD %g)", thdHi);
    CHECK (sagDrop > 15.0, "sag mesurable en pleine puissance (%g V)", sagDrop);

    {   // 100 W vs 50 W (niveau maximal)
        auto p100 = make (1.0, 0.5, false, 0.0, 0.5);
        auto p50  = make (1.0, 0.5, true,  0.0, 0.5);
        auto y100 = sweep (*p100, 1000.0, 8.0), y50 = sweep (*p50, 1000.0, 8.0);
        const double a100 = toneAmp (y100, snapFreq (1000.0, fs, 1 << 16), fs) * 300.0, a50 = toneAmp (y50, snapFreq (1000.0, fs, 1 << 16), fs) * 300.0;
        const double pwr = 20.0 * std::log10 (a50 / a100) ;
        std::printf ("    ecretage : 100 W -> %.0f V, 50 W -> %.0f V (%.1f dB en tension)\n", a100, a50, pwr);
        CHECK (a50 < a100 * 0.95, "le mode 50 W doit ecreter plus tot");
    }

    {   // reponse en frequence (petit signal) : coupure basse du transfo, haute du transfo + NFB
        auto p = make (1.0, 0.5, false, 0.0, 0.5);
        std::printf ("    reponse (entree 1 V, gain relatif a 1 kHz) :");
        double ref = 0, g40 = 0, g12k = 0;
        for (double f : { 30.0, 40.0, 60.0, 100.0, 1000.0, 5000.0, 10000.0, 14000.0 })
        {
            auto y = sweep (*p, f, 1.0);
            const double a = toneAmp (y, snapFreq (f, fs, 1 << 16), fs);
            if (f == 1000.0) ref = a;
            std::printf (" %g Hz:%.2f", f, a);
            if (f == 40.0) { g40 = a; }
            if (f == 14000.0) { g12k = a; }
        }
        std::printf ("  (ref %.3f)\n", ref);
        CHECK (g40 < ref * 0.95, "le transfo doit couper les tres graves");
        CHECK (g12k < ref * 1.35, "pas de pic HF excessif (%g)", g12k / ref);
    }

    {   // Presence : plus d'aigus quand le bouton monte (NFB HF reduit)
        auto lo = make (1.0, 0.0, false, 0.0, 0.5), hi = make (1.0, 1.0, false, 0.0, 0.5);
        auto tilt = [&] (PowerAmp& p) { const double a = toneAmp (sweep (p, 4000.0, 1.0), snapFreq (4000.0, fs, 1 << 16), fs);
                                        const double b = toneAmp (sweep (p, 250.0, 1.0), snapFreq (250.0, fs, 1 << 16), fs); return db (a / b); };
        const double tl = tilt (*lo), th = tilt (*hi);
        std::printf ("    Presence : tilt 4 kHz / 250 Hz : %.1f dB (0) -> %.1f dB (10)\n", tl, th);
        CHECK (th > tl + 1.5, "Presence doit relever les aigus");
    }

    {   // PI Balance : asymetrie -> harmoniques paires
        auto sym = make (1.0, 0.5, false, 0.0, 0.5), asy = make (1.0, 0.5, false, 1.0, 0.5);
        auto h2 = [&] (PowerAmp& p) { auto y = sweep (p, 1000.0, 4.0); const double f = snapFreq (1000.0, fs, 1 << 16);
                                       return db (toneAmp (y, 2 * f, fs) / toneAmp (y, f, fs)); };
        const double a = h2 (*sym), b = h2 (*asy);
        std::printf ("    PI Balance : H2 symetrique %.1f dB -> desequilibre %.1f dB\n", a, b);
        CHECK (b > a + 2.5, "le desequilibre du PI doit generer des harmoniques paires");
    }

    {   // Sag : l'ampli s'affaisse puis recupere
        auto p = make (1.0, 0.5, false, 0.0, 1.0);
        double vbMin = 1e9, vbEnd = 0; const double f = 110.0;
        for (int i = 0; i < int (0.5 * fs); ++i)
        {
            const double x = (i < int (0.25 * fs)) ? 120.0 * std::sin (2 * kPi * f * i / fs) : 0.0;
            p->process (x); if (i < int (0.25 * fs)) vbMin = std::min (vbMin, p->supplyVoltage());
            vbEnd = p->supplyVoltage();
        }
        std::printf ("    sag (100%%) : B+ 440 V -> min %.0f V sous attaque, retour a %.0f V apres 250 ms\n", vbMin, vbEnd);
        CHECK (vbMin < 410.0, "affaissement attendu");
        CHECK (vbEnd > 432.0, "recuperation du B+ attendue");
    }

    {   // stabilite : bruit fort et impulsions, toutes configurations
        std::mt19937 rng (99); std::uniform_real_distribution<double> u (0, 1), n11 (-1, 1);
        int bad = 0;
        for (int trial = 0; trial < 12; ++trial)
        {
            auto p = make (u (rng), u (rng), u (rng) > 0.5, 2 * u (rng) - 1, u (rng), 25 + 20 * u (rng));
            const double lvl = std::pow (10.0, -2.0 + 4.5 * u (rng));
            for (int i = 0; i < 30000; ++i)
            {
                const double x = (trial % 2) ? lvl * n11 (rng) : ((i % 5000 == 0) ? lvl * 10 : lvl * std::sin (i * 0.05));
                const double y = p->process (x);
                if (! isFiniteValue (y) || std::fabs (y) > 20.0) { ++bad; break; }
            }
        }
        std::printf ("    stabilite : 12 essais aleatoires, %d divergences\n", bad);
        CHECK (bad == 0, "%d divergences de l'etage de puissance", bad);
    }
}

static void testEngineAndCpu()
{
    std::printf ("[8] Moteur complet (AmpEngine) + cout CPU\n");
    for (int lg : { 1, 2, 3 })
    {
        const double fs = 48000.0;
        AmpEngine e; e.prepare (fs, lg);
        AmpParams ap; ap.master = 0.5; ap.preamp.volume = 0.6; ap.preamp.odOn = true; ap.preamp.odLevel = 0.6;
        e.setParams (ap);

        const int N = 48000 * 4;
        std::vector<float> in (N), out (N);
        for (int i = 0; i < N; ++i)
            in[i] = float (0.15 * std::sin (2 * kPi * 196.0 * i / fs) * (0.5 + 0.5 * std::sin (2 * kPi * 0.7 * i / fs)));

        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < N; i += 256) e.processBlock (in.data() + i, out.data() + i, std::min (256, N - i));
        const auto t1 = std::chrono::steady_clock::now();
        const double sec = std::chrono::duration<double> (t1 - t0).count();
        double pk = 0; bool ok = true;
        for (float v : out) { pk = std::max (pk, double (std::fabs (v))); ok = ok && isFiniteValue (v); }
        std::printf ("    %dx : %.1f %% d'un coeur (%.2f s pour 4 s d'audio, OD actif) ; crete sortie %.2f ; latence %d\n",
                     1 << lg, 100.0 * sec / 4.0, sec, pk, e.latencySamples());
        CHECK (ok, "valeurs non finies en sortie");
        CHECK (pk > 0.01 && pk < 4.0, "niveau de sortie hors plage (%g)", pk);
    }
}

// ---------------------------------------------------------------------------
//  [10] Chauffe supprimee, Cleaner et Noise Gate
// ---------------------------------------------------------------------------
static double rmsOf (const std::vector<double>& v, size_t a, size_t b)
{
    double s = 0; for (size_t i = a; i < b; ++i) s += v[i] * v[i];
    return std::sqrt (s / double (b - a));
}

static void testTools()
{
    std::printf ("[10] Chauffe supprimee, Cleaner (Rumbling / Harsh) et Noise Gate\n");
    const double fs = 48000.0;

    {   // bascule 50 W / reset : repos stable, sans chauffe simulee
        const double fsOs = 192000.0;
        PowerAmp p; p.prepare (fsOs); p.setMaster (0.5); p.setHalfPower (true);
        double pk = 0, dv = 0; const double vb0 = p.supplyVoltage();
        for (int i = 0; i < int (0.3 * fsOs); ++i) { pk = std::max (pk, std::fabs (p.process (0.0))); dv = std::max (dv, std::fabs (p.supplyVoltage() - vb0)); }
        std::printf ("    apres bascule 50 W : sortie au silence %.1e, derive B+ %.1e V\n", pk, dv);
        CHECK (pk < 1.0e-6 && dv < 1.0e-3, "repos stable apres bascule (%g, %g)", pk, dv);
    }
    {   // Off = echantillon renvoye tel quel, a l'identique
        NoiseGate g; g.prepare (fs); g.setThresholdDb (-90.0); g.setRangeDb (40.0);
        Cleaner c; c.prepare (fs); c.setRumbling (20.0); c.setHarsh (20000.0);
        bool same = true; std::mt19937 rng (7); std::uniform_real_distribution<double> u (-1.0, 1.0);
        for (int i = 0; i < 20000; ++i) { const double x = u (rng); same = same && g.process (x) == x && c.processLow (x) == x && c.processHigh (x) == x; }
        CHECK (same, "gate / Rumbling / Harsh a Off : sortie differente de l'entree");
    }
    auto sineGain = [&] (bool hp, double fc, double f)
    {   // gain en dB d'un filtre a la frequence f
        Cleaner c; c.prepare (fs); if (hp) c.setRumbling (fc); else c.setHarsh (fc);
        std::vector<double> y; const int n = int (fs);
        for (int i = 0; i < n; ++i) { const double x = std::sin (2.0 * kPi * f * i / fs); y.push_back (hp ? c.processLow (x) : c.processHigh (x)); }
        return 20.0 * std::log10 (rmsOf (y, n / 2, size_t (n)) / (1.0 / std::sqrt (2.0)));
    };
    {
        const double g0 = sineGain (true, 120.0, 120.0), g1 = sineGain (true, 120.0, 60.0), g2 = sineGain (true, 120.0, 1000.0);
        std::printf ("    Rumbling 120 Hz : a 120 Hz %.1f dB, a 60 Hz %.1f dB (attendu ~-12), a 1 kHz %.2f dB\n", g0, g1, g2);
        CHECK (std::fabs (g0 + 3.0) < 0.2 && std::fabs (g1 + 12.0) < 1.0 && std::fabs (g2) < 0.1, "Rumbling : %g %g %g", g0, g1, g2);
        const double h0 = sineGain (false, 4000.0, 4000.0), h1 = sineGain (false, 4000.0, 8000.0), h2 = sineGain (false, 4000.0, 500.0);
        std::printf ("    Harsh 4 kHz : a 4 kHz %.1f dB, a 8 kHz %.1f dB (attendu ~-12 a -14, bilineaire), a 500 Hz %.2f dB\n", h0, h1, h2);
        CHECK (std::fabs (h0 + 3.0) < 0.3 && std::fabs (h1 + 13.0) < 2.0 && std::fabs (h2) < 0.1, "Harsh : %g %g %g", h0, h1, h2);
    }
    {   // noise gate : souffle sous le seuil coupe de "range" dB, signal au-dessus intact, ouverture < 1 ms
        NoiseGate g; g.prepare (fs); g.setThresholdDb (-50.0); g.setRangeDb (40.0);
        std::mt19937 rng (3); std::normal_distribution<double> nd (0.0, 1.0);
        const double hiss = std::pow (10.0, -70.0 / 20.0);                // ~ -70 dBFS RMS, 20 dB sous le seuil
        std::vector<double> in, out;
        auto push = [&] (double x) { in.push_back (x); out.push_back (g.process (x)); };
        for (int i = 0; i < int (2.0 * fs); ++i) push (hiss * nd (rng));                                          // 2 s de souffle
        const size_t burstStart = in.size();
        for (int i = 0; i < int (0.5 * fs); ++i) push (0.2 * std::sin (2.0 * kPi * 196.0 * i / fs) + hiss * nd (rng)); // note
        for (int i = 0; i < int (1.0 * fs); ++i) push (0.2 * std::exp (-i / (0.15 * fs)) * std::sin (2.0 * kPi * 196.0 * i / fs) + hiss * nd (rng)); // declin
        const size_t tail = in.size();
        for (int i = 0; i < int (1.5 * fs); ++i) push (hiss * nd (rng));                                          // souffle apres
        const double attHiss = 20.0 * std::log10 (rmsOf (out, size_t (1.2 * fs), burstStart) / rmsOf (in, size_t (1.2 * fs), burstStart));
        const double attAfter = 20.0 * std::log10 (rmsOf (out, tail + size_t (0.9 * fs), out.size()) / rmsOf (in, tail + size_t (0.9 * fs), out.size()));
        const double passNote = 20.0 * std::log10 (rmsOf (out, burstStart + 240, burstStart + 24000) / rmsOf (in, burstStart + 240, burstStart + 24000));
        // ouverture : gain a 1 ms apres le debut de la note
        NoiseGate g2; g2.prepare (fs); g2.setThresholdDb (-50.0); g2.setRangeDb (40.0);
        for (int i = 0; i < int (fs); ++i) g2.process (hiss * nd (rng));
        int tOpen = -1; for (int i = 0; i < 480; ++i) { g2.process (0.2 * std::sin (2.0 * kPi * 196.0 * i / fs)); if (tOpen < 0 && g2.currentGain() > 0.9) tOpen = i; }
        std::printf ("    gate : souffle %.1f dB (range 40), note %.2f dB, souffle apres decl. %.1f dB, ouverture a 90 %% en %.2f ms\n",
                     attHiss, passNote, attAfter, 1000.0 * tOpen / fs);
        CHECK (std::fabs (attHiss + 40.0) < 2.0, "gate : attenuation du souffle %g", attHiss);
        CHECK (std::fabs (passNote) < 0.5, "gate : la note doit passer intacte (%g dB)", passNote);
        CHECK (std::fabs (attAfter + 40.0) < 2.0, "gate : refermeture apres la note (%g)", attAfter);
        CHECK (tOpen >= 0 && 1000.0 * tOpen / fs < 1.0, "gate : ouverture < 1 ms (%d echantillons)", tOpen);
        // pas de pompage sur le declin : peu de transitions ouvert/ferme
        NoiseGate g3; g3.prepare (fs); g3.setThresholdDb (-50.0); g3.setRangeDb (40.0);
        int trans = 0; bool last = g3.isOpen();
        for (int i = 0; i < int (3.0 * fs); ++i) { g3.process (0.2 * std::exp (-i / (0.3 * fs)) * std::sin (2.0 * kPi * 196.0 * i / fs)); if (g3.isOpen() != last) { ++trans; last = g3.isOpen(); } }
        std::printf ("    gate : declin de note -> %d transition(s) ouvert/ferme\n", trans);
        CHECK (trans <= 1, "gate : pompage (%d transitions)", trans);
    }
    {   // le moteur complet reste stable et fini avec gate + filtres actifs
        ods::dsp::AmpEngine e; e.prepare (48000.0, 2); AmpParams ap; ap.gateThresholdDb = -60.0; ap.gateRangeDb = 60.0; ap.rumblingHz = 150.0; ap.harshHz = 6000.0;
        e.setParams (ap);
        std::vector<float> in (48000), out (48000); std::mt19937 rng (5); std::normal_distribution<float> nd (0.0f, 0.01f);
        for (size_t i = 0; i < in.size(); ++i) in[i] = 0.2f * std::sin (2.0f * float (kPi) * 196.0f * float (i) / 48000.0f) + nd (rng);
        e.processBlock (in.data(), out.data(), int (in.size()));
        bool fin = true; double pk = 0; for (float v : out) { fin = fin && std::isfinite (v); pk = std::max (pk, double (std::fabs (v))); }
        CHECK (fin && pk > 0.01, "moteur complet avec gate/filtres (fini=%d, crete %g)", int (fin), pk);
    }
}

int main()
{
    std::printf ("=== PLEXIS ODS : tests du coeur DSP ===\n");
    testQuiescent();
    testTriodeGainAndDistortion();
    testTonestack();
    testVolume();
    testOversampler();
    testPreamp();
    testStability();
    testPowerAmp();
    testEngineAndCpu();
    testTools();
    std::printf ("\n=== %d verifications reussies, %d echecs ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

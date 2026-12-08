// =============================================================================
//  PLEXIS ODS - AmpEngine.h
//
//  Moteur mono complet, sans JUCE :
//      entree (pleine echelle = kFullScaleVolts) -> sur-echantillonnage (2/4/8x)
//      -> Preampli #124 -> PowerAmp -> sous-echantillonnage -> sortie.
//  Le processeur JUCE ne fait que mapper les parametres et copier les tampons.
// =============================================================================
#pragma once

#include "DspCommon.h"
#include "Oversampler.h"
#include "PowerAmp.h"
#include "PreampSection.h"
#include "SignalTools.h"

namespace ods::dsp
{
struct AmpParams
{
    PreampParams preamp;
    double inputTrimDb = 0.0;
    double master = 0.5, presence = 0.5;
    bool   halfPower = false;
    double piBalance = 0.0, biasMa = 33.5, sag = 0.5;
    double outputDb = 0.0;
    // Outils de confort (transparents a leurs valeurs par defaut)
    double gateThresholdDb = -90.0, gateRangeDb = 40.0;   // <= -89.5 dB : gate Off
    double rumblingHz = 20.0, harshHz = 20000.0;          // 20 Hz / 20 kHz : filtres Off
};

class AmpEngine
{
public:
    // 1.0 numerique pleine echelle = 2 V crete a l'entree de l'ampli (niveau DI typique de guitare 0.1 - 1 V).
    static constexpr double kFullScaleVolts = 2.0;

    void prepare (double sampleRate, int log2Oversampling)
    {
        baseFs = sampleRate;
        os.prepare (sampleRate, log2Oversampling);
        gate.prepare (sampleRate);
        cleaner.prepare (sampleRate);
        preamp.prepare (os.osRate());
        power.prepare (os.osRate());
        setParams (params);
    }

    // Change le facteur sur-echantillonnage (re-initialise les etats, pas d'allocation).
    void setOversamplingLog2 (int log2Factor)
    {
        if (os.factor() == (1 << log2Factor)) return;
        os.setFactor (log2Factor);
        os.reset();
        preamp.prepare (os.osRate());
        power.prepare (os.osRate());
        setParams (params);
    }

    int latencySamples() const noexcept { return os.latencySamples(); }
    int oversamplingFactor() const noexcept { return os.factor(); }

    void setParams (const AmpParams& p) noexcept
    {
        params = p;
        preamp.setParams (p.preamp);
        power.setMaster (p.master);
        power.setPresence (p.presence);
        power.setHalfPower (p.halfPower);
        power.setPiBalance (p.piBalance);
        power.setBiasMa (p.biasMa);
        power.setSag (p.sag);
        gate.setThresholdDb (p.gateThresholdDb);
        gate.setRangeDb (p.gateRangeDb);
        cleaner.setRumbling (p.rumblingHz);
        cleaner.setHarsh (p.harshHz);
        inGain  = std::pow (10.0, p.inputTrimDb / 20.0) * kFullScaleVolts;
        outGain = std::pow (10.0, p.outputDb / 20.0);
    }

    void processBlock (const float* in, float* out, int n) noexcept
    {
        auto core = [this] (double v) noexcept
        {
            return power.process (preamp.process (v));
        };

        for (int i = 0; i < n; ++i)
        {
            double x = gate.process (double (in[i]));        // tete de chaine
            x = cleaner.processLow (x);                      // Rumbling (avant le preampli)
            double y = os.process (x * inGain, core);
            if (! isFiniteValue (y) || std::fabs (y) > 1.0e3)
            {
                // Garde-fou : divergence numerique -> reinitialisation douce.
                os.reset(); preamp.prepare (os.osRate()); power.prepare (os.osRate()); setParams (params);
                y = 0.0;
            }
            y = cleaner.processHigh (y);                     // Harsh (fin de chaine)
            out[i] = float (y * outGain);
        }
    }

    PreampSection& preampSection() noexcept { return preamp; }

private:
    double baseFs = 44100.0;
    AmpParams params;
    Oversampler os;
    NoiseGate gate;
    Cleaner cleaner;
    PreampSection preamp;
    PowerAmp power;
    double inGain = AmpEngine::kFullScaleVolts, outGain = 1.0;
};

} // namespace ods::dsp

#include "PluginProcessor.h"
#include "PluginEditor.h"

PlexisOdsProcessor::PlexisOdsProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", ods::createParameterLayout())
{
}

bool PlexisOdsProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
           && l.getMainInputChannelSet() == out;
}

ods::dsp::AmpParams PlexisOdsProcessor::readParams() const
{
    using namespace ods::ids;
    ods::dsp::AmpParams a;
    auto& p = a.preamp;
    p.fetInput  = raw (inputSel) > 0.5f;
    p.fetTrim   = raw (fetTrim) / 10.0;
    p.volume    = raw (volume) / 10.0;
    p.bright    = raw (bright) > 0.5f;
    p.deep      = raw (deep) > 0.5f;
    p.jazz      = raw (rockJazz) > 0.5f;
    p.treble    = raw (treble) / 10.0;
    p.middle    = raw (middle) / 10.0;
    p.bass      = raw (bass) / 10.0;
    p.pab       = raw (pab) > 0.5f;
    p.odOn      = raw (odOn) > 0.5f;
    p.odLevel   = raw (odLevel) / 10.0;
    p.odRatio   = raw (odRatio) / 10.0;
    p.odTrimmer = raw (odTrimmer) / 10.0;
    a.inputTrimDb = raw (inputTrim);
    a.master    = raw (master) / 10.0;
    a.presence  = raw (presence) / 10.0;
    a.halfPower = raw (power50) > 0.5f;
    a.piBalance = raw (piBalance);
    a.biasMa    = raw (biasMa);
    a.sag       = raw (sag);
    a.outputDb  = raw (outputLevel);
    a.rumblingHz = raw (rumbling);
    a.harshHz    = raw (harsh);
    a.gateThresholdDb = raw (gateThresh);
    a.gateRangeDb     = raw (gateRange);
    return a;
}

void PlexisOdsProcessor::prepareToPlay (double sr, int maxBlock)
{
    currentOsLog2 = 1 + int (raw (ods::ids::oversampling));       // 0->2x, 1->4x, 2->8x
    engine.prepare (sr, currentOsLog2);
    engine.setParams (readParams());
    engine.preampSection().snapControls();
    mono.assign (size_t (std::max (maxBlock, 1)), 0.0f);
    outMono.assign (mono.size(), 0.0f);
    setLatencySamples (engine.latencySamples());
}

void PlexisOdsProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int nCh = buf.getNumChannels(), n = buf.getNumSamples();

    const int wantLog2 = 1 + int (raw (ods::ids::oversampling));
    if (wantLog2 != currentOsLog2)
    {
        currentOsLog2 = wantLog2;
        engine.setOversamplingLog2 (wantLog2);
        pendingLatency = engine.latencySamples();
        triggerAsyncUpdate();
    }
    engine.setParams (readParams());

    for (int start = 0; start < n; start += int (mono.size()))
    {
        const int len = std::min (int (mono.size()), n - start);
        // somme mono
        std::fill (mono.begin(), mono.begin() + len, 0.0f);
        for (int c = 0; c < nCh; ++c)
            juce::FloatVectorOperations::add (mono.data(), buf.getReadPointer (c) + start, len);
        if (nCh > 1) juce::FloatVectorOperations::multiply (mono.data(), 1.0f / float (nCh), len);

        engine.processBlock (mono.data(), outMono.data(), len);

        for (int c = 0; c < nCh; ++c)
            juce::FloatVectorOperations::copy (buf.getWritePointer (c) + start, outMono.data(), len);
    }
}

juce::AudioProcessorEditor* PlexisOdsProcessor::createEditor()
{
    return new PlexisOdsEditor (*this);
}

void PlexisOdsProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}

void PlexisOdsProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PlexisOdsProcessor(); }

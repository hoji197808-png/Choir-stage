#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

APVTS::ParameterLayout ChoirStageProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    for (int g = 0; g < choir::kGroups; ++g)
    {
        const juce::String n = ids::groupName[g];
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { ids::gx (g), 1 }, n + " X (left-right)",
                                                                  juce::NormalisableRange<float> (-1.0f, 1.0f, 0.001f), defaultX[g]));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { ids::gy (g), 1 }, n + " Depth (near-far)",
                                                                  juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), defaultY[g]));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { ids::gl (g), 1 }, n + " Level", juce::NormalisableRange<float> (0.0f, 2.0f, 0.001f, 0.6f), 1.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) {
                return v < 0.001f ? juce::String ("-inf dB") : juce::String (juce::Decibels::gainToDecibels (v), 1) + " dB";
            })));
    }

    p.push_back (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "voices", 1 }, "Voices per group", 1, choir::kMaxVoices, 8));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "variety", 1 }, "Timbre variety", 0.0f, 1.0f, 0.7f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "hmix", 1 }, "Harmony mix", 0.0f, 1.0f, 0.35f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "micx", 1 }, "Mic X", -1.0f, 1.0f, 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "micy", 1 }, "Mic Y", 0.0f, 1.0f, 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "leadx", 1 }, "Lead X", -1.0f, 1.0f, 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "leady", 1 }, "Lead Y", 0.0f, 1.0f, 0.12f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "spread", 1 }, "Spread", 0.0f, 1.0f, 0.5f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "vibrato", 1 }, "Vibrato", 0.0f, 1.0f, 0.4f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "harmony", 1 }, "Harmony",
        juce::StringArray { "Unison", "Octaves", "Open fifths", "Major chord", "Minor chord" }, 3));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "revmix", 1 }, "Reverb", 0.0f, 1.0f, 0.35f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "revsize", 1 }, "Hall size", 0.0f, 1.0f, 0.75f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "mix", 1 }, "Mix", 0.0f, 1.0f, 0.5f));
    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "lead", 1 }, "Lead singer on", true));
    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "choir", 1 }, "Choir on", true));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "out", 1 }, "Output",
                                                              juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f));

    return { p.begin(), p.end() };
}

ChoirStageProcessor::ChoirStageProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    pVoices = apvts.getRawParameterValue ("voices");
    pSpread = apvts.getRawParameterValue ("spread");
    pVibrato = apvts.getRawParameterValue ("vibrato");
    pHarmony = apvts.getRawParameterValue ("harmony");
    pRevMix = apvts.getRawParameterValue ("revmix");
    pRevSize = apvts.getRawParameterValue ("revsize");
    pMix = apvts.getRawParameterValue ("mix");
    pOut = apvts.getRawParameterValue ("out");
    pLead = apvts.getRawParameterValue ("lead");
    pChoir = apvts.getRawParameterValue ("choir");
    pVariety = apvts.getRawParameterValue ("variety");
    pHMix = apvts.getRawParameterValue ("hmix");
    pMicX = apvts.getRawParameterValue ("micx");
    pMicY = apvts.getRawParameterValue ("micy");
    pLeadX = apvts.getRawParameterValue ("leadx");
    pLeadY = apvts.getRawParameterValue ("leady");
    for (int g = 0; g < choir::kGroups; ++g)
    {
        pX[g] = apvts.getRawParameterValue (ids::gx (g));
        pY[g] = apvts.getRawParameterValue (ids::gy (g));
        pL[g] = apvts.getRawParameterValue (ids::gl (g));
    }
}

bool ChoirStageProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    if (l.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    return l.getMainInputChannelSet() == juce::AudioChannelSet::mono()
           || l.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

void ChoirStageProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
}

void ChoirStageProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    const int numSamples = buffer.getNumSamples();
    for (int c = numIn; c < buffer.getNumChannels(); ++c)
        if (c >= 1) buffer.clear (c, 0, numSamples); // для моно-входа второй канал берём из первого ниже

    choir::Params prm;
    for (int g = 0; g < choir::kGroups; ++g)
        prm.group[(size_t) g] = { pX[g]->load(), pY[g]->load(), pL[g]->load() };
    prm.voices = (int) std::lround (pVoices->load());
    prm.spread = pSpread->load();
    prm.vibrato = pVibrato->load();
    prm.harmony = (int) std::lround (pHarmony->load());
    prm.reverbMix = pRevMix->load();
    prm.reverbSize = pRevSize->load();
    prm.variety = pVariety->load();
    prm.harmonyMix = pHMix->load();
    prm.micX = pMicX->load();
    prm.micY = pMicY->load();
    prm.leadX = pLeadX->load();
    prm.leadY = pLeadY->load();
    prm.leadOn = pLead->load() > 0.5f;
    prm.choirOn = pChoir->load() > 0.5f;
    engine.setParams (prm);

    const float mix = pMix->load();
    const float outGain = juce::Decibels::decibelsToGain (pOut->load());
    const float dryG = std::cos (mix * juce::MathConstants<float>::halfPi);
    const float wetG = std::sin (mix * juce::MathConstants<float>::halfPi);

    float* chL = buffer.getWritePointer (0);
    float* chR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : chL;
    const bool monoIn = numIn < 2;

    for (int pos = 0; pos < numSamples; pos += kChunk)
    {
        const int n = std::min (kChunk, numSamples - pos);
        float* l = chL + pos;
        float* r = chR + pos;
        if (monoIn)
            std::copy (l, l + n, r);
        for (int i = 0; i < n; ++i)
            mono[(size_t) i] = 0.5f * (l[i] + r[i]);

        // хор и главный певец считаются в ядре; включение/выключение (LEAD / CHOIR) там же, плавно
        engine.process (mono.data(), wetL.data(), wetR.data(), leadL.data(), leadR.data(), n);

        for (int i = 0; i < n; ++i)
        {
            l[i] = (leadL[(size_t) i] * dryG + wetL[(size_t) i] * wetG) * outGain;
            r[i] = (leadR[(size_t) i] * dryG + wetR[(size_t) i] * wetG) * outGain;
        }
        float eL = 0.0f, eR = 0.0f;
        for (int i = 0; i < n; ++i) { eL += l[i] * l[i]; eR += r[i] * r[i]; }
        meterL.store (std::sqrt (eL / (float) n));
        meterR.store (std::sqrt (eR / (float) n));
    }
}

// (состояние лида/хора запоминаем в конце блока ниже)
juce::AudioProcessorEditor* ChoirStageProcessor::createEditor()
{
    return new ChoirStageEditor (*this);
}

void ChoirStageProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ChoirStageProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChoirStageProcessor();
}

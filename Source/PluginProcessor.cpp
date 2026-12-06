#include "PluginProcessor.h"
#include "PluginEditor.h"

MaleToFemaleProcessor::MaleToFemaleProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout MaleToFemaleProcessor::createLayout()
{
    using juce::ParameterID;
    using juce::NormalisableRange;

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    // Pitch: +5 semitones is a good starting point for male -> female
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "pitch", 1 }, "Pitch",
        NormalisableRange<float> (-12.0f, 12.0f, 0.01f), 5.0f));

    // Formant: +2.5 semitones ~ +15% (shorter vocal tract)
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "formant", 1 }, "Formant",
        NormalisableRange<float> (-6.0f, 8.0f, 0.01f), 2.5f));

    // Tone: -1 rough ... +1 soft
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "tone", 1 }, "Rough-Soft",
        NormalisableRange<float> (-1.0f, 1.0f, 0.001f), 0.0f));

    return { p.begin(), p.end() };
}

void MaleToFemaleProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    for (auto& s : shifters)
        s.prepare (sampleRate);
    gritPhase = 0.0f;
    setLatencySamples (VoiceShifter::N);
}

bool MaleToFemaleProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void MaleToFemaleProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh      = juce::jmin (buffer.getNumChannels(), 2);
    const int numSamples = buffer.getNumSamples();

    const float pitchSt   = apvts.getRawParameterValue ("pitch")->load();
    const float formantSt = apvts.getRawParameterValue ("formant")->load();
    const float tone      = apvts.getRawParameterValue ("tone")->load();

    const float pitchRatio   = std::pow (2.0f, pitchSt / 12.0f);
    const float formantRatio = std::pow (2.0f, formantSt / 12.0f);

    const float rough   = juce::jmax (0.0f, -tone);
    const float gritInc = juce::MathConstants<float>::twoPi * 65.0f / (float) currentSampleRate;
    const float drive   = 1.0f + 4.0f * rough;
    const float norm    = 1.0f / std::sqrt (drive);

    for (int ch = 0; ch < numCh; ++ch)
    {
        auto& sh = shifters[(size_t) ch];
        sh.setParams (pitchRatio, formantRatio, tone);

        float* data = buffer.getWritePointer (ch);
        float ph = gritPhase;

        for (int i = 0; i < numSamples; ++i)
        {
            float y = sh.process (data[i]);

            if (rough > 0.0f)
            {
                // growl: slow amplitude modulation + soft clipping
                const float mod = 1.0f - 0.6f * rough * (0.5f + 0.5f * std::sin (ph));
                y = std::tanh (drive * y * mod) * norm;
                ph += gritInc;
            }
            data[i] = y;
        }
        if (ch == numCh - 1)
        {
            gritPhase = ph;
            if (gritPhase > juce::MathConstants<float>::twoPi)
                gritPhase = std::fmod (gritPhase, juce::MathConstants<float>::twoPi);
        }
    }
}

juce::AudioProcessorEditor* MaleToFemaleProcessor::createEditor()
{
    return new MaleToFemaleEditor (*this);
}

void MaleToFemaleProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void MaleToFemaleProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MaleToFemaleProcessor();
}

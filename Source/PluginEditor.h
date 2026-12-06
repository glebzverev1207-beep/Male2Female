#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class MaleToFemaleEditor : public juce::AudioProcessorEditor
{
public:
    explicit MaleToFemaleEditor (MaleToFemaleProcessor& p)
        : juce::AudioProcessorEditor (&p), proc (p)
    {
        setup (knobs[0], "Pitch (st)",        "pitch",   p);
        setup (knobs[1], "Formant (st)",      "formant", p);
        setup (knobs[2], "Rough <-> Soft",    "tone",    p);
        knobs[2].slider.setDoubleClickReturnValue (true, 0.0);

        // name, pitch (st), formant (st), tone (-1 rough ... +1 soft)
        struct Preset { const char* name; float pitch, formant, tone; };
        static const Preset presets[3] = {
            { "Rough",   4.0f, 2.0f, -0.6f },
            { "Medium",  5.0f, 2.5f,  0.0f },
            { "Squeaky", 8.0f, 4.5f,  0.2f }
        };

        for (int i = 0; i < 3; ++i)
        {
            auto& b = presetButtons[(size_t) i];
            b.setButtonText (presets[i].name);
            const auto pr = presets[i];
            b.onClick = [this, pr]
            {
                setParam ("pitch",   pr.pitch);
                setParam ("formant", pr.formant);
                setParam ("tone",    pr.tone);
            };
            addAndMakeVisible (b);
        }

        setSize (480, 310);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1e1e24));
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (18.0f));
        g.drawText ("Male To Female", getLocalBounds().removeFromTop (36),
                    juce::Justification::centred);
    }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedTop (40).reduced (10);

        auto row = area.removeFromTop (44);
        const int bw = row.getWidth() / 3;
        for (auto& b : presetButtons)
            b.setBounds (row.removeFromLeft (bw).reduced (6, 4));

        const int w = area.getWidth() / 3;
        for (auto& k : knobs)
        {
            auto col = area.removeFromLeft (w);
            k.label.setBounds (col.removeFromTop (24));
            k.slider.setBounds (col);
        }
    }

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void setup (Knob& k, const juce::String& text, const juce::String& id,
                MaleToFemaleProcessor& p)
    {
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 22);
        addAndMakeVisible (k.slider);

        k.label.setText (text, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, juce::Colours::white);
        addAndMakeVisible (k.label);

        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            p.apvts, id, k.slider);
    }

    void setParam (const juce::String& id, float value)
    {
        if (auto* prm = proc.apvts.getParameter (id))
            prm->setValueNotifyingHost (prm->convertTo0to1 (value));
    }

    MaleToFemaleProcessor& proc;
    std::array<juce::TextButton, 3> presetButtons;
    std::array<Knob, 3> knobs;
};

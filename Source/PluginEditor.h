#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "PluginProcessor.h"

class PrismaEditor final : public juce::AudioProcessorEditor,
                           private juce::Timer
{
public:
    explicit PrismaEditor (PrismaProcessor&);
    ~PrismaEditor() override;

    void resized() override;

private:
    using State = juce::AudioProcessorValueTreeState;

    // Tudo é desenhado num tamanho fixo e depois escalado para a janela
    struct Canvas final : public juce::Component
    {
        std::function<void (juce::Graphics&)> painter;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
    };

    struct Knob
    {
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<State::SliderAttachment> attachment;

        void setAlpha (float a) { label->setAlpha (a); slider->setAlpha (a); }
    };

    struct Toggle
    {
        std::unique_ptr<juce::TextButton> button;
        std::unique_ptr<State::ButtonAttachment> attachment;
    };

    Knob& addKnob (const char* id, const char* title, juce::Rectangle<int> area,
                   juce::Slider::SliderStyle = juce::Slider::RotaryHorizontalVerticalDrag);
    Toggle& addToggle (const char* id, juce::Rectangle<int> area);
    void paintCanvas (juce::Graphics&);
    void paintCurve (juce::Graphics&);
    void timerCallback() override;

    PrismaProcessor& plugin;
    juce::LookAndFeel_V4 lookAndFeel;
    Canvas canvas;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<Toggle>> toggles;

    Knob* subFreqKnob = nullptr;
    std::vector<Knob*> envKnobs;
    Toggle* modeToggle = nullptr; Toggle* subToggle = nullptr; Toggle* subModeToggle = nullptr;
    Toggle* envToggle = nullptr;  Toggle* retriggerToggle = nullptr;

    juce::String info;
    juce::String curveSignature;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PrismaEditor)
};

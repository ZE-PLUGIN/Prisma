#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>

#include "dsp/DispersionEngine.h"

class PrismaProcessor final : public juce::AudioProcessor
{
public:
    PrismaProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Prisma"; }
    bool acceptsMidi() const override { return true; }   // recebe as notas para seguir o pitch
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // Lidos pela interface
    std::atomic<float> centerHzNow { 200.0f };
    std::atomic<int>   noteNow { -1 };

    prisma::Params currentParams() const { return readParams(); }   // para a curva da interface

    // Versão do formato salvo. 1: Oitava só valia no modo MIDI. 2: vale nos dois modos.
    static constexpr int kStateVersion = 2;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    prisma::Params readParams() const;
    void processRange (juce::AudioBuffer<float>&, int numChannels, int start, int end,
                       const prisma::Params&);

    struct Raw
    {
        std::atomic<float>* midi;    std::atomic<float>* freq;
        std::atomic<float>* octave;  std::atomic<float>* amount;
        std::atomic<float>* q;       std::atomic<float>* glide;
        std::atomic<float>* subMono; std::atomic<float>* subFreq;
        std::atomic<float>* subMode;
        std::atomic<float>* semitones; std::atomic<float>* fine;
        std::atomic<float>* envOn;     std::atomic<float>* envOctaves;
        std::atomic<float>* envCeiling; std::atomic<float>* envDecay;
        std::atomic<float>* envRetrigger; std::atomic<float>* envAttack;
    } raw {};

    prisma::DispersionEngine engine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PrismaProcessor)
};

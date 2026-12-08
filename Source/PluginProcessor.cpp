#include "PluginProcessor.h"
#include "PluginEditor.h"

PrismaProcessor::PrismaProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id); };

    raw = { get ("midi"), get ("freq"), get ("octave"), get ("amount"), get ("q"),
            get ("glide"), get ("submono"), get ("subfreq"), get ("submode"),
            get ("semitones"), get ("fine"), get ("envon"), get ("envoct"),
            get ("envceil"), get ("envdecay"), get ("envretrig"), get ("envattack") };
}

juce::AudioProcessorValueTreeState::ParameterLayout PrismaProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto id = [] (const char* name) { return ParameterID { name, 1 }; };

    auto toggle = [&] (const char* pid, const char* name, bool def)
    {
        layout.add (std::make_unique<AudioParameterBool> (id (pid), String::fromUTF8 (name), def));
    };

    auto integer = [&] (const char* pid, const char* name, int lo, int hi, int def,
                        std::function<String (int)> text)
    {
        layout.add (std::make_unique<AudioParameterInt> (
            id (pid), String::fromUTF8 (name), lo, hi, def,
            AudioParameterIntAttributes().withStringFromValueFunction (
                [text] (int v, int) { return text (v); })));
    };

    auto number = [&] (const char* pid, const char* name, NormalisableRange<float> range,
                       float def, String suffix, int decimals)
    {
        layout.add (std::make_unique<AudioParameterFloat> (
            id (pid), String::fromUTF8 (name), range, def,
            AudioParameterFloatAttributes()
                .withStringFromValueFunction ([suffix, decimals] (float v, int)
                {
                    return (decimals == 0 ? String (roundToInt (v)) : String (v, decimals)) + suffix;
                })
                .withValueFromStringFunction ([] (const String& s) { return s.getFloatValue(); })));
    };

    toggle ("midi", "Seguir MIDI", true);

    NormalisableRange<float> freqRange { 20.0f, 20000.0f };
    freqRange.setSkewForCentre (200.0f);
    number ("freq", "Frequência", freqRange, 200.0f, " Hz", 0);

    // Os IDs ("octave", "subfreq"...) não mudam entre versões: projetos salvos dependem deles.
    integer ("octave", "Oitava", -2, 4, 0, [] (int v)
    {
        return (v > 0 ? "+" : "") + String (v) + String::fromUTF8 (" oit");
    });

    integer ("semitones", "Semitons", -6, 6, 0, [] (int v)
    {
        return (v > 0 ? "+" : "") + String (v) + " st";
    });

    number ("fine", "Fine", { -1.0f, 1.0f, 0.01f }, 0.0f, " st", 2);

    integer ("amount", "Amount", 0, prisma::DispersionEngine::kMaxStages, 4,
             [] (int v) { return String (v); });

    number ("q", "Q", { 0.0f, 1.41f, 0.001f }, 0.707f, "", 3);

    NormalisableRange<float> glideRange { 0.0f, 500.0f };
    glideRange.setSkewForCentre (60.0f);
    number ("glide", "Glide", glideRange, 0.0f, " ms", 0);

    toggle ("envon", "Envelope", false);
    number ("envoct", "Env", { 0.0f, 10.0f, 0.01f }, 3.0f, " oit", 2);

    NormalisableRange<float> ceilingRange { 200.0f, 20000.0f };
    ceilingRange.setSkewForCentre (2000.0f);
    number ("envceil", "Teto", ceilingRange, 20000.0f, " Hz", 0);

    NormalisableRange<float> attackRange { 0.0f, 500.0f };
    attackRange.setSkewForCentre (50.0f);
    number ("envattack", "Attack", attackRange, 0.0f, " ms", 0);

    NormalisableRange<float> decayRange { 5.0f, 1500.0f };
    decayRange.setSkewForCentre (150.0f);
    number ("envdecay", "Decay", decayRange, 150.0f, " ms", 0);

    toggle ("envretrig", "Redisparo em legato", true);

    toggle ("submono", "Sub mono", false);

    NormalisableRange<float> subRange { 40.0f, 400.0f };
    subRange.setSkewForCentre (120.0f);
    number ("subfreq", "Corte do sub", subRange, 120.0f, " Hz", 0);

    layout.add (std::make_unique<AudioParameterChoice> (
        id ("submode"), String::fromUTF8 ("Sub: opção"), StringArray { "A", "B" }, 0));

    return layout;
}

prisma::Params PrismaProcessor::readParams() const
{
    prisma::Params p;
    auto asInt = [] (const std::atomic<float>* v) { return juce::roundToInt (v->load()); };
    auto asBool = [] (const std::atomic<float>* v) { return v->load() > 0.5f; };

    p.midiMode  = asBool (raw.midi);
    p.frequency = raw.freq->load();
    p.octave    = asInt (raw.octave);
    p.amount    = asInt (raw.amount);
    p.q         = raw.q->load();
    p.glideMs   = raw.glide->load();
    p.subMono   = asBool (raw.subMono);
    p.subFreq   = raw.subFreq->load();
    p.subMode   = asInt (raw.subMode) == 1 ? prisma::SubMode::B : prisma::SubMode::A;
    p.semitones = asInt (raw.semitones);
    p.fine      = raw.fine->load();
    p.envOn        = asBool (raw.envOn);
    p.envOctaves   = raw.envOctaves->load();
    p.envCeiling   = raw.envCeiling->load();
    p.envAttackMs  = raw.envAttack->load();
    p.envDecayMs   = raw.envDecay->load();
    p.envRetrigger = asBool (raw.envRetrigger);
    return p;
}

void PrismaProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate, juce::jmax (1, getTotalNumOutputChannels()));
}

bool PrismaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();

    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
        && layouts.getMainInputChannelSet() == out;
}

void PrismaProcessor::processRange (juce::AudioBuffer<float>& buffer, int numChannels,
                                    int start, int end, const prisma::Params& p)
{
    if (end <= start)
        return;

    float* ptrs[prisma::DispersionEngine::kMaxChannels] {};
    for (int ch = 0; ch < numChannels; ++ch)
        ptrs[ch] = buffer.getWritePointer (ch, start);

    engine.process (ptrs, numChannels, end - start, p);
}

void PrismaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const auto params = readParams();
    const int numSamples = buffer.getNumSamples();
    const int numChannels = juce::jmin (buffer.getNumChannels(), getTotalNumOutputChannels(),
                                        prisma::DispersionEngine::kMaxChannels);

    // Divide o bloco em cada nota nova, para a troca cair na amostra certa
    int position = 0;

    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();

        // O note off não muda o centro (sample and hold); só marca a nota como solta,
        // para o envelope saber se a próxima chega em legato
        if (message.isNoteOff())
        {
            engine.noteOff (message.getNoteNumber());
            continue;
        }

        if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            engine.allNotesOff();
            continue;
        }

        if (! message.isNoteOn())
            continue;

        const int at = juce::jlimit (position, numSamples, metadata.samplePosition);
        processRange (buffer, numChannels, position, at, params);
        position = at;
        engine.noteOn (message.getNoteNumber(), params);
    }

    processRange (buffer, numChannels, position, numSamples, params);

    centerHzNow.store ((float) engine.currentCenterHz(), std::memory_order_relaxed);
    noteNow.store (engine.heldNote(), std::memory_order_relaxed);
}

juce::AudioProcessorEditor* PrismaProcessor::createEditor()
{
    return new PrismaEditor (*this);
}

void PrismaProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    auto state = apvts.copyState();
    state.setProperty ("stateVersion", kStateVersion, nullptr);

    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void PrismaProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);

    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    const int version = xml->getIntAttribute ("stateVersion", 1);
    bool savedInAudioMode = false;

    for (auto* param : xml->getChildWithTagNameIterator ("PARAM"))
        if (param->getStringAttribute ("id") == "midi")
            savedInAudioMode = param->getDoubleAttribute ("value", 1.0) < 0.5;

    // Na versão 1 a Oitava não valia no modo áudio. Um projeto salvo assim, com a
    // Oitava em +1 (o padrão antigo), passaria a soar uma oitava acima: zera.
    if (version < 2 && savedInAudioMode)
        for (auto* param : xml->getChildWithTagNameIterator ("PARAM"))
            if (param->getStringAttribute ("id") == "octave")
                param->setAttribute ("value", 0);

    apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PrismaProcessor();
}

#include "PluginEditor.h"

#include <array>
#include <cmath>

namespace
{
    const juce::Colour background { 0xff15161b };
    const juce::Colour panel      { 0xff21232b };
    const juce::Colour accent     { 0xff7ad0ff };
    const juce::Colour textColour { 0xffe8e6e1 };
    const juce::Colour dimText    { 0xff8c8f99 };

    // Tamanho de desenho; a janela pode ir de 75% a 200% dele, sempre na mesma proporção
    constexpr int kWidth = 920, kHeight = 450, kHeader = 50;
    constexpr int kKnobW = 104, kKnobH = 120;

    const juce::Rectangle<int> dispersionPanel { 8, kHeader, 560, kHeight - kHeader - 8 };
    const juce::Rectangle<int> subPanel        { 576, kHeader, 336, 182 };
    const juce::Rectangle<int> envPanel        { 576, 240, 336, kHeight - 240 - 8 };
    const juce::Rectangle<int> curveArea       { 20, 122, 536, 108 };

    juce::String noteName (int note)
    {
        static const char* const names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (names[note % 12]) + juce::String (note / 12 - 1);   // 60 = C4
    }

    juce::String hzText (double hz)
    {
        return hz >= 1000.0 ? juce::String (hz / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
    }
}

PrismaEditor::PrismaEditor (PrismaProcessor& p)
    : AudioProcessorEditor (p), plugin (p)
{
    lookAndFeel.setColour (juce::Slider::rotarySliderFillColourId, accent);
    lookAndFeel.setColour (juce::Slider::trackColourId, accent);
    lookAndFeel.setColour (juce::Slider::thumbColourId, textColour);
    lookAndFeel.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    lookAndFeel.setColour (juce::Slider::textBoxTextColourId, textColour);
    lookAndFeel.setColour (juce::Label::textColourId, textColour);
    lookAndFeel.setColour (juce::TextButton::buttonColourId, background);
    lookAndFeel.setColour (juce::TextButton::buttonOnColourId, accent);
    lookAndFeel.setColour (juce::TextButton::textColourOnId, background);
    lookAndFeel.setColour (juce::TextButton::textColourOffId, textColour);
    setLookAndFeel (&lookAndFeel);

    canvas.painter = [this] (juce::Graphics& g) { paintCanvas (g); };
    canvas.setBounds (0, 0, kWidth, kHeight);
    addAndMakeVisible (canvas);

    // DISPERSÃO: fonte, curva, cinco knobs e, abaixo, Semitons e Fine
    modeToggle = &addToggle ("midi", { 20, 86, 150, 28 });

    const int knobY = 240;
    addKnob ("freq",   "Frequência", { 14,  knobY, kKnobW, kKnobH });
    addKnob ("octave", "Oitava",     { 124, knobY, kKnobW, kKnobH });
    addKnob ("amount", "Amount",     { 234, knobY, kKnobW, kKnobH });
    addKnob ("q",      "Q",          { 344, knobY, kKnobW, kKnobH });
    addKnob ("glide",  "Glide",      { 454, knobY, kKnobW, kKnobH });

    addKnob ("semitones", "Semitons", { 124, 366, kKnobW, 66 }, juce::Slider::LinearHorizontal);
    addKnob ("fine",      "Fine",     { 251, 366, 70, 70 });

    // SUB MONO
    subToggle     = &addToggle ("submono", { 588, 86, 150, 28 });
    subModeToggle = &addToggle ("submode", { 750, 86, 150, 28 });
    subFreqKnob   = &addKnob ("subfreq", "Corte", { 588, 118, kKnobW, 108 });

    // ENVELOPE (só no modo MIDI)
    envToggle       = &addToggle ("envon",     { 588, 276, 150, 28 });
    retriggerToggle = &addToggle ("envretrig", { 750, 276, 150, 28 });
    // Quatro knobs mais estreitos para caber no painel: Env, Teto, Attack, Decay
    envKnobs = { &addKnob ("envoct",    "Env",    { 586, 312, 80, kKnobH }),
                 &addKnob ("envceil",   "Teto",   { 666, 312, 80, kKnobH }),
                 &addKnob ("envattack", "Attack", { 746, 312, 80, kKnobH }),
                 &addKnob ("envdecay",  "Decay",  { 826, 312, 80, kKnobH }) };

    setResizable (true, true);
    setResizeLimits (kWidth * 3 / 4, kHeight * 3 / 4, kWidth * 2, kHeight * 2);
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio ((double) kWidth / (double) kHeight);

    setSize (kWidth, kHeight);
    timerCallback();
    startTimerHz (30);
}

PrismaEditor::~PrismaEditor()
{
    setLookAndFeel (nullptr);
}

PrismaEditor::Knob& PrismaEditor::addKnob (const char* id, const char* title, juce::Rectangle<int> area,
                                           juce::Slider::SliderStyle style)
{
    auto knob = std::make_unique<Knob>();

    knob->label = std::make_unique<juce::Label>();
    knob->label->setText (juce::String::fromUTF8 (title), juce::dontSendNotification);
    knob->label->setJustificationType (juce::Justification::centred);
    knob->label->setBounds (area.removeFromTop (18));
    canvas.addAndMakeVisible (*knob->label);

    knob->slider = std::make_unique<juce::Slider> (style, juce::Slider::TextBoxBelow);
    knob->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, area.getWidth(), 18);
    knob->slider->setBounds (area);
    canvas.addAndMakeVisible (*knob->slider);
    knob->attachment = std::make_unique<State::SliderAttachment> (plugin.apvts, id, *knob->slider);

    knobs.push_back (std::move (knob));
    return *knobs.back();
}

PrismaEditor::Toggle& PrismaEditor::addToggle (const char* id, juce::Rectangle<int> area)
{
    auto toggle = std::make_unique<Toggle>();

    toggle->button = std::make_unique<juce::TextButton>();
    toggle->button->setClickingTogglesState (true);
    toggle->button->setBounds (area);
    canvas.addAndMakeVisible (*toggle->button);
    toggle->attachment = std::make_unique<State::ButtonAttachment> (plugin.apvts, id, *toggle->button);

    toggles.push_back (std::move (toggle));
    return *toggles.back();
}

void PrismaEditor::paintCanvas (juce::Graphics& g)
{
    g.fillAll (background);

    g.setColour (textColour);
    g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
    g.drawText ("PRISMA", 16, 0, 200, kHeader, juce::Justification::centredLeft);

    g.setFont (juce::Font (juce::FontOptions (15.0f)));
    g.setColour (accent);
    g.drawText (info, 200, 0, kWidth - 216, kHeader, juce::Justification::centredRight);

    g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));

    for (const auto& [area, title] : { std::pair { dispersionPanel, "DISPERSÃO" },
                                       std::pair { subPanel, "SUB MONO" },
                                       std::pair { envPanel, "ENVELOPE (MIDI)" } })
    {
        g.setColour (panel);
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        g.setColour (accent);
        g.drawText (juce::String::fromUTF8 (title), area.withHeight (30), juce::Justification::centred);
    }

    paintCurve (g);
}

void PrismaEditor::paintCurve (juce::Graphics& g)
{
    // Atraso de cada frequência (ms, área) e fase (linha em serra, de 0° a -360°: um dente
    // por estágio), calculados pela fórmula dos filtros, não medidos
    const auto area = curveArea.toFloat();
    g.setColour (background);
    g.fillRoundedRectangle (area, 4.0f);

    const auto p = plugin.currentParams();
    double sr = plugin.getSampleRate();
    if (sr <= 0.0)
        sr = 48000.0;

    const double center = plugin.centerHzNow.load (std::memory_order_relaxed);
    const int stages = juce::jlimit (0, prisma::DispersionEngine::kMaxStages, p.amount);
    const double q = juce::jmax ((double) p.q, (double) prisma::DispersionEngine::kMinQ);

    auto xFor = [&] (double hz)
    {
        return area.getX() + area.getWidth() * (float) (std::log (hz / 20.0) / std::log (1000.0));
    };

    // Muitos pontos: com 15 estágios e Q alto os dentes ficam estreitos perto do centro
    constexpr int kPoints = 720;
    std::array<double, kPoints> delayMs {};
    std::array<double, kPoints> phase {};
    double peak = 0.0;

    for (int i = 0; i < kPoints; ++i)
    {
        const double hz = 20.0 * std::pow (1000.0, i / (double) (kPoints - 1));
        const double samples = prisma::DispersionEngine::stageGroupDelaySamples (center, q, sr, hz);
        delayMs[(size_t) i] = juce::jmax (0.0, stages * samples / sr * 1000.0);
        phase[(size_t) i] = stages * prisma::DispersionEngine::stagePhaseRadians (center, q, sr, hz);
        peak = juce::jmax (peak, delayMs[(size_t) i]);
    }

    double scale = 2.0;
    for (double step : { 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0 })
    {
        scale = step;
        if (step >= peak * 1.05)
            break;
    }

    // Faixa do sub mono
    if (p.subMono)
    {
        g.setColour (accent.withAlpha (0.08f));
        g.fillRect (area.withRight (xFor (juce::jlimit (20.0, 20000.0, (double) p.subFreq))));
    }

    // Grade: 100 Hz, 1 kHz, 10 kHz
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    for (double hz : { 100.0, 1000.0, 10000.0 })
    {
        const float x = xFor (hz);
        g.setColour (panel.brighter (0.25f));
        g.drawVerticalLine (juce::roundToInt (x), area.getY(), area.getBottom());
        g.setColour (dimText);
        g.drawText (hzText (hz), juce::Rectangle<float> (x + 3.0f, area.getBottom() - 15.0f, 60.0f, 14.0f),
                    juce::Justification::centredLeft);
    }

    juce::Path fill, outline;
    fill.startNewSubPath (area.getX(), area.getBottom());

    for (int i = 0; i < kPoints; ++i)
    {
        const float x = area.getX() + area.getWidth() * (float) i / (float) (kPoints - 1);
        const float y = area.getBottom() - area.getHeight() * (float) (delayMs[(size_t) i] / scale);
        fill.lineTo (x, y);
        if (i == 0) outline.startNewSubPath (x, y); else outline.lineTo (x, y);
    }

    fill.lineTo (area.getRight(), area.getBottom());
    fill.closeSubPath();

    g.setColour (accent.withAlpha (0.25f));
    g.fillPath (fill);
    g.setColour (accent);
    g.strokePath (outline, juce::PathStrokeType (1.5f));

    // Fase dobrada entre 0° (topo) e -360° (base): a cada volta completa a linha
    // desce até a base e recomeça no topo, formando a serra
    constexpr double twoPi = 6.28318530717958647692;
    juce::Path saw;
    int previousTurn = 0;

    for (int i = 0; i < kPoints; ++i)
    {
        const double value = phase[(size_t) i];
        const int turn = (int) std::ceil (value / twoPi);
        const double wrapped = value - turn * twoPi;                 // de 0 (inclusive) a -2π
        const float x = area.getX() + area.getWidth() * (float) i / (float) (kPoints - 1);
        const float y = area.getY() + area.getHeight() * (float) (-wrapped / twoPi);

        if (i == 0)
            saw.startNewSubPath (x, y);
        else if (turn != previousTurn)
        {
            saw.lineTo (x, area.getBottom());                          // fim do dente
            saw.startNewSubPath (x, area.getY());                      // próximo dente
            saw.lineTo (x, y);
        }
        else
            saw.lineTo (x, y);

        previousTurn = turn;
    }

    g.setColour (textColour.withAlpha (0.55f));
    g.strokePath (saw, juce::PathStrokeType (1.2f));

    // Centro atual (anda com o glide e o envelope)
    const float cx = xFor (juce::jlimit (20.0, 20000.0, center));
    g.setColour (textColour.withAlpha (0.7f));
    g.drawVerticalLine (juce::roundToInt (cx), area.getY(), area.getBottom());

    g.setColour (dimText);
    g.drawText (juce::String::fromUTF8 ("atraso (área, escala ") + juce::String (juce::roundToInt (scale))
                    + juce::String::fromUTF8 (" ms) · fase (serra, 0° a -360°): ") + juce::String (stages)
                    + juce::String::fromUTF8 (stages == 1 ? " dente" : " dentes"),
                juce::Rectangle<float> (area.getX() + 6.0f, area.getY() + 3.0f, 400.0f, 14.0f),
                juce::Justification::centredLeft);
    g.setColour (textColour);
    g.drawText (juce::String (peak, 1) + " ms",
                juce::Rectangle<float> (area.getRight() - 106.0f, area.getY() + 3.0f, 100.0f, 14.0f),
                juce::Justification::centredRight);
}

void PrismaEditor::resized()
{
    canvas.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kWidth));
}

void PrismaEditor::timerCallback()
{
    const bool midiMode = modeToggle->button->getToggleState();
    const bool subOn = subToggle->button->getToggleState();
    const bool optionB = subModeToggle->button->getToggleState();
    const bool envOn = envToggle->button->getToggleState();
    const bool retrigger = retriggerToggle->button->getToggleState();

    modeToggle->button->setButtonText (juce::String::fromUTF8 (midiMode ? "FONTE: MIDI" : "FONTE: ÁUDIO"));
    subToggle->button->setButtonText (subOn ? "LIGADO" : "DESLIGADO");
    subModeToggle->button->setButtonText (juce::String::fromUTF8 (optionB ? "Opção B" : "Opção A"));
    envToggle->button->setButtonText (envOn ? "LIGADO" : "DESLIGADO");
    retriggerToggle->button->setButtonText (retrigger ? "Legato: redispara" : "Legato: segue");

    // Controles sem efeito no estado atual ficam apagados (continuam funcionando)
    subFreqKnob->setAlpha (subOn ? 1.0f : 0.4f);
    subModeToggle->button->setAlpha (subOn ? 1.0f : 0.4f);
    envToggle->button->setAlpha (midiMode ? 1.0f : 0.4f);

    const float envAlpha = (envOn && midiMode) ? 1.0f : 0.4f;
    retriggerToggle->button->setAlpha (envAlpha);
    for (auto* knob : envKnobs)
        knob->setAlpha (envAlpha);

    const int note = plugin.noteNow.load (std::memory_order_relaxed);
    const float center = plugin.centerHzNow.load (std::memory_order_relaxed);
    const auto centerText = "centro " + hzText (center);

    juce::String text;
    if (! midiMode)
        text = juce::String::fromUTF8 ("Modo áudio · ") + centerText;
    else if (note < 0)
        text = juce::String::fromUTF8 ("Sem nota MIDI ainda · ") + centerText;
    else
        text = "Nota " + noteName (note) + " (" + juce::String (note) + ") · " + centerText;

    if (text != info)
    {
        info = text;
        canvas.repaint (0, 0, kWidth, kHeader);
    }

    // A curva só é redesenhada quando algo que ela mostra muda
    const auto p = plugin.currentParams();
    const auto signature = juce::String (center, 1) + "|" + juce::String (p.amount) + "|"
                         + juce::String (p.q, 3) + "|" + juce::String ((int) p.subMono) + "|"
                         + juce::String (p.subFreq, 0) + "|" + juce::String (plugin.getSampleRate(), 0);

    if (signature != curveSignature)
    {
        curveSignature = signature;
        canvas.repaint (curveArea);
    }
}

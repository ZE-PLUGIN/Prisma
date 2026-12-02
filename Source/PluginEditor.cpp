#include "PluginEditor.h"

#include <cmath>

namespace
{
    const juce::Colour background { 0xff15161b };
    const juce::Colour panel      { 0xff21232b };
    const juce::Colour accent     { 0xff7ad0ff };
    const juce::Colour textColour { 0xffe8e6e1 };
    const juce::Colour dimText    { 0xff8c8f99 };

    // Tamanho de desenho; a janela pode ir de 75% a 200% dele, sempre na mesma proporção
    constexpr int kWidth = 760, kHeight = 300, kHeader = 50;
    constexpr int kKnobWidth = 104, kKnobHeight = 120;

    const juce::Rectangle<int> dispersionPanel { 8, kHeader, 560, kHeight - kHeader - 8 };
    const juce::Rectangle<int> subPanel        { 576, kHeader, kWidth - 576 - 8, kHeight - kHeader - 8 };

    juce::String noteName (int note)
    {
        static const char* const names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (names[note % 12]) + juce::String (note / 12 - 1);   // 60 = C4
    }
}

PrismaEditor::PrismaEditor (PrismaProcessor& p)
    : AudioProcessorEditor (p), plugin (p)
{
    lookAndFeel.setColour (juce::Slider::rotarySliderFillColourId, accent);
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

    // Painel DISPERSÃO: fonte do pitch e os cinco knobs
    modeToggle = &addToggle ("midi", dispersionPanel.getX() + 12, kHeader + 36, 130);

    const int knobY = kHeader + 76;
    int x = dispersionPanel.getX() + 6;
    freqKnob   = &addKnob ("freq",   "Frequência", x, knobY);  x += kKnobWidth + 6;
    octaveKnob = &addKnob ("octave", "Oitava",     x, knobY);  x += kKnobWidth + 6;
    addKnob ("amount", "Amount", x, knobY);                    x += kKnobWidth + 6;
    addKnob ("q",      "Q",      x, knobY);                    x += kKnobWidth + 6;
    addKnob ("glide",  "Glide",  x, knobY);

    // Painel SUB MONO: liga/desliga, corte e opção A/B
    subToggle     = &addToggle ("submono", subPanel.getX() + 12, kHeader + 36, subPanel.getWidth() - 24);
    subFreqKnob   = &addKnob ("subfreq", "Corte", subPanel.getX() + 4, knobY);
    subModeToggle = &addToggle ("submode", subPanel.getRight() - 72, knobY + 46, 60);

    setResizable (true, true);
    setResizeLimits (kWidth * 3 / 4, kHeight * 3 / 4, kWidth * 2, kHeight * 2);
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio ((double) kWidth / (double) kHeight);

    setSize (kWidth, kHeight);
    timerCallback();
    startTimerHz (20);
}

PrismaEditor::~PrismaEditor()
{
    setLookAndFeel (nullptr);
}

PrismaEditor::Knob& PrismaEditor::addKnob (const char* id, const char* title, int x, int y)
{
    auto knob = std::make_unique<Knob>();

    knob->label = std::make_unique<juce::Label>();
    knob->label->setText (juce::String::fromUTF8 (title), juce::dontSendNotification);
    knob->label->setJustificationType (juce::Justification::centred);
    knob->label->setBounds (x, y, kKnobWidth, 18);
    canvas.addAndMakeVisible (*knob->label);

    knob->slider = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag,
                                                   juce::Slider::TextBoxBelow);
    knob->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, kKnobWidth, 18);
    knob->slider->setBounds (x, y + 18, kKnobWidth, kKnobHeight - 18);
    canvas.addAndMakeVisible (*knob->slider);
    knob->attachment = std::make_unique<State::SliderAttachment> (plugin.apvts, id, *knob->slider);

    knobs.push_back (std::move (knob));
    return *knobs.back();
}

PrismaEditor::Toggle& PrismaEditor::addToggle (const char* id, int x, int y, int width)
{
    auto toggle = std::make_unique<Toggle>();

    toggle->button = std::make_unique<juce::TextButton>();
    toggle->button->setClickingTogglesState (true);
    toggle->button->setBounds (x, y, width, 28);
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
                                       std::pair { subPanel, "SUB MONO" } })
    {
        g.setColour (panel);
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        g.setColour (accent);
        g.drawText (juce::String::fromUTF8 (title), area.withHeight (30), juce::Justification::centred);
    }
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

    modeToggle->button->setButtonText (juce::String::fromUTF8 (midiMode ? "FONTE: MIDI" : "FONTE: ÁUDIO"));
    subToggle->button->setButtonText (subOn ? "LIGADO" : "DESLIGADO");
    subModeToggle->button->setButtonText (juce::String::fromUTF8 (optionB ? "Opção B" : "Opção A"));

    // Controles sem efeito no estado atual ficam apagados (continuam funcionando)
    octaveKnob->slider->setAlpha (midiMode ? 1.0f : 0.4f);
    octaveKnob->label->setAlpha (midiMode ? 1.0f : 0.4f);
    subFreqKnob->slider->setAlpha (subOn ? 1.0f : 0.4f);
    subFreqKnob->label->setAlpha (subOn ? 1.0f : 0.4f);
    subModeToggle->button->setAlpha (subOn ? 1.0f : 0.4f);

    const int note = plugin.noteNow.load (std::memory_order_relaxed);
    const float center = plugin.centerHzNow.load (std::memory_order_relaxed);
    const auto centerText = "centro " + juce::String (juce::roundToInt (center)) + " Hz";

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
}

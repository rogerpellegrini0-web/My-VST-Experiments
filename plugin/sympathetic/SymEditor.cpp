#include "SymEditor.h"

namespace
{
    const juce::Colour kAccent { 0xff57b8a0 };   // teal
    const juce::Colour kClang  { 0xffb67cf2 };   // violet, like Filament's Strange knob
}

SymEditor::SymEditor (SymProcessor& p) : AudioProcessorEditor (p), processor (p)
{
    setLookAndFeel (&lnf);
    lnf.accent = kAccent;

    sections.push_back ({ "STRINGS", { menu ("key", "Key", SymProcessor::keyNames()),
                                       menu ("tuning", "Tuning", SymProcessor::tuningNames()),
                                       menu ("lowOctave", "Low Octave", SymProcessor::lowOctaveNames()),
                                       menu ("octaves", "Range", SymProcessor::octaveCountNames()),
                                       knob ("decay", "Decay"), knob ("damping", "Damping") }, {} });
    sections.push_back ({ "CHARACTER", { knob ("clang", "Clang"), knob ("detune", "Shimmer"), knob ("excite", "Excite") }, {} });
    sections.push_back ({ "BODY / OUTPUT", { knob ("bodyMix", "Body Mix"), knob ("bodySize", "Body Size"),
                                             menu ("layout", "Layout", SymProcessor::layoutNames()), knob ("width", "Width"),
                                             knob ("mix", "Mix"), knob ("output", "Output") }, {} });

    // the Clang knob is violet, like Filament's Strange knob
    auto* clang = sections[1].controls[0];
    clang->slider->getProperties().set ("accent", (int) kClang.getARGB());
    clang->label.setColour (juce::Label::textColourId, kClang);

    setSize (900, 420);
}

SymEditor::~SymEditor() { setLookAndFeel (nullptr); }

SymEditor::Control* SymEditor::knob (const char* id, const char* name)
{
    auto c = std::make_unique<Control>();
    c->slider = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
    c->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
    c->slider->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (*c->slider);
    c->sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, id, *c->slider);
    c->label.setText (name, juce::dontSendNotification);
    c->label.setJustificationType (juce::Justification::centred);
    c->label.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    addAndMakeVisible (c->label);
    controls.push_back (std::move (c));
    return controls.back().get();
}

SymEditor::Control* SymEditor::menu (const char* id, const char* name, const juce::StringArray& items)
{
    auto c = std::make_unique<Control>();
    c->combo = std::make_unique<juce::ComboBox>();
    c->combo->addItemList (items, 1);
    addAndMakeVisible (*c->combo);
    c->comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, id, *c->combo);
    c->label.setText (name, juce::dontSendNotification);
    c->label.setJustificationType (juce::Justification::centred);
    c->label.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    addAndMakeVisible (c->label);
    controls.push_back (std::move (c));
    return controls.back().get();
}

void SymEditor::paint (juce::Graphics& g)
{
    g.fillAll (fui::kBackground);
    g.setColour (fui::kText);
    g.setFont (juce::FontOptions (15.5f, juce::Font::bold));
    g.drawText ("ROBOTMAKERS", 20, 10, 300, 18, juce::Justification::centredLeft);
    g.setColour (kAccent);
    g.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    g.drawText ("FILAMENT SYMPATHETIC", 20, 26, 420, 30, juce::Justification::centredLeft);
    g.setColour (fui::kDim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("Sympathetic strings resonating with the input", 20, 58, getWidth() - 40, 18, juce::Justification::centredLeft);

    for (auto& s : sections)
    {
        g.setColour (fui::kPanel);
        g.fillRoundedRectangle (s.bounds.toFloat(), 8.0f);
        g.setColour (fui::kDim);
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText (s.title, s.bounds.getX() + 12, s.bounds.getY() + 6, 200, 16, juce::Justification::centredLeft);
    }
}

void SymEditor::resized()
{
    auto area = getLocalBounds().reduced (16, 0).withTrimmedTop (84).withTrimmedBottom (16);
    const int gap = 10;
    auto row1 = area.removeFromTop ((area.getHeight() - gap) / 2);
    area.removeFromTop (gap);
    auto row2 = area;

    sections[0].bounds = row1;
    const int cells2 = (int) (sections[1].controls.size() + sections[2].controls.size());
    sections[1].bounds = row2.removeFromLeft ((row2.getWidth() - gap) * (int) sections[1].controls.size() / cells2);
    row2.removeFromLeft (gap);
    sections[2].bounds = row2;

    for (auto& s : sections)
    {
        auto inner = s.bounds.reduced (8).withTrimmedTop (16);
        const int w = inner.getWidth() / (int) s.controls.size();
        for (auto* c : s.controls)
        {
            auto cell = inner.removeFromLeft (w);
            c->label.setBounds (cell.removeFromTop (18));
            if (c->slider != nullptr) c->slider->setBounds (cell.reduced (4, 0));
            if (c->combo != nullptr)  c->combo->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 10, 28).translated (0, -10));
        }
    }
}

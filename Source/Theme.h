#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace sp::theme
{
inline const juce::Colour bg0 { 0xff0e0e0f }, bg1 { 0xff1b1b1d }, bar { 0xff161617 }, panel { 0xff1a1a1c }, line { 0xff303033 },
                          text { 0xffeeeeef }, dim { 0xff8b8b92 }, silver { 0xffc6c6cc }, white { 0xffffffff }, graphite { 0xff262629 };

inline juce::Font font (float h, bool bold = false)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), h, bold ? juce::Font::bold : juce::Font::plain));
}

class SPLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SPLookAndFeel()
    {
        setColourScheme (getDarkColourScheme());
        setColour (juce::ComboBox::backgroundColourId, bar);   setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::textColourId, text);        setColour (juce::ComboBox::arrowColourId, silver);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1b1b1d));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a3a3e));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::Label::textColourId, text);
        setColour (juce::Slider::textBoxTextColourId, text);   setColour (juce::Slider::textBoxOutlineColourId, line);
        setColour (juce::TextButton::buttonColourId, bar);     setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3d3d42));
        setColour (juce::TextButton::textColourOffId, silver); setColour (juce::TextButton::textColourOnId, white);
        setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xff1b1b1d));
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return font ((float) juce::jmin (h, 40) * 0.42f); }
    juce::Font getLabelFont (juce::Label& l) override { return font (l.getFont().getHeight()); }
    juce::Font getComboBoxFont (juce::ComboBox& b) override { return font ((float) b.getHeight() * 0.45f); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        g.setColour (on ? juce::Colour (0xff3a3a3f) : (down ? graphite.brighter (0.1f) : (over ? graphite : bar)));
        g.fillRect (r);
        g.setColour (on ? silver : line);
        g.drawRect (r, 1.f);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        auto r = b.getLocalBounds().toFloat();
        const float h = juce::jmin (r.getHeight() * 0.6f, 20.f), w = h * 1.8f;
        auto sw = juce::Rectangle<float> (r.getX() + 2, r.getCentreY() - h * 0.5f, w, h);
        g.setColour (b.getToggleState() ? silver : graphite);  g.fillRoundedRectangle (sw, h * 0.5f);
        g.setColour (line);                                    g.drawRoundedRectangle (sw, h * 0.5f, 1.f);
        const float d = h - 6.f, x = b.getToggleState() ? sw.getRight() - d - 3 : sw.getX() + 3;
        g.setColour (b.getToggleState() ? bg0 : (over ? white : dim));  g.fillEllipse (x, sw.getCentreY() - d * 0.5f, d, d);
        g.setColour (text);  g.setFont (font (r.getHeight() * 0.5f));
        g.drawText (b.getButtonText(), r.withTrimmedLeft (w + 10), juce::Justification::centredLeft);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider&) override
    {
        const float cy = (float) y + (float) h * 0.5f;
        g.setColour (graphite);  g.fillRect ((float) x, cy - 1.5f, (float) w, 3.f);
        g.setColour (silver);    g.fillRect ((float) x, cy - 1.5f, pos - (float) x, 3.f);
        g.setColour (white);     g.fillEllipse (pos - 6.f, cy - 6.f, 12.f, 12.f);
    }
};
}

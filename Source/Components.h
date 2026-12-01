#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include "Theme.h"
#include "Scales.h"
#include "VocalEngine.h"

namespace sp
{
//==============================================================================
/** Rotary knob. The white progress arc and the pointer are BOTH computed from the same
    animated value (`shown`), so they always end at exactly the same angle – also mid-animation. */
class KnobComponent : public juce::Slider, private juce::Timer
{
public:
    explicit KnobComponent (const juce::String& t) : title (t)
    {
        setSliderStyle (juce::Slider::RotaryVerticalDrag);
        setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        setMouseDragSensitivity (260);
        setScrollWheelEnabled (true);
        valueLabel.setJustificationType (juce::Justification::centred);
        valueLabel.setEditable (false, true, false);
        valueLabel.setColour (juce::Label::textColourId, theme::text);
        valueLabel.setColour (juce::Label::backgroundWhenEditingColourId, theme::bar);
        valueLabel.onTextChange = [this] { setValue (getValueFromText (valueLabel.getText()), juce::sendNotificationSync); };
        addAndMakeVisible (valueLabel);
        startTimerHz (60);
    }

    void resized() override
    {
        const float h = (float) getHeight();
        pill = juce::Rectangle<float> ((float) getWidth() * 0.5f - h * 0.17f, h - h * 0.115f, h * 0.34f, h * 0.105f);
        valueLabel.setBounds (pill.toNearestInt());
        valueLabel.setFont (theme::font (pill.getHeight() * 0.58f));
    }

    void paint (juce::Graphics& g) override
    {
        const float H = (float) getHeight(), W = (float) getWidth();
        g.setColour (theme::text);  g.setFont (theme::font (H * 0.062f));
        g.drawText (title, juce::Rectangle<float> (0, 0, W, H * 0.11f), juce::Justification::centred);

        const float top = H * 0.15f, bottom = pill.getY() - H * 0.025f;
        const float dia = juce::jmin (W * 0.9f, bottom - top), R = dia * 0.5f;
        const float cx = W * 0.5f, cy = top + (bottom - top) * 0.5f, s = R / 100.f;
        const float arcR = R * 0.985f - 2.f * s, bodyR = R * 0.80f;
        const float a0 = -0.75f * juce::MathConstants<float>::pi, a1 = 0.75f * juce::MathConstants<float>::pi;
        const float angle = a0 + shown * (a1 - a0);                                  // <- single source of truth

        juce::Path track;  track.addCentredArc (cx, cy, arcR, arcR, 0.f, a0, a1, true);
        g.setColour (juce::Colour (0xff050505));  g.strokePath (track, juce::PathStrokeType (7.f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (theme::line);                g.strokePath (track, juce::PathStrokeType (1.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // body: dark brushed metal
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff434347), cx - bodyR * 0.45f, cy - bodyR * 0.6f,
                                                 juce::Colour (0xff09090a), cx + bodyR * 0.7f, cy + bodyR * 0.9f, true));
        g.fillEllipse (cx - bodyR, cy - bodyR, bodyR * 2, bodyR * 2);
        juce::Path pie;   // faint conic highlights
        pie.addPieSegment (cx - bodyR, cy - bodyR, bodyR * 2, bodyR * 2, -0.9f, -0.3f, 0.f);
        pie.addPieSegment (cx - bodyR, cy - bodyR, bodyR * 2, bodyR * 2, 2.25f, 2.85f, 0.f);
        g.setColour (juce::Colours::white.withAlpha (0.045f));  g.fillPath (pie);
        g.setColour (theme::silver.withAlpha (0.30f));          g.drawEllipse (cx - bodyR, cy - bodyR, bodyR * 2, bodyR * 2, 1.2f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));    g.drawEllipse (cx - bodyR * 0.94f, cy - bodyR * 0.94f, bodyR * 1.88f, bodyR * 1.88f, 1.f);

        // white progress arc – ends exactly at `angle`
        if (shown > 0.0005f)
        {
            juce::Path val;  val.addCentredArc (cx, cy, arcR, arcR, 0.f, a0, angle, true);
            g.setColour (theme::white);
            g.strokePath (val, juce::PathStrokeType (3.4f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        const float ex = cx + arcR * std::sin (angle), ey = cy - arcR * std::cos (angle);
        g.setColour (theme::white);  g.fillEllipse (ex - 2.6f * s, ey - 2.6f * s, 5.2f * s, 5.2f * s);

        // pointer – same angle
        const float r1 = bodyR * 0.40f, r2 = bodyR * 0.90f;
        g.drawLine (cx + r1 * std::sin (angle), cy - r1 * std::cos (angle), cx + r2 * std::sin (angle), cy - r2 * std::cos (angle), 3.6f * s);

        g.setColour (theme::bar);  g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
        g.setColour (isMouseButtonDown() ? theme::silver : theme::line);  g.drawRoundedRectangle (pill, pill.getHeight() * 0.5f, 1.f);
    }

private:
    void timerCallback() override
    {
        const float target = (float) valueToProportionOfLength (getValue());
        const double now = juce::Time::getMillisecondCounterHiRes();
        const float dt = (float) juce::jlimit (0.0, 0.1, (now - lastMs) * 0.001);  lastMs = now;
        if (! init) { shown = target; init = true; repaint(); }
        else if (std::abs (target - shown) > 0.0004f) { shown += (target - shown) * (1.f - std::exp (-dt / 0.055f)); repaint(); }
        else if (shown != target) { shown = target; repaint(); }
        if (! valueLabel.isBeingEdited()) valueLabel.setText (getTextFromValue (getValue()), juce::dontSendNotification);
    }

    juce::String title;
    juce::Label valueLabel;
    juce::Rectangle<float> pill;
    float shown = 0.f;  bool init = false;  double lastMs = 0;
};

//==============================================================================
class IconButton : public juce::Button
{
public:
    enum Kind { Prev, Next, Power, Bars, Menu };
    IconButton (Kind k, bool toggles = false) : juce::Button ("icon"), kind (k) { setClickingTogglesState (toggles); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat();
        const bool on = getToggleState();
        const auto col = (kind == Power || kind == Bars || kind == Menu) ? (on ? theme::white : (over ? theme::text : theme::dim))
                                                                         : (down ? theme::white : (over ? theme::text : theme::silver));
        if (kind == Prev || kind == Next) { g.setColour (theme::bar); g.fillRect (r.reduced (1)); g.setColour (theme::line); g.drawRect (r.reduced (1), 1.f); }
        const float u = juce::jmin (r.getWidth(), r.getHeight()), cx = r.getCentreX(), cy = r.getCentreY();
        g.setColour (col);
        const juce::PathStrokeType st (u * 0.07f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        juce::Path p;
        switch (kind)
        {
            case Prev: p.startNewSubPath (cx + u * 0.08f, cy - u * 0.2f); p.lineTo (cx - u * 0.1f, cy); p.lineTo (cx + u * 0.08f, cy + u * 0.2f); g.strokePath (p, st); break;
            case Next: p.startNewSubPath (cx - u * 0.08f, cy - u * 0.2f); p.lineTo (cx + u * 0.1f, cy); p.lineTo (cx - u * 0.08f, cy + u * 0.2f); g.strokePath (p, st); break;
            case Power:
                p.addCentredArc (cx, cy + u * 0.02f, u * 0.27f, u * 0.27f, 0.f, 0.55f, juce::MathConstants<float>::twoPi - 0.55f, true);
                p.startNewSubPath (cx, cy - u * 0.34f); p.lineTo (cx, cy - u * 0.06f); g.strokePath (p, st); break;
            case Bars:
            { const float hs[5] = { 0.30f, 0.52f, 0.78f, 0.40f, 0.60f };
              for (int i = 0; i < 5; ++i) { const float x = cx + (i - 2) * u * 0.14f; g.drawLine (x, cy + u * 0.3f, x, cy + u * 0.3f - u * hs[i], u * 0.07f); } break; }
            case Menu: for (int i = -1; i <= 1; ++i) g.drawLine (cx - u * 0.25f, cy + i * u * 0.2f, cx + u * 0.25f, cy + i * u * 0.2f, u * 0.07f); break;
        }
    }
private:
    Kind kind;
};

class PresetButton : public juce::Button
{
public:
    PresetButton() : juce::Button ("preset") {}
    void setLabel (const juce::String& s) { if (s != label) { label = s; repaint(); } }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (1);
        g.setColour (over ? theme::graphite : theme::bar);  g.fillRect (r);
        g.setColour (theme::line);                          g.drawRect (r, 1.f);
        g.setColour (theme::text);  g.setFont (theme::font (r.getHeight() * 0.45f));
        g.drawText (label, r.withTrimmedLeft (r.getHeight() * 0.4f).withTrimmedRight (r.getHeight()), juce::Justification::centredLeft, true);
        const float cx = r.getRight() - r.getHeight() * 0.55f, cy = r.getCentreY(), u = r.getHeight() * 0.13f;
        juce::Path p; p.startNewSubPath (cx - u, cy - u * 0.5f); p.lineTo (cx, cy + u * 0.6f); p.lineTo (cx + u, cy - u * 0.5f);
        g.setColour (theme::silver);  g.strokePath (p, juce::PathStrokeType (1.6f));
    }
private:
    juce::String label;
};

//==============================================================================
/** Real-time keyboard: scale/disabled notes, raw input pitch, corrected pitch and target note. */
class PianoComponent : public juce::Component
{
public:
    static constexpr int kFirst = 36, kCount = 48;    // C2 .. B5

    void setMask (uint16_t m) { mask = m; }
    void setPitch (float in, float out, float tgt, bool v) { inM = in; outM = out; tgtM = tgt; voiced = v; }
    void tick (float dt)
    {
        const float k = 1.f - std::exp (-dt * 16.f);
        if (voiced)
        {
            if (alpha < 0.02f) { dIn = inM; dOut = outM; dTgt = tgtM; }
            dIn += (inM - dIn) * k;  dOut += (outM - dOut) * k;  dTgt += (tgtM - dTgt) * k;
        }
        alpha += ((voiced ? 1.f : 0.f) - alpha) * (1.f - std::exp (-dt * 9.f));
        repaint();
    }

    void resized() override { layoutKeys(); }
    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        const float H = b.getHeight(), kw = whiteW;
        g.fillAll (juce::Colour (0xff070708));
        const int inKey = (int) std::lround (dIn), outKey = (int) std::lround (dOut), tgtKey = (int) std::lround (dTgt);

        for (int n = kFirst; n < kFirst + kCount; ++n)          // white keys
        {
            if (isBlack (n)) continue;
            const float x = cx[(size_t) (n - kFirst)] - kw * 0.5f;
            const bool en = mask & (1u << (n % 12));
            auto top = en ? juce::Colour (0xffe4e4e8) : juce::Colour (0xff3c3c40), bot = en ? juce::Colour (0xffbcbcc2) : juce::Colour (0xff2a2a2d);
            if (n == inKey)  { top = top.interpolatedWith (juce::Colour (0xff8a8a92), alpha * 0.85f); bot = bot.interpolatedWith (juce::Colour (0xff6c6c74), alpha * 0.85f); }
            if (n == outKey) { top = top.interpolatedWith (juce::Colours::white, alpha); bot = bot.interpolatedWith (juce::Colour (0xfff2f2f4), alpha); }
            g.setGradientFill (juce::ColourGradient (top, 0, 0, bot, 0, H, false));
            g.fillRect (x + 0.5f, 0.f, kw - 1.f, H);
            if (n % 12 == 0) { g.setColour (en ? juce::Colour (0xff55555a) : juce::Colour (0xff6a6a70)); g.setFont (theme::font (juce::jmin (kw * 0.3f, H * 0.12f)));
                               g.drawText (noteName (n), juce::Rectangle<float> (x, H - H * 0.17f, kw, H * 0.15f), juce::Justification::centred); }
            if (n == tgtKey && alpha > 0.05f) { g.setColour (juce::Colours::black.withAlpha (alpha * 0.85f)); g.fillEllipse (cx[(size_t) (n - kFirst)] - kw * 0.09f, H * 0.80f - kw * 0.09f, kw * 0.18f, kw * 0.18f); }
        }
        for (int n = kFirst; n < kFirst + kCount; ++n)          // black keys (rounded lower corners)
        {
            if (! isBlack (n)) continue;
            const bool en = mask & (1u << (n % 12));
            const float bw = kw * 0.62f, bh = H * 0.62f, x = cx[(size_t) (n - kFirst)] - bw * 0.5f;
            auto top = en ? juce::Colour (0xff2c2c30) : juce::Colour (0xff111113), bot = en ? juce::Colour (0xff0b0b0c) : juce::Colour (0xff050506);
            if (n == inKey)  { top = top.interpolatedWith (juce::Colour (0xff77777f), alpha * 0.9f);  bot = bot.interpolatedWith (juce::Colour (0xff55555c), alpha * 0.9f); }
            if (n == outKey) { top = top.interpolatedWith (juce::Colour (0xfff4f4f6), alpha);          bot = bot.interpolatedWith (juce::Colour (0xffcfcfd4), alpha); }
            g.setGradientFill (juce::ColourGradient (top, 0, 0, bot, 0, bh, false));
            g.fillRoundedRectangle (x, -8.f, bw, bh + 8.f, kw * 0.12f);
            g.setColour (juce::Colours::black);  g.drawRoundedRectangle (x, -8.f, bw, bh + 8.f, kw * 0.12f, 1.f);
            if (n == tgtKey && alpha > 0.05f) { g.setColour (juce::Colours::white.withAlpha (alpha * 0.9f)); g.fillEllipse (cx[(size_t) (n - kFirst)] - kw * 0.07f, bh - kw * 0.2f, kw * 0.14f, kw * 0.14f); }
        }
        if (alpha > 0.03f)                                      // continuous pitch tracks
        {
            const float xi = xFor (dIn), xo = xFor (dOut);
            g.setColour (juce::Colour (0xffa0a0a8).withAlpha (alpha * 0.9f));  g.drawLine (xi, 0, xi, H, 1.5f);
            g.setColour (juce::Colours::white.withAlpha (alpha * 0.25f));      g.drawLine (xo, 0, xo, H, 6.f);
            g.setColour (juce::Colours::white.withAlpha (alpha));              g.drawLine (xo, 0, xo, H, 2.f);
            juce::Path tri; tri.addTriangle (xo - 5, 0, xo + 5, 0, xo, 7);  g.fillPath (tri);
        }
    }

private:
    static bool isBlack (int n) { const int p = n % 12; return p == 1 || p == 3 || p == 6 || p == 8 || p == 10; }
    void layoutKeys()
    {
        int nw = 0; for (int n = kFirst; n < kFirst + kCount; ++n) if (! isBlack (n)) ++nw;
        whiteW = (float) getWidth() / (float) nw;
        int wi = 0;
        for (int n = kFirst; n < kFirst + kCount; ++n)
        {
            if (! isBlack (n)) { cx[(size_t) (n - kFirst)] = ((float) wi + 0.5f) * whiteW; ++wi; continue; }
            static const float off[12] = { 0, -0.10f, 0, 0.10f, 0, 0, -0.12f, 0, 0, 0, 0.12f, 0 };
            cx[(size_t) (n - kFirst)] = ((float) wi + off[n % 12]) * whiteW;
        }
    }
    float xFor (float m) const
    {
        m = juce::jlimit ((float) kFirst, (float) (kFirst + kCount - 1) - 0.001f, m);
        const int n = (int) std::floor (m);  const float f = m - (float) n;
        return cx[(size_t) (n - kFirst)] + f * (cx[(size_t) (n + 1 - kFirst)] - cx[(size_t) (n - kFirst)]);
    }
    std::array<float, kCount> cx {};  float whiteW = 10.f;
    uint16_t mask = 0xFFF;  float inM = 60, outM = 60, tgtM = 60, dIn = 60, dOut = 60, dTgt = 60, alpha = 0;  bool voiced = false;
};

//==============================================================================
class PitchGraph : public juce::Component
{
public:
    void setMask (uint16_t m) { mask = m; }
    void push (const VizFrame& f, double hopSec)
    {
        last = f;
        acc += hopSec;
        if (acc < kStep) return;
        acc = acc > 0.1 ? 0 : acc - kStep;
        ring[head] = { f.inMidi, f.outMidi, f.voiced };  head = (head + 1) % ring.size();  count = juce::jmin (count + 1, ring.size());
    }
    void tick (float)
    {
        if (last.voiced) { const float d = last.outMidi - centre; centre += d * (std::abs (d) > 6.f ? 0.10f : 0.006f); }
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (theme::panel);  g.fillRect (b);
        g.setColour (theme::line);   g.drawRect (b, 1.f);
        const float lab = b.getHeight() * 0.13f * 1.6f, w = b.getWidth() - lab, H = b.getHeight(), range = 18.f;
        auto yOf = [&] (float m) { return H * (0.5f - (m - centre) / range); };

        g.setFont (theme::font (juce::jmin (H * 0.06f, 12.f)));
        for (int n = (int) std::floor (centre - range * 0.5f) - 1; n <= (int) std::ceil (centre + range * 0.5f) + 1; ++n)
        {
            const float y = yOf ((float) n);  if (y < 0 || y > H) continue;
            const bool en = mask & (1u << (((n % 12) + 12) % 12));
            g.setColour (en ? theme::silver.withAlpha (0.28f) : theme::line.withAlpha (0.55f));
            g.drawHorizontalLine ((int) y, lab, b.getRight());
            g.setColour (en ? theme::silver : theme::dim.withAlpha (0.5f));
            g.drawText (noteName (n), juce::Rectangle<float> (4, y - 8, lab - 8, 16), juce::Justification::centredLeft);
        }
        auto strokeLine = [&] (bool corrected, juce::Colour c, float thick)
        {
            juce::Path p;  bool pen = false;
            for (size_t i = 0; i < count; ++i)
            {
                const auto& pt = ring[(head + ring.size() - count + i) % ring.size()];
                const float x = lab + w * (1.f - (float) (count - 1 - i) / (float) (ring.size() - 1));
                if (! pt.v) { pen = false; continue; }
                const float y = yOf (corrected ? pt.out : pt.in);
                if (! pen) { p.startNewSubPath (x, y); pen = true; } else p.lineTo (x, y);
            }
            g.setColour (c);  g.strokePath (p, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        g.saveState();  g.reduceClipRegion (juce::Rectangle<int> ((int) lab, 0, (int) w, (int) H));
        strokeLine (false, juce::Colour (0xff8d8d95), 1.5f);
        strokeLine (true, theme::white, 2.2f);
        g.restoreState();

        g.setFont (theme::font (juce::jmin (H * 0.075f, 14.f)));  g.setColour (theme::text);
        juce::String s = "—";
        if (last.voiced)
        {
            const float dIn = (last.inMidi - last.targetMidi) * 100.f, dOut = (last.outMidi - last.targetMidi) * 100.f;
            s = noteName ((int) std::lround (last.targetMidi)) + "   in " + juce::String (dIn, 0) + " ct  →  out " + juce::String (dOut, 0) + " ct";
        }
        g.drawText (s, b.reduced (10, 6).removeFromTop (20), juce::Justification::topRight);
        g.setColour (theme::dim);  g.drawText ("Input", b.reduced (10, 6).withTrimmedLeft (lab).removeFromTop (20), juce::Justification::topLeft);
        g.setColour (theme::white); g.drawText ("Corrected", b.reduced (10, 6).withTrimmedLeft (lab + 60).removeFromTop (20), juce::Justification::topLeft);
    }

private:
    struct Pt { float in, out; bool v; };
    static constexpr double kStep = 0.008;
    std::array<Pt, 900> ring {};  size_t head = 0, count = 0;  double acc = 0;
    VizFrame last;  float centre = 60.f;  uint16_t mask = 0xFFF;
};
} // namespace sp

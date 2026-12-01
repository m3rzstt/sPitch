#include "PluginEditor.h"
#include <map>

using namespace sp;

SPitchEditor::SPitchEditor (SPitchProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      pitchAtt (p.apvts, ids::pitchCorrection, pitchKnob), retuneAtt (p.apvts, ids::retuneSpeed, retuneKnob), humAtt (p.apvts, ids::humanize, humKnob),
      powerAtt (*p.apvts.getParameter (ids::bypass), [this] (float v) { powerBtn.setToggleState (v < 0.5f, juce::dontSendNotification); }),
      keyPanel (p), advPanel (p)
{
    setLookAndFeel (&laf);
    for (auto* k : { &pitchKnob, &retuneKnob, &humKnob })
    {
        auto* prm = proc.apvts.getParameter (k == &pitchKnob ? ids::pitchCorrection : k == &retuneKnob ? ids::retuneSpeed : ids::humanize);
        k->setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
        addAndMakeVisible (*k);
    }
    powerAtt.sendInitialUpdate();
    powerBtn.onClick = [this] { powerAtt.setValueAsCompleteGesture (powerBtn.getToggleState() ? 1.f : 0.f); };   // on -> bypass
    presetBtn.onClick = [this] { showPresetMenu(); };
    prevBtn.onClick = [this] { proc.presets.step (-1); };
    nextBtn.onClick = [this] { proc.presets.step (+1); };
    keyBtn.setClickingTogglesState (true);
    keyBtn.onClick = [this] { showPanel (keyBtn.getToggleState() ? static_cast<juce::Component*> (&keyPanel) : nullptr); };
    menuBtn.onClick = [this] { showPanel (menuBtn.getToggleState() ? static_cast<juce::Component*> (&advPanel) : nullptr); };
    vizBtn.onClick = [this] { setGraphOpen (vizBtn.getToggleState()); };
    vizBtn.setToggleState (proc.apvts.state.getProperty ("graphOpen", false), juce::dontSendNotification);

    for (auto* c : std::initializer_list<juce::Component*> { &presetBtn, &prevBtn, &nextBtn, &keyBtn, &powerBtn, &vizBtn, &menuBtn, &piano, &graph, &keyPanel, &advPanel })
        addAndMakeVisible (*c);
    keyPanel.setVisible (false);  advPanel.setVisible (false);
    graph.setVisible (false);

    constrainer.setMinimumSize (640, 360);  constrainer.setMaximumSize (2400, 1500);
    setConstrainer (&constrainer);
    setResizable (true, true);
    graphOpen = vizBtn.getToggleState();
    graph.setVisible (graphOpen);
    applyAspect();
    setSize (1000, (int) designHeight());
    startTimerHz (60);
}

SPitchEditor::~SPitchEditor() { stopTimer(); setLookAndFeel (nullptr); }

void SPitchEditor::applyAspect()
{
    constrainer.setFixedAspectRatio (1000.0 / (double) designHeight());
}

void SPitchEditor::setGraphOpen (bool open)
{
    graphOpen = open;
    proc.apvts.state.setProperty ("graphOpen", open, nullptr);
    graph.setVisible (open);
    applyAspect();
    setSize (getWidth(), juce::roundToInt ((float) getWidth() * designHeight() / 1000.f));
}

void SPitchEditor::showPanel (juce::Component* which)
{
    keyPanel.setVisible (which == &keyPanel);  advPanel.setVisible (which == &advPanel);
    keyBtn.setToggleState (which == &keyPanel, juce::dontSendNotification);
    menuBtn.setToggleState (which == &advPanel, juce::dontSendNotification);
    if (which != nullptr) which->toFront (false);
}

void SPitchEditor::showPresetMenu()
{
    auto& pm = proc.presets;
    pm.rescan();
    const auto& items = pm.items();
    std::map<juce::String, juce::PopupMenu> folders;
    const int cur = pm.currentIndex();
    for (size_t i = 0; i < items.size(); ++i)
        if (! items[i].factory && items[i].folder.isNotEmpty())
            folders[items[i].folder].addItem (1000 + (int) i, items[i].name, true, (int) i == cur);
    juce::PopupMenu top;
    top.addSectionHeader ("Factory");
    for (size_t i = 0; i < items.size(); ++i) if (items[i].factory) top.addItem (1000 + (int) i, items[i].name, true, (int) i == cur);
    bool anyUser = false;
    for (auto& it : items) anyUser |= ! it.factory;
    if (anyUser) top.addSectionHeader ("User");
    for (size_t i = 0; i < items.size(); ++i) if (! items[i].factory && items[i].folder.isEmpty()) top.addItem (1000 + (int) i, items[i].name, true, (int) i == cur);
    for (auto& f : folders) top.addSubMenu (f.first, f.second);
    top.addSeparator();
    top.addItem (1, "Save preset…");
    top.addItem (2, "Rename current…", cur >= 0 && ! items[(size_t) cur].factory);
    top.addItem (3, "Delete current", cur >= 0 && ! items[(size_t) cur].factory);
    top.addItem (4, "Import preset file…");
    top.addItem (5, "Show presets folder");

    top.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetBtn), [this, cur] (int r)
    {
        auto& pm2 = proc.presets;
        if (r >= 1000) { pm2.load (r - 1000); return; }
        if (r == 1) askText (this, "Save preset", { "Name", "Folder (optional)" }, { pm2.getCurrentName(), "" },
                             [this] (juce::StringArray v) { proc.presets.saveAs (v[0], v[1]); });
        else if (r == 2 && cur >= 0) askText (this, "Rename preset", { "New name" }, { pm2.getCurrentName() },
                                              [this, cur] (juce::StringArray v) { proc.presets.rename (cur, v[0]); });
        else if (r == 3 && cur >= 0) { pm2.remove (cur); pm2.setCurrentName ("Default Preset"); }
        else if (r == 4)
        {
            chooser = std::make_unique<juce::FileChooser> ("Import preset", juce::File(), "*.spreset");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) proc.presets.importFile (fc.getResult()); });
        }
        else if (r == 5) PresetManager::userDirectory().revealToUser();
    });
}

void SPitchEditor::timerCallback()
{
    sp::VizFrame f;  bool got = false;
    const double hs = proc.engine.hopSeconds();
    while (proc.engine.popFrame (f)) { graph.push (f, hs); got = true; last = f; }
    idleTicks = got ? 0 : idleTicks + 1;
    const uint16_t mask = proc.getEffectiveMask();
    piano.setMask (mask);  graph.setMask (mask);
    piano.setPitch (last.inMidi, last.outMidi, last.targetMidi, last.voiced && idleTicks < 12);
    if (idleTicks == 12) { last.voiced = false; graph.push (last, 1.0); }
    piano.tick (1.f / 60.f);
    if (graphOpen) graph.tick (1.f / 60.f);
    presetBtn.setLabel (proc.presets.getCurrentName());
}

void SPitchEditor::paint (juce::Graphics& g)
{
    const float s = (float) getWidth() / 1000.f;
    g.setGradientFill (juce::ColourGradient (theme::bg1, 0, 0, theme::bg0, 0, (float) getHeight(), false));
    g.fillAll();
    // faint brushed-metal diagonals
    for (int i = 0; i < 3; ++i)
    {
        juce::Path p;  const float x = (float) getWidth() * (0.25f + 0.28f * i), w = 90.f * s * (1 + i);
        p.addQuadrilateral (x, (float) getHeight(), x + w, (float) getHeight(), x + w + (float) getHeight() * 0.6f, 0, x + (float) getHeight() * 0.6f, 0);
        g.setColour (juce::Colours::white.withAlpha (0.012f + 0.006f * i));  g.fillPath (p);
    }
    g.setColour (theme::bar);  g.fillRect (topBar);
    g.setColour (theme::line); g.drawHorizontalLine (topBar.getBottom() - 1, 0.f, (float) getWidth());

    // logo: two interlocking swooshes
    const float lx = 20.f * s, ly = (float) topBar.getCentreY(), u = 46.f * s;
    for (int k = 0; k < 2; ++k)
    {
        juce::Path p;  const float oy = (k == 0 ? -0.17f : 0.12f) * u;
        p.startNewSubPath (lx, ly + oy);
        p.cubicTo (lx + u * 0.35f, ly + oy - u * 0.38f, lx + u * 0.6f, ly + oy + u * 0.30f, lx + u * 1.05f, ly + oy - u * 0.12f);
        g.setGradientFill (juce::ColourGradient (theme::silver, lx, ly, theme::white, lx + u, ly, false));
        g.strokePath (p, juce::PathStrokeType (u * 0.17f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (theme::white);  g.setFont (theme::font (33.f * s));
    g.drawText ("sPitch", juce::Rectangle<float> (78.f * s, 0, 140.f * s, (float) topBar.getHeight()), juce::Justification::centredLeft);
    g.setColour (theme::line);   g.drawVerticalLine ((int) (214 * s), topBar.getY() + 22 * s, topBar.getBottom() - 22 * s);

    // knob column separators
    const int cw = knobArea.getWidth() / 3;
    for (int i = 1; i < 3; ++i) g.drawVerticalLine (knobArea.getX() + cw * i, (float) knobArea.getY() + 26 * s, (float) knobArea.getBottom() - 26 * s);
    g.setColour (theme::line);  g.drawRect (getLocalBounds(), 1);
}

void SPitchEditor::resized()
{
    const float s = (float) getWidth() / 1000.f;
    auto r = getLocalBounds();
    topBar = r.removeFromTop (juce::roundToInt (64 * s));
    pianoArea = r.removeFromBottom (juce::roundToInt (118 * s)).reduced (juce::roundToInt (16 * s), 0).withTrimmedBottom (juce::roundToInt (16 * s));
    overlayArea = r;
    if (graphOpen) graphArea = r.removeFromBottom (juce::roundToInt (180 * s)).reduced (juce::roundToInt (16 * s), juce::roundToInt (6 * s));
    knobArea = r;

    const int cy = topBar.getY(), h = topBar.getHeight();
    auto place = [&] (juce::Component& c, float x, float w, float hh) { c.setBounds (juce::roundToInt (x * s), cy + (h - juce::roundToInt (hh * s)) / 2, juce::roundToInt (w * s), juce::roundToInt (hh * s)); };
    place (presetBtn, 232, 200, 40);  place (prevBtn, 444, 38, 40);  place (nextBtn, 490, 38, 40);  place (keyBtn, 546, 132, 40);
    place (powerBtn, 1000 - 190, 44, 44);  place (vizBtn, 1000 - 132, 44, 44);  place (menuBtn, 1000 - 74, 44, 44);

    const int cw = knobArea.getWidth() / 3;
    pitchKnob.setBounds (knobArea.getX() + cw * 0, knobArea.getY(), cw, knobArea.getHeight());
    retuneKnob.setBounds (knobArea.getX() + cw * 1, knobArea.getY(), cw, knobArea.getHeight());
    humKnob.setBounds (knobArea.getX() + cw * 2, knobArea.getY(), cw, knobArea.getHeight());
    for (auto* k : { &pitchKnob, &retuneKnob, &humKnob }) k->setBounds (k->getBounds().reduced (juce::roundToInt (22 * s), juce::roundToInt (14 * s)));

    piano.setBounds (pianoArea);
    graph.setBounds (graphArea);
    keyPanel.setBounds (overlayArea);  advPanel.setBounds (overlayArea);
}

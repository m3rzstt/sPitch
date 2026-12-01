#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace sp;

SPitchProcessor::SPitchProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout()),
      presets (*this, apvts)
{
    auto raw = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    pPitch = raw (ids::pitchCorrection); pRetune = raw (ids::retuneSpeed); pHuman = raw (ids::humanize); pDetune = raw (ids::detune);
    pIn = raw (ids::inputGain); pOut = raw (ids::outputGain); pMix = raw (ids::mix); pBypass = raw (ids::bypass);
    pKey = raw (ids::key); pScale = raw (ids::scale); pAutoKey = raw (ids::autoKey); pMidi = raw (ids::midiControl);
    pFormant = raw (ids::formant); pFlex = raw (ids::flex); pTrans = raw (ids::transition); pVib = raw (ids::vibrato);
    pA4 = raw (ids::refA4); pQuality = raw (ids::quality); pMonitor = raw (ids::monitor);
    for (int i = 0; i < 12; ++i) pCustom[(size_t) i] = raw (ids::custom (i).toRawUTF8());
}

bool SPitchProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& o = l.getMainOutputChannelSet();
    return (o == juce::AudioChannelSet::mono() || o == juce::AudioChannelSet::stereo()) && o == l.getMainInputChannelSet();
}

void SPitchProcessor::prepareToPlay (double sr, int)
{
    engine.prepare (sr, juce::jmax (1, getTotalNumInputChannels()));
    for (auto& r : rawRing) r.assign (kRing, 0.f);
    rawPos = 0;
    inGain.reset (sr, 0.02);  outGain.reset (sr, 0.02);  mixS.reset (sr, 0.02);  bypassS.reset (sr, 0.01);
    inGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pIn->load()));
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pOut->load()));
    mixS.setCurrentAndTargetValue (pMix->load() * 0.01f);
    bypassS.setCurrentAndTargetValue (pBypass->load() > 0.5f ? 1.f : 0.f);
    setLatencySamples (engine.latency());
    prepared = true;
}

uint16_t SPitchProcessor::getBaseMask() const
{
    const int scale = juce::roundToInt (pScale->load());
    if (scale == kScaleCustom)
    {
        uint16_t m = 0;
        for (int i = 0; i < 12; ++i) if (pCustom[(size_t) i]->load() > 0.5f) m = (uint16_t) (m | (1u << i));
        return m;
    }
    return scaleMask (juce::roundToInt (pKey->load()), scale);
}

uint16_t SPitchProcessor::getEffectiveMask() const
{
    uint16_t m = getBaseMask();
    if (pAutoKey->load() > 0.5f && engine.autoKeyValid()) m = scaleMask (engine.autoKeyRoot(), engine.autoKeyMinor() ? 1 : 0);
    const uint16_t h = heldMask.load();
    if (pMidi->load() > 0.5f && h != 0) m = h;
    return m;
}

void SPitchProcessor::handleMidi (juce::MidiBuffer& midi)
{
    bool changed = false;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn())       { held[(size_t) m.getNoteNumber()] = true;  changed = true; }
        else if (m.isNoteOff()) { held[(size_t) m.getNoteNumber()] = false; changed = true; }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) { held.fill (false); changed = true; }
    }
    if (! changed) return;
    uint16_t mask = 0;
    for (size_t n = 0; n < 128; ++n) if (held[n]) mask = (uint16_t) (mask | (1u << (n % 12)));
    heldMask.store (mask);
}

void SPitchProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear (c, 0, total);
    handleMidi (midi);
    if (! prepared) return;

    const int nCh = juce::jmin (engine.numChannels(), buffer.getNumChannels(), 2);
    if (nCh < engine.numChannels()) return;

    const int q = pMonitor->load() > 0.5f ? 0 : juce::jlimit (0, 2, juce::roundToInt (pQuality->load()));
    if (q != engine.getMode()) { engine.setMode (q); triggerAsyncUpdate(); }

    sp::EngineParams ep;
    ep.strength = pPitch->load() * 0.01f;  ep.retuneMs = pRetune->load();  ep.humanize = pHuman->load() * 0.01f;
    ep.flex = pFlex->load() * 0.01f;       ep.transition = pTrans->load() * 0.01f;  ep.vibrato = pVib->load() * 0.01f;
    ep.formant = pFormant->load() * 0.01f; ep.detuneCents = pDetune->load();        ep.a4 = pA4->load();
    ep.mask = getEffectiveMask();
    engine.setParams (ep);

    inGain.setTargetValue (juce::Decibels::decibelsToGain (pIn->load()));
    outGain.setTargetValue (juce::Decibels::decibelsToGain (pOut->load()));
    mixS.setTargetValue (pMix->load() * 0.01f);
    bypassS.setTargetValue (pBypass->load() > 0.5f ? 1.f : 0.f);

    const size_t rmask = kRing - 1;
    for (int done = 0; done < total; done += kChunk)
    {
        const int m = juce::jmin (kChunk, total - done);
        for (int i = 0; i < m; ++i) { gIn[(size_t) i] = inGain.getNextValue(); gOut[(size_t) i] = outGain.getNextValue();
                                      gMix[(size_t) i] = mixS.getNextValue();  gByp[(size_t) i] = bypassS.getNextValue(); }

        const float* ip[2] = { nullptr, nullptr }; float* wp[2] = { nullptr, nullptr }; float* dp[2] = { nullptr, nullptr };
        for (int c = 0; c < nCh; ++c)
        {
            const float* src = buffer.getReadPointer (c) + done;
            auto& ring = rawRing[(size_t) c];
            for (int i = 0; i < m; ++i) { ring[(rawPos + (size_t) i) & rmask] = src[i]; inS[(size_t) c][(size_t) i] = src[i] * gIn[(size_t) i]; }
            ip[c] = inS[(size_t) c].data(); wp[c] = wetS[(size_t) c].data(); dp[c] = dryS[(size_t) c].data();
        }
        engine.process (ip, wp, dp, m);

        const size_t L = (size_t) engine.latency();
        for (int c = 0; c < nCh; ++c)
        {
            float* dst = buffer.getWritePointer (c) + done;
            const auto& ring = rawRing[(size_t) c];
            for (int i = 0; i < m; ++i)
            {
                const float mx = gMix[(size_t) i];
                const float proc = (mx * wetS[(size_t) c][(size_t) i] + (1.f - mx) * dryS[(size_t) c][(size_t) i]) * gOut[(size_t) i];
                const float raw = ring[(rawPos + (size_t) i + kRing - L) & rmask];
                dst[i] = proc + gByp[(size_t) i] * (raw - proc);
            }
        }
        rawPos = (rawPos + (size_t) m) & rmask;
    }
}

juce::AudioProcessorEditor* SPitchProcessor::createEditor() { return new SPitchEditor (*this); }

void SPitchProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    apvts.state.setProperty ("preset", presets.getCurrentName(), nullptr);
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}

void SPitchProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            presets.setCurrentName (apvts.state.getProperty ("preset", "Default Preset").toString());
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SPitchProcessor(); }

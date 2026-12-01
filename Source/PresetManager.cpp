#include "PresetManager.h"
#include "Parameters.h"

namespace sp
{
namespace
{
struct Factory { const char* name; float pc, retune, human, flex, trans, vib, formant; };
const Factory kFactory[] = {
    { "Default Preset",      100,  20, 30,  0,  0,  50, 100 },
    { "Natural Vocal",        80, 120, 70, 35, 60,  80, 100 },
    { "Gentle Correction",    60, 180, 80, 40, 70,  90, 100 },
    { "Modern Pop",          100,  40, 40, 15, 35,  50, 100 },
    { "Tight Pop",           100,  15, 25,  5, 20,  40, 100 },
    { "Hard Tune",           100,   0,  0,  0,  0,   0, 100 },
    { "Melodic Rap",         100,  10, 15,  0, 10,  20, 100 },
    { "R&B Vocal",            90,  90, 75, 25, 80,  85, 100 },
    { "Transparent Tuning",   70, 150, 85, 50, 60,  90, 100 },
    { "Fast Retune",         100,   8, 30,  0, 15,  30, 100 },
    { "Slow Retune",         100, 300, 60, 20, 70,  80, 100 } };
}

PresetManager::PresetManager (juce::AudioProcessor& p, juce::AudioProcessorValueTreeState& a) : proc (p), apvts (a) { rescan(); }

juce::File PresetManager::userDirectory()
{
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("sPitch").getChildFile ("Presets");
    d.createDirectory();
    return d;
}

void PresetManager::rescan()
{
    list.clear();
    int i = 0;
    for (auto& f : kFactory) { Item it; it.name = f.name; it.factory = true; it.factoryIndex = i++; list.push_back (it); }

    auto base = userDirectory();
    auto files = base.findChildFiles (juce::File::findFiles, true, "*.spreset");
    files.sort();
    for (auto& f : files)
    {
        Item it; it.file = f;
        it.name = f.getFileNameWithoutExtension();
        if (auto xml = juce::XmlDocument::parse (f)) it.name = xml->getStringAttribute ("name", it.name);
        auto parent = f.getParentDirectory();
        it.folder = parent == base ? juce::String() : parent.getFileName();
        list.push_back (it);
    }
}

void PresetManager::setParam (const juce::String& id, float v)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (v));
        p->endChangeGesture();
    }
}

void PresetManager::load (int index)
{
    if (index < 0 || index >= (int) list.size()) return;
    const auto& it = list[(size_t) index];
    if (it.factory)
    {
        const auto& f = kFactory[it.factoryIndex];
        setParam (ids::pitchCorrection, f.pc);  setParam (ids::retuneSpeed, f.retune); setParam (ids::humanize, f.human);
        setParam (ids::flex, f.flex);           setParam (ids::transition, f.trans);   setParam (ids::vibrato, f.vib);
        setParam (ids::formant, f.formant);     setParam (ids::detune, 0.f);
    }
    else if (auto xml = juce::XmlDocument::parse (it.file))
    {
        for (auto* e : xml->getChildWithTagNameIterator ("P"))
            setParam (e->getStringAttribute ("id"), (float) e->getDoubleAttribute ("value"));
    }
    else return;
    setCurrentName (it.name);
}

int PresetManager::currentIndex() const
{
    const auto n = getCurrentName();
    for (size_t i = 0; i < list.size(); ++i) if (list[i].name == n) return (int) i;
    return -1;
}

void PresetManager::step (int dir)
{
    if (list.empty()) return;
    const int n = (int) list.size(), cur = currentIndex();
    load (cur < 0 ? (dir > 0 ? 0 : n - 1) : (cur + dir + n) % n);
}

juce::File PresetManager::fileFor (const juce::String& name, const juce::String& folder) const
{
    auto dir = userDirectory();
    if (folder.trim().isNotEmpty()) dir = dir.getChildFile (juce::File::createLegalFileName (folder.trim()));
    dir.createDirectory();
    return dir.getChildFile (juce::File::createLegalFileName (name.trim()) + ".spreset");
}

bool PresetManager::saveAs (const juce::String& name, const juce::String& folder)
{
    if (name.trim().isEmpty()) return false;
    juce::XmlElement root ("sPitchPreset");
    root.setAttribute ("name", name.trim());
    for (auto* p : proc.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (r->paramID != ids::bypass)
            {
                auto* e = root.createNewChildElement ("P");
                e->setAttribute ("id", r->paramID);
                e->setAttribute ("value", (double) r->convertFrom0to1 (r->getValue()));
            }
    const bool ok = root.writeTo (fileFor (name, folder));
    if (ok) { setCurrentName (name.trim()); rescan(); }
    return ok;
}

bool PresetManager::rename (int index, const juce::String& newName)
{
    if (index < 0 || index >= (int) list.size() || list[(size_t) index].factory || newName.trim().isEmpty()) return false;
    auto it = list[(size_t) index];
    auto xml = juce::XmlDocument::parse (it.file);
    if (! xml) return false;
    xml->setAttribute ("name", newName.trim());
    auto target = fileFor (newName, it.folder);
    if (! xml->writeTo (target)) return false;
    if (target != it.file) it.file.deleteFile();
    if (getCurrentName() == it.name) setCurrentName (newName.trim());
    rescan();
    return true;
}

bool PresetManager::remove (int index)
{
    if (index < 0 || index >= (int) list.size() || list[(size_t) index].factory) return false;
    const bool ok = list[(size_t) index].file.deleteFile();
    rescan();
    return ok;
}

bool PresetManager::importFile (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (! xml || ! xml->hasTagName ("sPitchPreset")) return false;
    const bool ok = f.copyFileTo (fileFor (xml->getStringAttribute ("name", f.getFileNameWithoutExtension()), {}));
    rescan();
    return ok;
}
}

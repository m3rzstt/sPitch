#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <vector>

namespace sp
{
/** Factory + user preset library. Presets store real parameter values; user presets are
    XML files (*.spreset) in  <AppData>/sPitch/Presets/[folder]/  – folders = library organisation. */
class PresetManager
{
public:
    struct Item { juce::String name, folder; bool factory = false; juce::File file; int factoryIndex = -1; };

    PresetManager (juce::AudioProcessor& p, juce::AudioProcessorValueTreeState& a);

    static juce::File userDirectory();
    void rescan();
    const std::vector<Item>& items() const { return list; }

    void load (int index);
    void step (int direction);
    bool saveAs (const juce::String& name, const juce::String& folder);
    bool rename (int index, const juce::String& newName);
    bool remove (int index);
    bool importFile (const juce::File& f);
    int  currentIndex() const;

    juce::String getCurrentName() const { const juce::ScopedLock l (lock); return currentName; }
    void setCurrentName (const juce::String& n) { const juce::ScopedLock l (lock); currentName = n; }

private:
    void setParam (const juce::String& id, float plainValue);
    juce::File fileFor (const juce::String& name, const juce::String& folder) const;

    juce::AudioProcessor& proc;
    juce::AudioProcessorValueTreeState& apvts;
    std::vector<Item> list;
    juce::String currentName { "Default Preset" };
    juce::CriticalSection lock;
};
}

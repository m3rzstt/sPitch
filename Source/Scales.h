#pragma once
#include <cstdint>
#include <juce_core/juce_core.h>

namespace sp
{
inline constexpr int kNumScales  = 15;
inline constexpr int kScaleCustom = 14;

inline const char* const kScaleNames[kNumScales] = {
    "Major", "Natural Minor", "Harmonic Minor", "Melodic Minor", "Dorian", "Phrygian", "Lydian",
    "Mixolydian", "Locrian", "Major Pentatonic", "Minor Pentatonic", "Whole Tone", "Blues", "Chromatic", "Custom" };
inline const char* const kKeyNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

constexpr uint16_t bits (std::initializer_list<int> iv) { uint16_t m = 0; for (int i : iv) m = (uint16_t) (m | (1u << i)); return m; }

// pitch classes relative to the root (bit 0 = root)
inline constexpr uint16_t kScaleIntervals[14] = {
    bits ({ 0, 2, 4, 5, 7, 9, 11 }), bits ({ 0, 2, 3, 5, 7, 8, 10 }), bits ({ 0, 2, 3, 5, 7, 8, 11 }),
    bits ({ 0, 2, 3, 5, 7, 9, 11 }), bits ({ 0, 2, 3, 5, 7, 9, 10 }), bits ({ 0, 1, 3, 5, 7, 8, 10 }),
    bits ({ 0, 2, 4, 6, 7, 9, 11 }), bits ({ 0, 2, 4, 5, 7, 9, 10 }), bits ({ 0, 1, 3, 5, 6, 8, 10 }),
    bits ({ 0, 2, 4, 7, 9 }),        bits ({ 0, 3, 5, 7, 10 }),        bits ({ 0, 2, 4, 6, 8, 10 }),
    bits ({ 0, 3, 5, 6, 7, 10 }),    0xFFF };

inline uint16_t rotateMask (uint16_t m, int by)
{
    by = ((by % 12) + 12) % 12;
    return (uint16_t) (((m << by) | (m >> (12 - by))) & 0xFFF);
}
/** Absolute pitch-class mask (bit 0 = C) for a key + scale. */
inline uint16_t scaleMask (int root, int scale)
{
    if (scale < 0 || scale >= 14) return 0xFFF;
    return rotateMask (kScaleIntervals[scale], root);
}
inline juce::String noteName (int midi) { return juce::String (kKeyNames[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1); }
} // namespace sp

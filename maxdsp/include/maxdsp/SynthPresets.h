// Max Synth factory sounds (user 2026-11-23): Deep House, Slap House, Enigma (shakuhachi, choirs, temple atmospheres),
// Pop and the Analog Essentials. Every sound is a Patch of maxdsp/Synth.h; the four macros are the same everywhere:
// 1 Bright (cutoff), 2 Motion (wavetable position), 3 Grit (drive), 4 Body (sub level).
#pragma once
#include "maxdsp/Synth.h"
namespace maxdsp::synth
{
std::vector<Preset> factoryPresets();
std::array<int8_t, kSteps> parseSteps (const char* pattern, std::array<float, kSteps>& vel, std::array<bool, kSteps>& tie, int& len);   // "0 . 7 12^ 7 - ."
}

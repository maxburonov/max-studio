#pragma once
// Max G-Bus presets: the reference plug-in's factory presets, read from screenshots of its panel (2026-11-10, all 32;
// in the panel's list order). Method: each knob's pointer angle measured on the image (the darkest direction
// on the cap), calibrated on its "Default" preset (Thresh 0 dB, Make Up 3.1 dB, Attack 1 ms, Release AUTO, Ratio 2:1):
// the continuous knobs turn +-156 degrees over their range (linear), the stepped ones 30 degrees per step (largest
// deviation 6 degrees, so every step is unambiguous). Thresh / Make Up are good to about +-0.3 dB. FadeRate was 24.8 s
// (the default) in all of them. Tools: maxdsp/tools/gbusfit/presets_from_screens.py
#include "maxdsp/GBus.h"
#include <array>

namespace maxdsp
{
    struct GBusPreset { const char* name; double thresholdDb, makeupDb; int attack, release, ratio; };

    inline const std::array<GBusPreset, 32>& gbusPresets()
    {
        // attack index: 0.1 / 0.3 / 1 / 3 / 10 / 30 ms; release index: 0.1 / 0.3 / 0.6 / 1.2 s / AUTO; ratio index: 2 / 4 / 10
        static const std::array<GBusPreset, 32> p { {
            { "Bongos", -8.0, 5.0, 2, 2, 0 },
            { "Crunchy", -9.3, 8.1, 0, 0, 0 },
            { "Default", +0.0, 3.0, 2, 4, 0 },
            { "Drum Bus", +0.0, 3.0, 1, 0, 1 },
            { "Fast Snare", -3.8, 5.0, 1, 1, 1 },
            { "Final Mix", +0.0, 2.7, 1, 4, 1 },
            { "Fingered Bass", -2.6, 4.5, 4, 3, 1 },
            { "Finishing Touch", +0.1, 3.9, 1, 4, 2 },
            { "Fretless Bass", +0.1, 3.0, 4, 3, 1 },
            { "Funk Kit", -1.6, 3.4, 4, 2, 0 },
            { "In Your Face", -1.6, 5.0, 1, 1, 2 },
            { "Kick", -2.6, 4.5, 1, 2, 2 },
            { "Mastering-2", -3.8, 4.8, 2, 4, 1 },
            { "Mastering-3", -3.8, 3.4, 4, 4, 1 },
            { "Mastering-4", -1.1, 3.9, 3, 4, 1 },
            { "Mastering-5", -1.1, 3.9, 2, 4, 1 },
            { "Mastering-1", +0.0, 3.0, 2, 4, 1 },
            { "PBass", +5.0, 4.3, 3, 3, 0 },
            { "Peak Limiter", -2.6, 6.4, 3, 1, 2 },
            { "Percussive Bass", -1.1, 3.6, 4, 4, 1 },
            { "Pumping", -0.7, 3.6, 0, 0, 2 },
            { "Room Mics", -1.6, 4.5, 0, 2, 2 },
            { "Slow Attack", -1.6, 3.9, 3, 1, 2 },
            { "Slow Release", -8.0, 6.4, 5, 3, 1 },
            { "Smooth", -3.8, 5.7, 4, 4, 1 },
            { "Snap", -5.2, 6.9, 2, 2, 1 },
            { "Snare Comp", -3.5, 3.6, 3, 3, 1 },
            { "Synth Bass", -4.8, 4.1, 3, 4, 1 },
            { "Synth Pad", -8.8, 2.0, 5, 3, 1 },
            { "Tablas", -1.6, 5.7, 3, 2, 0 },
            { "Techhouse", -9.8, 6.4, 5, 0, 0 },
            { "Twin Guitar", -3.0, 4.3, 3, 4, 0 },
        } };
        return p;
    }

    inline GBus::Knobs knobsOf (const GBusPreset& p)
    {
        GBus::Knobs k;
        k.thresholdDb = p.thresholdDb; k.makeupDb = p.makeupDb; k.attack = p.attack; k.release = p.release; k.ratio = p.ratio;
        k.fadeSeconds = 24.8;
        return k;
    }
}

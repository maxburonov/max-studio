#!/usr/bin/env python3
# The yardstick's test projects (docs/engine/PLAN.md part 0): written as JSON both engines read.
# Sources: ../sources/*.wav made by `maxengine_tool gen` (8 s, 48 kHz).
import json, os
here = os.path.dirname(os.path.abspath(__file__))
src = {"drums": "../sources/drums.wav", "tone": "../sources/tone.wav", "noise": "../sources/noise.wav"}
def clip(source, start=0.0, length=8.0, **k): return dict(source=source, start=start, length=length, **k)
def track(name, clips, **k): return dict(name=name, clips=clips, **k)
def case(name, tracks, length=8.0, **k):
    d = dict(sampleRate=48000, length=length, panLaw=k.pop("panLaw", "linear"), sources=src, tracks=tracks, **k)
    json.dump(d, open(os.path.join(here, "cases", name + ".json"), "w"), indent=1)
os.makedirs(os.path.join(here, "cases"), exist_ok=True)
case("01_plain", [track("Drums", [clip("drums")])])
case("02_gain_offset", [track("Tone", [clip("tone", 1.0, 4.0, offset=0.5, gainDb=-6.0)])])
case("03_fades", [track("Drums", [clip("drums", 0.5, 5.0, fadeIn=0.25, fadeOut=1.0, fadeInType=1, fadeOutType=2)]),
                  track("Tone", [clip("tone", 1.0, 6.0, fadeIn=0.5, fadeOut=0.75, fadeInType=3, fadeOutType=4)])])
for law, tag in (("linear", "a_linear"), ("-3", "b_3"), ("-4.5", "c_45"), ("-6", "d_6"), ("-2.5", "e_25"), ("-3c", "f_3c"), ("-6c", "g_6c")):
    case("04" + tag + "_pan", [track("L", [clip("drums")], pan=-1.0, volumeDb=-3.0), track("Mid", [clip("tone")], pan=0.3, volumeDb=-6.0),
                               track("R", [clip("noise")], pan=1.0, volumeDb=-12.0), track("C", [clip("tone", 2.0, 3.0, offset=1.0)], pan=0.0, volumeDb=-9.0)], panLaw=law)
case("05_mix", [track("Drums", [clip("drums")], volumeDb=-3.0, pan=-0.2), track("Tone", [clip("tone", 0.25, 7.5)], volumeDb=-9.0, pan=0.5),
                track("Noise", [clip("noise", 2.0, 4.0, fadeIn=1.0, fadeOut=1.0)], volumeDb=-20.0)], masterVolumeDb=-2.0, panLaw="-3")
case("06_mute_solo", [track("Drums", [clip("drums")], solo=True), track("Tone", [clip("tone")], mute=True, solo=True),
                      track("Noise", [clip("noise")]), track("Tone2", [clip("tone", 1.0, 2.0)], solo=True, volumeDb=-6.0)])
case("07_clip_mute", [track("Drums", [clip("drums", 0.0, 2.0), clip("drums", 2.0, 2.0, offset=2.0, mute=True), clip("drums", 4.0, 4.0, offset=4.0, gainDb=3.0)])])
case("08_unaligned", [track("Tone", [clip("tone", 1.00001, 4.00003, offset=0.123456, fadeIn=0.01, fadeOut=0.01)])])
print(len(os.listdir(os.path.join(here, "cases"))), "cases")

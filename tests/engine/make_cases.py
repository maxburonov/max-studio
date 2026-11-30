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
case("09_unaligned_b", [track("Tone", [clip("tone", 1.00001, 4.0, offset=0.25000375)]),           # the source position's fraction 0.70
                         track("Drums", [clip("drums", 0.50000625, 3.0000125, offset=1.0000104, fadeIn=0.1000071, fadeOut=0.2000033, fadeInType=2, fadeOutType=3)])])
case("10_unaligned_c", [track("Noise", [clip("noise", 0.2500052, 2.0, offset=0.0), clip("noise", 3.0000104, 2.5000021, offset=0.3333333, gainDb=-4.0)])])
case("11_unaligned_d", [track("Noise", [clip("noise", 1.0000021, 2.0000104, offset=0.50001875)]),      # start + 0.1 frame, offset + 0.9 frame
                         track("Tone", [clip("tone", 3.0000146, 2.0000083, offset=0.2500146, fadeIn=0.0500052, fadeOut=0.0700031)])])   # start + 0.7, offset + 0.7
# round eight (2026-12-01): reversed, looped and clip-panned clips
case("33_reversed", [track("Drums", [clip("drums", 0.5, 4.0, reversed=True)])])
case("33b_reversed_offset", [track("Tone", [clip("tone", 1.0, 3.0, offset=1.0, reversed=True, gainDb=-3.0, fadeIn=0.2, fadeOut=0.2)])])
case("34_loop", [track("Drums", [clip("drums", 0.0, 7.0, loopStart=0.0, loopLength=2.0)])])
case("34b_loop_offset", [track("Tone", [clip("tone", 1.0, 6.0, offset=0.4, loopStart=0.5, loopLength=1.25, fadeIn=0.1, fadeOut=0.3)])])
case("35_clip_pan", [track("Tone", [clip("tone", 0.0, 4.0, pan=-1.0), clip("tone", 4.0, 4.0, pan=0.5)]), track("Drums", [clip("drums", 1.0, 5.0, pan=0.3)], pan=-0.2)], panLaw="-3")
# folder buses (a track's "parent" is the index of its folder), sends to bus tracks ("returnBus")
def folder(name, **k): return dict(name=name, folder=True, clips=[], **k)
def send(bus, gainDb=0.0, pre=False, **k): return dict(bus=bus, gainDb=gainDb, pre=pre, **k)
case("12_folder", [folder("Bus", volumeDb=-4.0, pan=0.3), track("Drums", [clip("drums")], parent=0, volumeDb=-3.0, pan=-0.5),
                   track("Tone", [clip("tone", 1.0, 5.0)], parent=0, pan=0.4), track("Noise", [clip("noise", 0.5, 3.0)], volumeDb=-15.0)], panLaw="-3")
case("13_folder_nested", [folder("A", volumeDb=-2.0), folder("B", parent=0, volumeDb=-5.0, pan=-0.6), track("Tone", [clip("tone")], parent=1, pan=0.2),
                          track("Drums", [clip("drums")], parent=0, volumeDb=-6.0), track("Noise", [clip("noise")], volumeDb=-20.0)], panLaw="-4.5", masterVolumeDb=-1.0)
case("14_folder_solo_in", [folder("A"), track("Tone", [clip("tone")], parent=0, solo=True), track("Drums", [clip("drums")], parent=0),
                           track("Noise", [clip("noise")], volumeDb=-12.0)])
case("15_folder_solo_folder", [folder("A", solo=True, volumeDb=-3.0), track("Tone", [clip("tone")], parent=0), track("Drums", [clip("drums")], parent=0, mute=True),
                               track("Noise", [clip("noise")], volumeDb=-12.0)])
case("16_folder_mute", [folder("A", mute=True), track("Tone", [clip("tone")], parent=0), track("Noise", [clip("noise")], volumeDb=-12.0)])
case("17_send_post", [track("Drums", [clip("drums")], volumeDb=-3.0, pan=-0.4, sends=[send(0, -6.0)]),
                      track("Tone", [clip("tone", 1.0, 4.0)], volumeDb=-6.0, pan=0.5, sends=[send(0, -12.0)]),
                      track("Rev", [], returnBus=0, volumeDb=-3.0, pan=0.2)])
case("18_send_pre", [track("Drums", [clip("drums")], volumeDb=-20.0, sends=[send(0, -3.0, pre=True)]),
                     track("Noise", [clip("noise")], volumeDb=-9.0, pan=-1.0, sends=[send(1, 0.0, pre=True), send(0, -9.0)]),
                     track("BusA", [], returnBus=0, volumeDb=-6.0), track("BusB", [], returnBus=1, volumeDb=-12.0, pan=0.7)], panLaw="-3")
# KNOWN DIFFERENCE (found 2026-11-21): a PRE-fader send from a track with a MONO source. The reference puts it on the
# bus's LEFT side only (the track is one channel wide before its fader); Max Engine sends it to both sides, as the
# fader would. Listed in expected_differences.txt - reported, not failed.
case("18b_send_pre_mono", [track("Tone", [clip("tone")], volumeDb=-9.0, pan=-1.0, sends=[send(1, 0.0, pre=True), send(0, -9.0)]),
                           track("BusA", [], returnBus=0, volumeDb=-6.0), track("BusB", [], returnBus=1, volumeDb=-12.0, pan=0.7)], panLaw="-3")
case("19_send_muted_sender", [track("Drums", [clip("drums")], mute=True, sends=[send(0, 0.0, pre=True), send(1, 0.0)]),
                              track("Tone", [clip("tone")], volumeDb=-12.0),
                              track("BusPre", [], returnBus=0, volumeDb=-6.0, pan=-1.0), track("BusPost", [], returnBus=1, volumeDb=-6.0, pan=1.0)])
case("20_send_solo", [track("Drums", [clip("drums")], solo=True, sends=[send(0, -6.0)]), track("Tone", [clip("tone")], sends=[send(0, -6.0)]),
                      track("Bus", [], returnBus=0)])
case("21_send_muted_send", [track("Drums", [clip("drums")], sends=[send(0, 0.0, mute=True), send(1, -6.0)]),
                            track("Bus0", [], returnBus=0), track("Bus1", [noise := clip("noise", 2.0, 2.0)], returnBus=1, volumeDb=-10.0)])
case("22_folder_send", [folder("Band", volumeDb=-3.0, sends=[send(0, -6.0)]), track("Drums", [clip("drums")], parent=0, sends=[send(0, -10.0, pre=True)]),
                        track("Tone", [clip("tone")], parent=0, volumeDb=-6.0), track("Rev", [], returnBus=0, volumeDb=-4.0)], panLaw="-3")
case("23_bus_chain", [track("Drums", [clip("drums")], sends=[send(0, -6.0)]), track("BusA", [], returnBus=0, volumeDb=-3.0, sends=[send(1, -6.0)]),
                      track("BusB", [], returnBus=1, pan=0.5)])
# automation of the fader and the pan (points: time, dB / pan; straight lines in the fader's own scale)
def vol(*pts): return [dict(time=t, db=d) for t, d in pts]
def pans(*pts): return [dict(time=t, pan=v) for t, v in pts]
case("24_auto_flat", [track("Drums", [clip("drums")], volumeAutomation=vol((0.0, -7.0), (8.0, -7.0)), panAutomation=pans((0.0, 0.3), (8.0, 0.3)))])
case("25_auto_volume", [track("Tone", [clip("tone")], volumeAutomation=vol((1.0, 0.0), (3.0, -18.0), (5.0, -18.0), (7.0, 3.0)))], panLaw="-3")
case("26_auto_pan", [track("Tone", [clip("tone")], panAutomation=pans((0.5, -1.0), (4.0, 1.0), (7.5, 0.0))),
                     track("Drums", [clip("drums")], volumeDb=-6.0, panAutomation=pans((0.0, 1.0), (8.0, -1.0)))], panLaw="-3")
case("27_auto_fast", [track("Noise", [clip("noise")], volumeAutomation=vol((1.0, 0.0), (1.02, -40.0), (2.0, -40.0), (2.005, 0.0), (4.0, 0.0), (4.3, -12.0)))])
case("28_auto_folder_bus", [folder("Band", volumeAutomation=vol((0.0, -20.0), (4.0, 0.0), (8.0, -10.0))), track("Drums", [clip("drums")], parent=0, sends=[send(0, -6.0)]),
                            track("Rev", [], returnBus=0, volumeAutomation=vol((2.0, -30.0), (6.0, 0.0)))])
# delay compensation: inserts that are late and say so (frames that are exact in seconds as a float: 375, 750, 1500)
def late(frames): return dict(type="latency", frames=frames)
case("29_latency_one", [track("Drums", [clip("drums")], inserts=[late(750)], volumeDb=-3.0), track("Tone", [clip("tone", 0.5, 6.0)], volumeDb=-6.0)])
case("30_latency_send", [track("Drums", [clip("drums")], inserts=[late(1500)], sends=[send(0, -6.0)]),
                         track("Noise", [clip("noise", 1.0, 3.0)], volumeDb=-12.0, sends=[send(0, -3.0, pre=True)]),
                         track("Bus", [], returnBus=0, volumeDb=-3.0, inserts=[late(375)])])
case("31_latency_folder", [folder("Band", volumeDb=-2.0, inserts=[late(375)]), track("Drums", [clip("drums")], parent=0, inserts=[late(750), late(375)]),
                           track("Noise", [clip("noise", 0.25, 4.0)], parent=0, volumeDb=-15.0), track("Tone", [clip("tone")], volumeDb=-9.0, pan=0.5)], panLaw="-3")
# files at another rate than the project (44.1 kHz sines in a 48 kHz project): each engine converts in its own way, so
# they cannot null; tests/engine/rate_check.py measures each against the exact sine instead
src.update({"sine1000": "../sources/sine1000_441.wav", "sine10000": "../sources/sine10000_441.wav", "sine18000": "../sources/sine18000_441.wav"})
for hz in (1000, 10000, 18000):
    case("32_rate_%d" % hz, [track("Sine", [clip("sine%d" % hz, 0.0, 4.0)])], length=4.0)
# tempo cases (part 1): the map as a table at many beats
os.makedirs(os.path.join(here, "tempo"), exist_ok=True)
def tempo(name, tempos, sigs=None, sigNote=False, beats=(0, 64, 0.37)):
    d = dict(beatIsSignatureNote=sigNote, tempos=[dict(beat=b, bpm=v, curve=c) for b, v, c in tempos],
             sigs=[dict(beat=b, numerator=n, denominator=d) for b, n, d in (sigs or [(0, 4, 4)])], beats=list(beats))
    json.dump(d, open(os.path.join(here, "tempo", name + ".json"), "w"), indent=1)
tempo("t01_one", [(0, 105, 1)])
tempo("t02_steps", [(0, 120, 1), (4, 60, 1), (8, 240, 1), (20, 97.3, 1)])
tempo("t03_ramp", [(0, 120, 0), (4, 60, 1), (16, 60, 0), (48, 180, 1)])
tempo("t04_early", [(0, 120, -1), (4, 60, 1), (12, 90, -1), (20, 140, 1)])
tempo("t05_bent", [(0, 100, 0.5), (8, 200, -0.5), (16, 80, 0.25), (24, 160, -0.3), (40, 120, 1)])
tempo("t06_flat_ends", [(0, 100, 0.75), (8, 200, -0.75), (16, 80, 0.9), (30, 150, -0.6), (44, 90, 1)])
tempo("t07_sigs", [(0, 120, 1), (8, 90, 1)], sigs=[(0, 4, 4), (8, 3, 4), (20, 6, 8), (32, 7, 8), (46, 4, 4)])
tempo("t08_six_eight_note", [(0, 105, 1), (12, 80, 0), (24, 130, 1)], sigs=[(0, 6, 8)], sigNote=True)
tempo("t09_sig_note_mixed", [(0, 120, 1), (16, 96, 1)], sigs=[(0, 4, 4), (8, 6, 8), (20, 3, 4), (29, 5, 8)], sigNote=True)
tempo("t10_grid_to_audio", [(i, 105 + 3 * ((i * 7) % 5 - 2), 0) for i in range(48)])     # a point every beat, curve 0 (as Grid to Audio writes)
print(len(os.listdir(os.path.join(here, "cases"))), "cases")

# 13 - Standards (Max Studio 0.1.181, source /home/claude/wt/std)

How it was tested: small programs in /tmp/app13 linked with the app's own objects (m = meter, e = render / MIDI / save / audio thread, rf = RF64,
w = the real main window, c = colours), the app binary (hooks menudump and selftest) and the maxdsp tests (157 cases, all passed). Linux build, no sound card.
The self-test gave 6 FAIL: five say "no test plugin" / "scan found 0" and the sixth is the same bridge test plug-in, so plug-in hosting could not be judged here.

Text of the standards. (T) = the clause was read through a page summary of the published document:
[EBU Tech 3341 v4](https://tech.ebu.ch/docs/tech/tech3341.pdf), [EBU Tech 3342 v4](https://tech.ebu.ch/docs/tech/tech3342.pdf),
[ITU-R BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf) (whether -5 is still the newest was not confirmed).
(N) = **not checked against the text**, from general knowledge: every other standard below (BWF Tech 3285, RF64 Tech 3306, SMF, MPE, MIDI clock / MMC, ID3, Apple's guidelines, WCAG 2.2, licences).

## Table
| Standard | Clause | Verdict | Proof |
|---|---|---|---|
| Sample accuracy | clip, range and render start on the sample | kept | impulses at input samples 144000 and 156345 of a render from 2 s come out at 48000 and 60345 in WAV, AIFF, FLAC, OGG and MP3 (MP3 as decoded by ffmpeg) |
| Latency compensation | tracks stay together | kept | linear-phase EQ (4608 samples at 48 kHz) on one of two equal tracks: render, both at 1234; live, both at 5842. The same at 96 kHz. Our own plug-in only |
| BS.1770-5 (T) | Annex 1: K-weighting, gates, 997 Hz | kept (stereo) | 997 Hz at 0 dBFS in one channel of two: -3.010 / -3.008 / -3.028 LUFS at 48 / 44.1 / 96 kHz (wanted -3.01) |
| BS.1770-5 (T) | Annex 1: one-channel programme | not kept | the same tone as a mono file: 0.000, not -3.01. A mono render asked for -14 LUFS measures -17.0 in ffmpeg's ebur128, the stereo one -14.0 (-23: -26.0 / -23.0) |
| BS.1770-5 (T) | Annex 2: true peak, 4x | kept | Loudness.h:200; EBU signals 15-23 below |
| EBU Tech 3341 (T) | signals 1-5, 9-12 | kept | all within 0.1 LU at 44.1 / 48 / 96 kHz; worst 0.084 (no. 11, 96 kHz) |
| EBU Tech 3341 (T) | signals 13, 14 (max Momentary) | not kept | 16 of 20 files outside +-0.1; the lowest reads -23.451, not -23.0; no. 14 up to 0.451 LU low (48 kHz). Loudness.h keeps 100 ms blocks |
| EBU Tech 3341 (T) | signals 15-23 (true peak) | kept | -6.313 .. -5.975 (wanted -6), +3.03 (wanted +3), -0.250 .. -0.141 (wanted 0). 20-23 made with my own low-pass |
| EBU Tech 3341 (T) | signals 6, 7, 8 | cannot be told here | 6 needs 5.0 channels (the meter is stereo); 7, 8 are EBU's own recordings |
| EBU Tech 3341 (T) | maxima shown; LRA marked not stable for 60 s | partly | the master strip shows Max M only, Max S goes to the phone page (Dash.h:184); LRA has no such mark (ChannelStrip.h:1647, 1686) |
| EBU Tech 3342 (T) | signals 1-4 (LRA) | kept | 10.0 / 5.0 / 20.0 / 15.0. 5 and 6 are EBU's own recordings: not tested |
| Dither | 16 bit, once, TPDF | kept | 1 kHz at about -95 dBFS: without dither 3rd harmonic -97.9 dB, with it -130.8 or lower (WAV, AIFF, FLAC, rate change); DC under 1e-7 |
| 24 bit | rounding | kept | error against the float render -147.4 dB (the bits are cut, not rounded: no matter) |
| BWF Tech 3285 (N) | bext, time reference | partly | TimeReference right (96000 for 2 s at 48 kHz, 88200 at 44.1). Version field 0, loudness fields empty, originator says "tracktion", no coding history |
| WAV | chunk sizes, format tags | kept | sizes agree in the 6 WAVs opened; tag 1 for 16 / 24 bit, 3 for float |
| RF64 Tech 3306 (N) | over 4 GB | kept | 5 h of 24-bit stereo through the writer: RF64 + ds64, 5184000104 bytes, read back 864000000 of 864000000 samples (ds64's own sample count is 0) |
| AIFF / FLAC (N) | title, date, place | not kept | nothing is written: only COMM and SSND in the AIFF, no tags in the FLAC |
| MP3 (N) | ID3v2, length, start | kept | title and tempo are there; 288000 samples decoded of 288000. No artist |
| SMF export (N) | format 1, tempo, notes, pedal, end of track | partly | read back by my own parser: all right, except the last two bytes of the time signature: 1 and 96, usual 24 and 8 (JUCE's timeSignatureMetaEvent) |
| SMF import (N) | formats 0, 1, 2, running status | partly | read right. A file in SMPTE time is refused, with a clear message. Only the first tempo is offered, tempo changes in the file are not taken (MidiImport.h) |
| MPE (N) | a bend / pressure of its own per note | not kept | MPE file with 2 notes on channels 2 and 3: both notes come, controllers 0, MPE mode off. No MPE setter anywhere in src/ |
| MIDI clock / MMC / MTC (N) | follow or drive other gear | not kept | the engine can (MidiOutputDevice::setSendingClock, setSendingMMC); nothing in src/ turns it on |
| ARA 2 (N) | host | cannot be told here | API 2.0 Final asked for (tracktion_ARAPluginFactory.h:286); Melodyne runs only on the Mac |
| VST3 / AU host (N) | latency change, state, threads | cannot be told here | code: a latency change rebuilds the graph (tracktion_ExternalPlugin.cpp:78-93). No test plug-in here |
| File safety | save whole or not at all | kept | killed (kill -9) in the middle of saving 25 times: 25 whole projects. strace: temp file, fsync, rename |
| File safety | the kept previous version | not kept | drive full during a save: atom.maxs whole, but Backups/atom_previous.maxs cut off in the middle (Project.h:895 and 2018: plain copyFileTo over the older copy) |
| macOS sleep | no sleep during play, record, render | partly | Everyday.h:202 uses JUCE's ScreenSaverDefeater: it lets go as soon as another app is in front (juce_Windowing_mac.mm, timerCallback). From the code, not run on a Mac |
| Apple guidelines (N) | menu order | partly | File, Edit, Track, Navigate, Record, Mix, View, Window, Help, then [44.1 kHz] after Help. Settings and About also in the app menu |
| Apple guidelines (N) | standard shortcuts | partly | N, O, S, Shift+S, Z, Shift+Z, A, X, C, V, comma right; Cmd+W closes tool windows. Cmd+M = Edit in Melodyne (usual: Minimise), Cmd+F = Word Stretch (usual: Find; Find Track is Cmd+Shift+F) |
| Apple guidelines (N) | Window: Minimise, Zoom; View: Full Screen | partly | none of these in the menu dump; whether macOS adds Full Screen by itself: only on the Mac |
| Info.plist | permission texts | kept (microphone) | CMakeLists.txt, MICROPHONE_PERMISSION_TEXT. Whether macOS asks about the local network for the phone page: only on the Mac |
| Signing / notarisation (N) | Developer ID, hardened runtime, notarised | not kept | build_mac.sh signs with "-" (ad hoc), no --options runtime. The install note says so |
| Install note | right system version | not kept | build_mac.sh writes "macOS 12 or newer"; the app needs 13.0 (CMakeLists.txt) |
| WCAG 2.2 (N) | 1.4.3 text 4.5 : 1, Dark | partly | main text 7.4-15.3, labels 4.56 or more except on bg4 (3.73). Under: hint grey 4.08 on bg3, 3.52 on a selected header; dim LCD text 3.61; white on solo 2.71, on record 4.19 |
| WCAG 2.2 (N) | 1.4.3, Studio Grey | partly | main text 4.42-13.5. Under: red words 3.60 on bg1, 3.33 on headers; blue words 3.13 on bg1, 2.89 on headers; hint grey 3.56 on a selected header; white on solo 3.12 |
| WCAG 2.2 (N) | 1.4.3, clip names | partly | with the name's ink rule (Arrange.h:2519) on the pure track colours: 25 of 96 under 4.5, 10 under 3, lowest 2.49 (cyan 00accb). The body colour is adjusted before drawing, so the screen may differ |
| WCAG 2.2 (N) | 1.4.11 controls 3 : 1, against bg1 | partly | lines 1.43 / 1.33, accent fill 2.69 / 2.01 (Dark / Grey); filled slider part 4.97 / 6.54 |
| WCAG 2.2 (N) | 2.5.8 targets 24 x 24 | partly | smaller: 96 of 130 controls in the main window, 127 of 172 with the mixer, 0 of 16 in Render. The clause's spacing exception was not worked out |
| VoiceOver | every control has a name | not kept | without one: 33 of 130 in the main window, 67 of 172 with the mixer (sliders, knobs, boxes), 6 of 7 in Settings, 4 of 16 in Render. No accessibility code in src/: clips, notes and drawn parts are unknown to it |
| Keyboard alone (N) | 2.1.1, 2.4.7 | partly | most work has commands (307, of them 142 with a key) and a menu. Tab does not walk the main window (it is "next transient"); in Render, Tab visited 3 boxes of 16 controls, then stopped. No focus ring set in src/. Measured without a window manager: try Render once on the Mac |
| Reduced motion (N) | macOS setting followed | not kept | nothing in src/ reads it; Palette.animate is always true |
| Audio thread | no memory calls, no waiting, no files | partly | test song, 750 blocks of 512, one audio thread: 0 file reads, 705-714 allocations, 88 frees, about 42 050 mutex locks (0-1 had to wait). 615 allocations = automation telling the screen about a new value (AutomatableParameter::setParameterValue -> triggerAsyncUpdate); the rest = the engine's sampler asking for the file's sample rate at note starts. On Linux; the Mac's message queue is another one |
| C++ Core Guidelines | ownership, threads | cannot be told here | not gone through; testers 9 and 11 read the code |
| Licences | texts travel with the app | partly | build_mac.sh puts 9 files into the zip. Missing: ONNX Runtime (LICENSE + ThirdPartyNotices), SoundTouch (LGPL, linked in), JUCE, Tracktion, Airwindows, choc, crill, rpmalloc, libsamplerate, farbot, qrcodegen |

## What is partly kept or not kept
| What | For him, in one sentence | Work | Worth it? |
|---|---|---|---|
| Previous version when the drive is full | If the drive fills up while saving, the song is safe but its "before the last save" copy is destroyed. | a few lines: copy to a temp name, then rename (2 places) | yes |
| Sleep | A long render may be cut by the Mac going to sleep when he works in another app or walks away with another app in front. | small, one Mac call held during the job | yes, after one look on the Mac |
| Mono loudness | A mono file rendered to -14 LUFS counts as -17 for streaming services and other meters. | a few lines in measureBuffer / measureFile, or a note in Render | yes if he sends mono; else a note is enough |
| Cmd+M, Cmd+F | The usual Mac keys do something else here. | two default keys | only if it bothers him: his hands know them; adding Minimise to Window without a key is harmless |
| MPE | Per-note bends of an MPE keyboard or file are lost. | medium to large (import, record, piano roll) | no, unless he buys such a keyboard |
| Audio thread allocations | Tiny risk of a click when much automation moves; no click was seen or looked for here. | medium, inside the engine | the sampler part yes (small); the automation part only if clicks show up |
| Install note, licences | On another Mac with macOS 12 the note promises what will not run; some licence texts are missing in the zip. | a few lines in build_mac.sh | the version yes; licences before anyone else gets the zip |
| Signing | On another Mac the app must be allowed by hand at first start. | paid Apple account + script | no, while it is his own studio |
| AIFF / FLAC tags | A FLAC or AIFF arrives without title and place in the song. | small for FLAC, medium for AIFF | low: he sends WAV and MP3 |
| BWF fields | Another program shows "tracktion" as the maker; loudness is not in the file. | the name: one line; the rest medium | the name yes, the rest no |
| Max Momentary, Max S, LRA mark | The highest momentary value can read up to about 0.45 LU low; the integrated loudness he delivers by is right. | small (finer blocks) | low |
| MIDI clock / MMC | Outside machines cannot run in time with the song. | medium (settings + test with gear) | no, until he has such gear |
| SMF time signature bytes, tempo changes | Other programs' metronome hints may be odd; a MIDI file with changing tempo comes in with the first tempo only. | one line; medium | the line yes, the tempo map only if he meets it |
| Menu, Full Screen | The sample rate sits after Help; Minimise and Zoom are not in Window. | small | no |
| Contrast | Red and blue words on Studio Grey panels, and names on some bright clips, are harder to read. | small: two colours, one ink rule (a picture first) | yes, it is his eyes all day |
| Small targets | Many mixer buttons are lower than 24 px. | large, changes the layout | no |
| VoiceOver, Tab, reduced motion | Somebody who cannot see the screen or use a mouse could not work in it. | large | no for him; Tab in Render is small, if the Mac shows the same |

## Not reached
- On the Mac only: ARA with Melodyne, VST3 / AU hosting, sleep, full screen, permission windows, signing, VoiceOver itself, M4A.
- EBU signals 6, 7, 8 (3341) and 5, 6 (3342). True MIDI recording timing. MPE and clock with real gear.
- C++ Core Guidelines; which text colour really stands on which surface (the pairs were computed, not looked up one by one).
- Clauses marked (N) were not compared with the text.

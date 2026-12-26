# done-app1: vocal recording (findings of app-1.md, 2026-12-26)

All 18 causes were checked in the code and are real; all 18 are changed. Measured on Linux with the tester's programs (loop device, noise guide), linked with this tree's engine units ("after") and, for the levels and the
file reader, also with the 0.1.180 objects ("before"); other "before" numbers are the tester's. The app itself was not built or run. Nothing ran on a Mac.

number | state | what changed | how to try by hand
---|---|---|---
app-1-1 HIGH | fixed | CombiningNode plays a mono clip on both sides itself (no remap node in the shared buffer: +6 dB). On a track played as stereo (it also has stereo or MIDI clips) the mono clips get the pan law in front of the track's plug-ins, for any pan position (`MonoClipLaw`, `VolumeAndPanPlugin::addMonoClipGains`). Same for clips with a delaying effect (summing node). Glue of mono + stereo takes the law's centre with it. Found beside it: a mono mic, monitored on a track with a stereo clip, was heard on the LEFT only: both sides now | mono vocal, watch the master meter, drop a stereo file far behind on the same track: the meter must not move
app-1-2 HIGH | fixed | the recorder brings the WAV header up to date twice a second; the reader takes the rest of a file whose header stops early (only files with room for RF64, whose RIFF ends with the sound, and with no chunk behind it): saves takes of older versions too | record 10 s, force-quit, open, Add
app-1-3 HIGH | fixed | everything before the clip's start (left-over note-offs) is removed before the clip is made | hold a key, R with count-in, let go, play: all notes there
app-1-4 | fixed | "is the mic in the graph" is noted per track by the graph builder itself, not one guessed mark per input | R on, I on, R off, I off, R on: you hear yourself
app-1-5 | fixed | changing the monitor mode only rebuilds the graph; the take goes on | press I in the middle of a take
app-1-6 | fixed | the recorder follows a change of the graph's delay (drops / adds that many samples); the Low Latency button says "Stop the recording first". Recorded MIDI still uses the delay at the end of the take | in a take add a plug-in with delay to another track: the end of the take still fits
app-1-7 | fixed | the playing transports are started again at their place after the MIDI list was rebuilt (a short gap in the sound stays) | play, switch the keyboard off and on
app-1-8 | fixed | a take that ends in the pre-roll leaves no clip; its file stays on the disk | pre-roll 1 bar, R, stop after 1 s
app-1-9 | fixed | the engine gets the real start (`TransportControl::keepMidiFrom`): MIDI from the pre-roll is not kept | old MIDI clip, pre-roll, play in the pre-roll
app-1-10 | fixed | Capture in a cycle that went round goes through the same code as a cycle recording (merged or as takes); when it is merged into a clip that was there, that clip is the result | play along two passes, Capture MIDI
app-1-11 | fixed | the project's folder is missing: "The project's folder is not there: ..."; the folder of a never saved project is made again | song on a drive, pull it, R
app-1-12 | fixed | with "Overlapping clips: layer them" OFF a take cuts what is under it, in the step "Recording"; ON: as before | setting off, punch a word
app-1-13 | fixed | recovered files start at the place that stands in the file (bwav time reference); the text is changed | as app-1-2
app-1-14 | fixed | takes are cut by the whole samples that the playhead goes round | 97.3 BPM, 2 bars, 7 passes
app-1-15 | fixed | less than 0.5 s before the end of the Punch range counts as past it: from stop it starts 1 s before the range, while playing it says so | range 6-8, start at 7.95
app-1-16 | fixed | "Stop the recording first" for every tempo and signature edit (`TempoEdit::change`, the tempo lane, the signature menus, Grid to Audio, Tempo Detect, Tempo Match, Max AI) | drag the tempo in a take
app-1-17 | fixed | checked before anything starts: status line "Nothing is armed: click R on the track you want to record"; no box, no REC light | R with nothing armed
app-1-18 | fixed | neighbours of a comp edit with the same take, settings and no gap become one clip, only at the places this edit cut | many comp strokes, then look at the clips

## Measurements
what | before | after
---|---|---
mono clip 0.25 with a silent stereo clip on the track, live and render (alone: -15.05 dBFS): plain, 44.1 kHz file, speed 1.1, reversed | -6.02 | -15.05 / -15.05 / -15.05 / -15.05 (44.1 kHz render -15.06, alone too)
mono vocal after a stereo punch at 6-8, live | -6.02 | -15.05
the same, clip effect with a delay | -12.04 | -15.05
a MIDI clip on the track, render | -12.04 | -15.05
pan -1, -0.5, 0.3, 1; stereo pan mode; pitch +2; fade; fader -6; all 8 pan laws at pan 0 and 0.4 (render, L and R) | 2.0 to 15.3 dB too loud | equal to the clip alone (0.01 dB)
crossfade of two mono clips, greatest sample difference to the track without the stereo clip | 0.32 | 0.000000015
stereo clip 0.25 beside a mono one | -12.04 | -12.04
mono mic (monitoring) on a track with a stereo clip, L / R | -14.0 / silent | -17.0 / -17.0 (as on an empty track)
killed at about 4 / 6 / 11.5 s: length read | 0 / 0 / 6.01 s | 3.94 / 5.95 / 11.46 s; sound at its time reference: lag 0
a take of 0.1.180, 5 027 692 bytes: length read | 12.01 s | 17.45 s
reader: whole files 16 / 24 / 32 bit, mono and stereo; really short file; chunk behind the sound (RIFF right or not); id3; other program's rubbish | - | same lengths as before
MIDI, key let go in the count-in / same key twice / Punch: hidden notes | 5 of 6 / 4 of 6 / 3 of 4 | 0 / 0 / 0
R, I, R, I, R: heard | silent | -18.0 dBFS, also while recording
I pressed in a take: still recording | no | yes; lag 0
plug-in of 20 ms added / removed, Low Latency (engine call) in a take: lag at the end | +960 / -960 / -960 | 0 / 0 / 0
MIDI list changes while playing | stops | plays on, within 20 ms of the expected place, plain and in a cycle
stopped in the pre-roll | clip 4.00-5.17 | no clip
notes of the pre-roll in the old clip | 3 | 0
Capture in a cycle, 6.2 s | notes from -0.5 s | one clip on the cycle, within 34 samples of the beats
folder gone, R again | silent clip, file elsewhere | refused, no file
setting OFF, punch 6-8 over 0-20 | both whole | 0-6, take 6-8, 8-20; one Undo brings 0-20 back (also with pre-roll, cycle, R taken off)
97.3 BPM 7 takes / 131.7 BPM at 44.1 kHz 10 takes: lag | 0..3 / 0..1 | all 0
start 7.95, Punch 6-8 | clip 7.95-8.45 | clip in 6-8
tempo in a take | 120 -> 90 | stays 120, status line, lag 0
40 comp strokes | 71 clips | 8 clips, 0 of 398 places wrong

Again after the changes: from stop, while playing, count-in, pre-roll, Punch, cycle at 48 and 44.1 kHz; buffers 64 and 1024; 21 ms plug-in delay; disk full; two tracks; device lost; rate changed: lag 0.

## What the user will notice
- Old projects whose tracks hold mono AND stereo clips: the mono clips come back down to the right level (9 dB lower than 0.1.180 played them with the -3 dB pan law, 6 dB with the "0 dB" law). Mono audio beside MIDI clips on one track: 3 dB lower. Who balanced a mix by ear against that fault sets those faders again.
- R with nothing armed: a line in the status bar instead of a box.

## Not tested
The app window itself: the recovery dialog, Glue of mono + stereo with the new gain, the refusals in the menus and the tempo lane (syntax check only); a Mac; 96 kHz after the change; a real interface; takes over 4 GB (only a small file with an RF64 header);
a compressor on a mixed track (the law sits before the plug-ins, so a compressor gets the mono clip 3 dB lower than on a mono-only track: level through a linear chain is exact, through a compressor not).
With width other than 100 % on a mixed track a panned mono clip is not exact. "Seen once" (a take of 0.197 s) was not looked for.

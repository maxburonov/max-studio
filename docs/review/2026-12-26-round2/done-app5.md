# Fixed: app-5 (render, bounce, freeze) and app-10, for 0.1.181 (branch fix-app)
Measured with the tester's program linked to the fixed engine (Linux, 48 kHz / 512).

number | state | checked
---|---|---
app5-1 | fixed | song3.maxs with its helper file gone: made within 1 s, the stem renders at -26.3 dB (before: no file, the render never ended)
app5-2 | fixed | 1 MB drive: "The file could not be written. Is the drive full?", no file left; also with a level
app5-3 | fixed | the render ends with that message (before: endless); Freeze gets as far as its message window
app5-4 | fixed | stems against the mix without master effects: -146 dB (before -23.8)
app5-5 | fixed | live / frozen, level per half second: Delay equal to 0.1 dB, Max Verb within 1.3 dB (its modulation), 4OSC equal to 0.1 dB (before: silence)
app5-6 | fixed, to be run in the app | Bounce with a pre-fader send
app5-7, -8, -14, -15, -16 | fixed, not looked at yet |
app5-9 | fixed | time_reference right after a rate change and with a level
app5-10 | fixed | title in WAV and MP3, tempo in the MP3 (its length is still exact); not in AIFF / FLAC (the writers have no place for it)
app5-11 | fixed | mean error of the rounding: see WORKLOG
app5-12 | fixed | -0.100 / -1.000 dB in stereo and mono
app5-13 | cured by app5-1 | not run
app5-17 | fixed | not measured alone
app10-1..4 | fixed | see WORKLOG

New: bus folders have an automation line; volume line of a bus folder and of a plain folder: -15.05 -> -35.05 dB live and in the render.

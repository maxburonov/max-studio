# render-settings - what was done (fixer: render, branch fix-render)
Checked: syntax of Main.cpp with all src/*.h and of the engine's files (clang, clean). Nothing was built or run; no number was measured.
43 fixed, 0 not a fault, 1 left (RS-4, the tools fixer's).

number | state | what was changed | test by hand
|---|---|---|---|
1 | fixed | BusFeed (RenderDialog.h) also collects side-chain key tracks, for stems, "one mix", Bounce and Freeze (hook AudioTrack::addFreezeFeeders). Feeders are marked `feedOnlyInRender` (not saved) and end in a SinkNode, also inside folders: a feeder in the same folder as the stem would have been heard in it | bass ducked by the kick, both in one folder: stem, bounce and freeze of the bass have the ducking and no kick
2 | fixed | Clipboard.h: tracks from another project get free bus numbers (name kept); a send without its return goes to the bus of the same name or is left out (said in the status); "track N" outputs and side-chain keys follow the imported tracks. Also for copy / paste between projects | import a vocal + its reverb into a project whose bus 1 is a delay
3 | fixed | UnusedAudio skips <project>/Renders; the text says so | render into the project folder, set the file's date back 2 days, Clean Unused Audio
4 | left | belongs to the tools fixer |
5 | fixed | the queue saves the open project first when it has changes | queue a piece, turn a fader, Render all
6 | fixed | writes new.panLaw, not the app-wide law | Use this project's settings, open an old project: same level
7 | fixed | reset touches only the project's own value; the dot goes out when it equals the new-project value | reset Pan law in a new project
8 | fixed | Cancel ends the whole queue, the rest stays queued | three pieces, Cancel in the first
9 | fixed | a queued piece takes a free name when its file was made meanwhile | queue, Render the same name, Render all: two files
10 | fixed | a project without its own law uses the app-wide one | queue an old project while a new one is open
11 | fixed | only the master's plug-ins are switched off; fader, rides and fades stay. The switch is off for stems | master at -4 dB, Master effects off
12 | fixed | stems: no level, no trim; both controls disabled, a note in the summary | Stems + -14 LUFS chosen before
13 | fixed | bounce renders 10 s more and cuts the silent end; Wrap renders the tail and folds it in finishFile | 1/4 delay on one short word, bounce with tail; a loop with Wrap
14 | fixed | freezeTrack puts back only the track's own mute; folders above are unmuted for the render | freeze a track in a muted folder, unmute the folder
15 | fixed | the clip is muted (Undo), not the track | split, Cmd+Z: the original sounds
16 | fixed | latency text under the chips; chips get narrower, none is left out | Settings > Audio at 880 px: 1024 and 2048 are there
17 | fixed | all listeners run after an import | import a file with another grid / track height
18 | fixed | "Render into the project's folder" in Settings, the folder row greyed while on, help corrected | Settings > Files & Render
19 | fixed | saved in run(), when Render is pressed | open Render, change something, Render
20 | fixed | an open Render / Settings window takes the request | Render open on Song, clip menu > Render selected clips
21 | fixed | bounced and glued clips get no automatic fade in (the fade out stays) | bounce a MIDI drum loop, look at the clip's start
22 | fixed | clips that follow the tempo keep their beats when pasted or imported; an empty project takes all tempo and signature changes; the label says which. A track's automation goes along unless it has audio that stays in seconds | import a 140 BPM MIDI track into 120
23 | fixed | only the panels are drawn again | a stem split while playing: the CPU of the window
24 | fixed | waits up to 20 s for plug-ins, second try, then the status says "Done - without X (not loaded)" / audio files missing. The file is still made (a plug-in that is gone for good would block the queue) | queue a project with a missing plug-in
25 | fixed | muted tracks get no stem and are named; in "one mix" they are named | mute one of three selected tracks
26 | fixed | the summary says "AIFF / FLAC: 24-bit"; the size is right | 32 float + AIFF
27 | fixed | the chosen tracks are in the key | Stems: selected, select another track
28 | fixed | no clip selected = nothing to render; "Selection" says when it takes the cycle | Clips with nothing selected
29 | fixed | red button and Esc cancel a running render | Esc while it renders
30 | fixed | notes in the status, "Show in Finder" respected, buttons off when they would do nothing | queue window with nothing selected
31 | fixed | export / import carry shortcuts (also the place-only ones) and own track colours | export, change a shortcut, import
32 | fixed | no Reset button on a page that is one panel; the API key is never reset by the page | Settings > Shortcuts
33 | fixed | texts; "after a restart" on three settings; Open Recent is cut at once | set Recent projects to 3
34 | fixed | both act at once while on; the DIM tooltip has no fixed number | DIM on, change the amount
35 | fixed | applied again when the engine's device list changes | needs an interface: plug it in with 32-bit chosen, record
36 | fixed | the key is shown as dots | Settings > Max AI
37 | fixed | the phones get the new rate and start a new buffer | needs a phone: listen, change 48 to 44.1 kHz
38 | fixed | added after the last file in one step "Add renders to the project" | stems + Add, one Cmd+Z
39 | fixed | background jobs in the bottom right corner; no panel while a job's own window is open; waits that hold the screen stay in the middle | stem split: only its own window
40 | fixed | "Keep the sends" (bounce window and Settings, on); what comes after the fader stays after it | bounce a vocal with a reverb send
41 | fixed | the summary shows the name the file gets; folder menu: "Replace a file of the same name" (off; the old file goes to the Trash after the new one is finished; never a file the project plays) | render twice with it on
42 | fixed | Return renders; "Also an MP3 (320 kbps)" for WAV / AIFF / FLAC, in the queue too | WAV + the tick
43 | fixed | stems go into the queue by track ids | Stems > Add to queue, Render all
44 | fixed | the channel menu stays open, All / None, the device starts again once; another output keeps the input channels | needs an interface with many channels

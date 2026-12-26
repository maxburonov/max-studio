# Fixer c3: the findings of code10-3.md
Checked: syntax of Main.cpp with all src/*.h; maxdsp tests of the grid and the note clean-up; two small programs in /tmp/c3 (rec.cpp: the transport's new lines, 3456 takes; part.cpp: the reader's own code on the tester's clip).
Not checked in the app: it was not built, and there is no recording input on the server.

| number | result | what was changed | test by hand |
|---|---|---|---|
| c3-2 | fixed | TopBar.h: startRecording keeps the place where Record was pressed (`lastLocate`) before the engine or the pre-roll moves the playhead; the timer takes no jump during a recording for a click; Record pressed to stop goes the same way as Space and Stop (stopAndReturn); a take shorter than the 10 Hz poll comes back too; a start that fails gives the place back also with count-in, cycle and punch; a second take right after a pre-rolled one still cuts the first; the pre-roll's cut is dropped when another project was opened | count-in 1 bar + pre-roll 1 bar, playhead on bar 9, R, stop with Space; again with Stop, with R: always bar 9 |
| c3-1 | fixed | Tools.h: ClipPart carries the stretch markers (also in its key), one file reader (readPlain) for Strip Silence, Normalize, Gain Staging, Quantize with Cut, transients, groove, Tab to Transient, Tempo Detect and Audio to MIDI. The level readers hear the clip stretched; Audio to MIDI reads it unstretched (the pitch stays true) and puts the notes where they are heard (toClipTime). Chop goes back to the file's seconds. Warp to Grid goes on with the file's own hits. Audio Quantize: the hits and the picture follow the method (Cut: as heard) | Word Stretch the second word earlier, Strip Silence: the word stays, the silence goes |
| c3-3 | left | the c10 fixer does it (c10-6) | - |
| c3-4 | fixed | QuantizeGrid has the bar (origin, barEnd); Tools::inBar gives it for every hit; Warp to Grid, Quantize with Cut, the Audio Quantize window (hits, arrows, lines). The same fault in Audio to MIDI's grid (drums and melody) fixed too; a test added | 7/8, grid 1/4, a hit on a drawn line: Warp Transients to Grid leaves it |
| c3-5 | fixed | Arrange.h: a drag with a row change that finds no track still cuts what is under the clip | layers off, drag a clip of the first track right and up onto the folder: the clip under it is cut |
| c3-6 | fixed | the playhead line gives way over a clip when "Clicking in the arrange moves the playhead" is on; a right-click on the line goes to what is under it (with the setting off too) | setting on: double-click a clip = editor, right-click = menu |
| c3-7 | fixed | AudioEditor.h: no marker from a double-click in the ruler | double-click the ruler: Warp stays off |
| c3-8 | fixed | ClipView::crossfade closes the pause first; the fades are as long as the real overlap; when the clips cannot meet both stay where they are | two parts of one recording 100 ms apart, crossfade 100 ms: no hole |
| c3-9 | fixed | clips of a frozen track are not in the group that is dragged | select a frozen and a free clip, drag the free one |
| c3-10 | fixed | ClipRows: a crossfade ends the group only when no longer clip lies over both; a crossfaded pair shares one row | layers on, a long clip over a crossfaded pair: two rows |
| c3-11 | fixed | UI::whole in both places | drag a range in the audio editor: "548 ms" |
| c3-12 | fixed | the name gives way first, then the pitch steps, then the gain steps (both are in the inspector) | 1600 px window, inspector and master open: "Ext. editor" is there |
| c3-13 | fixed | the bars of the time signature at the clip | 3/4, fade length "1 bar" = 3 beats |

Known limits: Max AI's song reading (MaxAISong.h, stemsOf) has a reader of its own and does not hear stretch markers: a plain resample would change the pitch it listens for. Chop of a reversed clip cuts the file forwards, as before.
To read: TopBar.h startRecording and timerCallback; Tools.h ClipPart::through and readClipAudio; Main.cpp audioToMidi (the note times).

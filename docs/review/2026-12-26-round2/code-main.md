# Code read from zero - part "main" (IN PROGRESS)
(findings so far are being collected; the file is replaced at the end)
- Main.cpp: 1-801, 5735-7671, 7862-8660, 11541-18188 read
- MacKeys.mm: 1-210 read
Draft: MIDI export drops controllers (5791) / Max AI mute + solo not in undo (14634) / preview mute saved (6557, 12027) / bounce takes unselected clips between (6413) /
matched take 24 bit clips float (12115) / external editor lost on Cancel (15596) / Editors button not lit for audio editor (17589) / learn track saved (13518)
read too: MediaBrowser.h BrowserPreview.h BrowserIndex.h StartupWindow.h SettingsCore.h SettingsWindow.h SettingsCatalogue.h AudioDevicePanel.h PeakFiles.h PerfLog.h Stream.h bridge/* (all in full)
Draft: resetAll drops API key (SettingsCore 194) / export says exported always (Catalogue 441) / preview loops on after song stop (MediaBrowser 1282,1297) / startup search threads (StartupWindow 536) / frozen peaks live (Stream 718) / accept loop 3 s (Stream 441)
read too: RebuildSong.h StemSplitUI.h Neural.h NeuralModels.h MatchReference.h AutoFxDialog.h (in full)
Draft: Rebuild Track::Ptr over a thread (RebuildSong 401) / loadPreset loses the key (AutoFxDialog 1264) / refs[] raw Track* (MatchReference 48) / clips 2..n failing still mute or delete the original (RebuildSong 372) / basic pitch resample without filter (NeuralModels 421)

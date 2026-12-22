Screen check (2026-12-23). Before every build: `python3 tools/screencheck/screencheck.py "<app>" /tmp/sc` (about 8 minutes, Linux, xdotool, openbox, Xvfb, python-xlib).
Real mouse and keys on a project of 600 clips; after every action the screen is compared with the same window drawn again. DIFF = something did not
follow a change (pictures in the out dir: left as it was, right as it must be). "NOTHING CHANGED" = the action had no effect: look why.
Harmless: a status text or a tip that times out. Open: in the long run the windows after Settings do not open by key (they do in a short run).

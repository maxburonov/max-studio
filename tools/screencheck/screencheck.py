#!/usr/bin/env python3
"""Screen check (user 2026-12-23): real mouse and keys on the running app; after every action the screen is compared with the same
window drawn again from nothing. Where they differ, something was not drawn when it changed.
usage: screencheck.py <app binary> <out dir> [scene hook] [ready text]"""
import subprocess as sp, sys, time, os, signal, shutil
import numpy as np, cv2
app, out = sys.argv[1], sys.argv[2]
hook = sys.argv[3] if len(sys.argv) > 3 else 'checkscene'
ready = sys.argv[4] if len(sys.argv) > 4 else 'CHECKSCENE READY'
shutil.rmtree(out, ignore_errors=True); os.makedirs(out)
D = ':97'; env = dict(os.environ, DISPLAY=D, HOME='/tmp/schome', MAXSTUDIO_WINSIZE='1600x1000', MAXSTUDIO_THEME='dark', MAXSTUDIO_SHOT=hook)
shutil.rmtree('/tmp/schome', ignore_errors=True); os.makedirs('/tmp/schome')
xv = sp.Popen(['Xvfb', D, '-screen', '0', '1700x1060x24'], stdout=sp.DEVNULL, stderr=sp.DEVNULL); time.sleep(1.5)
here = os.path.dirname(os.path.abspath(__file__))
wm = sp.Popen(['openbox', '--config-file', here + '/openbox.xml'], env=env, stdout=sp.DEVNULL, stderr=sp.DEVNULL); time.sleep(1)      # (gives new windows the keyboard)
log = open(out + '/app.log', 'w'); ap = sp.Popen([app], env=env, stdout=log, stderr=sp.STDOUT)
def xd(*a): return sp.run(['xdotool', *map(str, a)], env=env, capture_output=True, text=True, timeout=20).stdout.strip()
def grab():
    r = sp.run(['import', '-window', 'root', '-depth', '8', 'bmp3:-'], env=env, capture_output=True, timeout=20).stdout
    return cv2.imdecode(np.frombuffer(r, np.uint8), cv2.IMREAD_COLOR)
def stop():
    for p in (ap, wm, xv):
        try: p.kill(); p.wait(5)
        except Exception: pass
OX, OY = 50, 30
def move(x, y): xd('mousemove', x + OX, y + OY)
def click(x, y, b=1, n=1, mods=()):
    move(x, y); time.sleep(.05)
    for m in mods: xd('keydown', m)
    xd('click', '--repeat', n, '--delay', 60, b)
    for m in mods: xd('keyup', m)
def drag(x0, y0, x1, y1, mods=(), steps=14):
    move(x0, y0); time.sleep(.05)
    for m in mods: xd('keydown', m)
    xd('mousedown', 1)
    for i in range(1, steps + 1): move(round(x0 + (x1 - x0) * i / steps), round(y0 + (y1 - y0) * i / steps)); time.sleep(.016)
    time.sleep(.05); xd('mouseup', 1)
    for m in mods: xd('keyup', m)
def key(k): xd('key', k)
def wheel(x, y, b, n, mods=()): click(x, y, b, n, mods)
def changed(x, y): m = cv2.absdiff(x, y).max(axis=2) > 25; m[OY + 268:OY + 960, OX + 1350:OX + 1600] = False; return int(m.sum())
results = []; last = None; noeffect = []
def windows(): return [w for w in xd('search', '--onlyvisible', '--name', '.').split() if w]
from Xlib import display as xdisplay, X
_xd = _cover = None
def redraw():
    # a window over everything for a moment: what was under it is asked to draw itself again (the keyboard stays where it is)
    global _xd, _cover
    if _cover is None:
        _xd = xdisplay.Display(D); sc = _xd.screen()
        _cover = sc.root.create_window(0, 0, 1700, 1060, 0, sc.root_depth, X.InputOutput, X.CopyFromParent, background_pixel=0x7F007F, override_redirect=1)
    _cover.map(); _cover.raise_window(); _xd.sync(); time.sleep(.12); _cover.unmap(); _xd.sync()
def check(name, act, wait=.7, same=False):
    global last
    if ap.poll() is not None: return
    act(); time.sleep(wait)
    park(); time.sleep(.45)
    LIVE = (slice(OY + 268, OY + 960), slice(OX + 1350, OX + 1600))       # (the master's meters and clock run all the time)
    a = grab(); redraw(); time.sleep(.6); park(); time.sleep(.25); b = grab()
    d = cv2.absdiff(a, b).max(axis=2) > 24; d[LIVE] = False
    for _ in range(3):                      # blinking things (solo, a text cursor), a status text that times out: only what stays different counts
        if d.sum() < 40: break
        a2 = grab(); redraw(); time.sleep(.75); park(); time.sleep(.25); b = grab()
        d &= cv2.absdiff(a, b).max(axis=2) > 24; d[LIVE] = False
    if d.sum() < 40: d[:] = False           # (edges of letters drawn twice)
    n, lab, st, _ = cv2.connectedComponentsWithStats(cv2.dilate(d.astype(np.uint8), np.ones((9, 9), np.uint8)))
    boxes = [tuple(int(v) for v in s[:4]) for s in st[1:]]
    results.append((name, int(d.sum()), boxes)); i = len(results)
    if last is not None and not same and changed(b, last) < 12: noeffect.append(f'{i:02d} {name}')
    last = b
    print(f'{"DIFF" if d.any() else "ok  "} {i:02d} {name}: {int(d.sum())} px' + (f'  {[(x-OX, y-OY, w, h) for x, y, w, h in boxes[:6]]}' if boxes else ''), flush=True)
    if d.any():
        m = np.hstack([a, b]); 
        for x, y, w, h in boxes:
            for off in (0, a.shape[1]): cv2.rectangle(m, (x + off - 2, y - 2), (x + off + w + 2, y + h + 2), (255, 0, 255), 1)
        cv2.imwrite(f'{out}/{i:02d}.png', m)
    else: cv2.imwrite(f'{out}/{i:02d}_ok.jpg', b)
def park(): move(1640 - OX, 1050 - OY)       # (outside the window: no hover)
try:
    t0 = time.time()
    while time.time() - t0 < 60 and ready not in open(out + '/app.log').read(): time.sleep(.5)
    time.sleep(3); click(1206, 351 + 62 * 2 + 36); exec(open(os.environ.get('ACTIONS') or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'actions.py')).read())
    bad = [r for r in results if r[1]]
    print('NOTHING CHANGED after: ' + '; '.join(noeffect))
    print(f'SCREENCHECK {len(results)} actions, {len(bad)} with parts not drawn' + ('' if ap.poll() is None else f', THE APP ENDED ({ap.poll()})'))
finally: stop()

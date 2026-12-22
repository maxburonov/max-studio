# (03:08 "it does not feel free") for each action: ms until the first pixel changes and until the last part of the window has followed
from Xlib import X as XX, display as xdisp
_d = xdisp.Display(D); _r = _d.screen().root
def fast(): return np.frombuffer(_r.get_image(OX, OY, 1600, 1000, XX.ZPixmap, 0xffffffff).data, np.uint8).reshape(1000, 1600, 4)[::2, ::2, :3].astype(np.int16)
ZONES = {'inspector': (0, 90, 236, 975), 'headers': (240, 350, 580, 965), 'clips': (581, 350, 1345, 965), 'ruler/global': (581, 90, 1345, 350), 'top': (0, 0, 1600, 90), 'master': (1350, 90, 1600, 975), 'status': (0, 975, 1600, 1000)}
def lag(name, act, secs=1.3):
    base = prev = fast(); t0 = time.time(); act(); t1 = time.time(); frames = []
    while time.time() - t0 < secs:
        g = fast(); t = time.time() - t0; ch = np.abs(g - prev).max(axis=2) > 24; prev = g
        for z, (x0, y0, x1, y1) in ZONES.items():
            if z not in ('master',) and ch[y0//2:y1//2, x0//2:x1//2].sum() > 3: frames.append((t, z))
    first = frames[0][0] * 1000 if frames else -1; last = {}
    for t, z in frames: last[z] = round(t * 1000)
    print(f'LAG {name:34s} sent {1000*(t1-t0):4.0f}  first {first:5.0f}  last {max(last.values()) if last else -1:5d}  {last}', flush=True)
L = lambda k: 351 + 62 * k + 31
click(1206, L(2) + 5); time.sleep(1)
def at(x, y): move(x, y); time.sleep(.4)
for r in range(2):
    at(696, L(2) + 12); lag('click a clip', lambda: xd('click', 1))
    at(896, L(4) + 12); lag('click a clip on another track', lambda: xd('click', 1))
    at(330, L(5) - 18); lag('click a track header', lambda: xd('click', 1))
    at(330, L(3) + 11); lag('mute button', lambda: xd('click', 1)); lag('mute button off', lambda: xd('click', 1))
    lag('next track by key', lambda: key('Down')); lag('mute by key', lambda: key('m')); lag('mute by key off', lambda: key('m'))
    lag('zoom in by key', lambda: key('h')); lag('zoom out by key', lambda: key('g'))
    at(900, 700); lag('wheel down one step', lambda: xd('click', 5)); lag('wheel up one step', lambda: xd('click', 4))
    lag('select all', lambda: key('ctrl+a')); at(1206, L(2) + 5); lag('select nothing', lambda: xd('click', 1))
    lag('mixer opens', lambda: key('F3')); lag('mixer closes', lambda: key('F3'))
    at(515, L(2) + 11); lag('play', lambda: key('space'), .8); lag('stop', lambda: key('space'))
    lag('undo', lambda: key('ctrl+z'))

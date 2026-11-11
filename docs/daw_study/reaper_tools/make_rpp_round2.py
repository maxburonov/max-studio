import uuid, sys
sys.path.insert(0,'/home/claude')
D="/Users/max/Music/Max Studio Test/DAW Study Reaper/in/"
def g(): return "{"+str(uuid.uuid4()).upper()+"}"
def item(f, length=1.0):
    return f"""    <ITEM
      POSITION 0
      LENGTH {length}
      LOOP 0
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN 1 0 1 -1
      SOFFS 0
      NAME "{f}"
      IGUID {g()}
      <SOURCE WAVE
        FILE "{D+f}"
      >
    >
"""
def track(name, f=None, vol=1.0, pan=0.0, extra="", length=1.0):
    tid=g()
    s=f"""  <TRACK {tid}
    NAME "{name}"
    VOLPAN {vol} {pan} -1 -1 1
    MUTESOLO 0 0 0
    IPHASE 0
    NCHAN 2
    FX 1
    TRACKID {tid}
    MAINSEND 1 0
    SEL 1
{extra}"""
    if f: s+=item(f,length)
    return s+"  >\n"
def hdr(pm,pl):
    return f"""<REAPER_PROJECT 0.1 "7.48/macOS-arm64" 0
  PANLAW {pl}
  PANMODE {pm}
  SAMPLERATE 48000 1 0
  TEMPO 120 4 4 0
  RENDER_FILE ""
  RENDER_PATTERN "$track"
  RENDER_FMT 0 2 48000
  RENDER_RANGE 1 0 0 18 1000
  RENDER_STEMS 3
  RENDER_DITHER 0
  <RENDER_CFG
    ZXZhdyAAAA==
  >
  MASTER_NCH 2 2
  MASTER_VOLUME 1 0 -1 -1 1
"""
DC="06_dc_0p5_4s_mono.wav"; ST="08_stereo_L1k_R2k_m12.wav"
PANS=[-1,-0.75,-0.5,-0.25,-0.1,0]
def panproj(pm,pl):
    T=[track(f"m{p:+.2f}",DC,pan=p) for p in PANS]+[track(f"s{p:+.2f}",ST,pan=p) for p in PANS]
    return hdr(pm,pl)+"".join(T)+">\n"
out={}
for pm in (3,5,6):
    out[f"p_pm{pm}_law0"]=panproj(pm,1)
for pm in (3,5):
    out[f"p_pm{pm}_lawm3"]=panproj(pm,0.70794578)
    out[f"p_pm{pm}_lawm6"]=panproj(pm,0.5)
# envelope project
def env(tag, a, b, shape, voltype=False, length=1.0):
    vt="\n      VOLTYPE 1" if voltype else ""
    return f"""    <{tag}
      EGUID {g()}
      ACT 1 -1{vt}
      VIS 1 1 1
      LANEHEIGHT 0 0
      ARM 1
      DEFSHAPE 0 -1 -1
      PT 0 {a} {shape}
      PT {length} {b} 0
    >
"""
T=[]
for sh in range(6):
    T.append(track(f"e amp sh{sh}",DC,extra=env("VOLENV2",1,0.25,sh),length=1.5))
T.append(track("e fader 1->0.001",DC,extra=env("VOLENV2",1,0.001,0,True),length=1.5))
T.append(track("e fader 2->0.25",DC,extra=env("VOLENV2",2,0.25,0,True),length=1.5))
T.append(track("e fader 1->0",DC,extra=env("VOLENV2",1,0,0,True),length=1.5))
T.append(track("e amp 1->0",DC,extra=env("VOLENV2",1,0,0),length=1.5))
out["e_env"]=hdr(5,1)+"".join(T)+">\n"
import os
os.makedirs("/mnt/user-data/outputs/daw_rpp2",exist_ok=True)
for k,v in out.items(): open(f"/mnt/user-data/outputs/daw_rpp2/{k}.rpp","w").write(v)
print(list(out))

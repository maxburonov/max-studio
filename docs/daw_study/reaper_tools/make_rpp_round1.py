import sys, uuid
D="/Users/max/Music/Max Studio Test/DAW Study Reaper/in/"
def g(): return "{"+str(uuid.uuid4()).upper()+"}"
def item(f, length=1.0, vol=1.0):
    return f"""    <ITEM
      POSITION 0
      LENGTH {length}
      LOOP 0
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN {vol} 0 1 -1
      SOFFS 0
      NAME "{f}"
      IGUID {g()}
      <SOURCE WAVE
        FILE "{D+f}"
      >
    >
"""
def track(name, f=None, vol=1.0, pan=0.0, extra="", length=1.0, mainsend=1):
    tid=g()
    s=f"""  <TRACK {tid}
    NAME "{name}"
    VOLPAN {vol} {pan} -1 -1 1
    MUTESOLO 0 0 0
    IPHASE 0
    NCHAN 2
    FX 1
    TRACKID {tid}
    MAINSEND {mainsend} 0
{extra}"""
    if f: s+=item(f,length)
    return s+"  >\n"
def proj(panmode, panlaw, name):
    T=[]
    DC="06_dc_0p5_4s_mono.wav"; ST="08_stereo_L1k_R2k_m12.wav"
    T.append(track("01 dc c",DC))
    T.append(track("02 dc L100",DC,pan=-1))
    T.append(track("03 dc L50",DC,pan=-0.5))
    T.append(track("04 dc R50",DC,pan=0.5))
    T.append(track("05 dc R100",DC,pan=1))
    T.append(track("06 st c",ST))
    T.append(track("07 st L100",ST,pan=-1))
    T.append(track("08 st L50",ST,pan=-0.5))
    T.append(track("09 dc vol0.5",DC,vol=0.5))
    T.append(track("10 dc vol2",DC,vol=2.0))
    T.append(track("11 sine+3",'07_sine1k_p3dBFS_float_2s.wav'))
    # 12 source for sends (index 11): vol 0.5, pan -0.5
    T.append(track("12 send src",DC,vol=0.5,pan=-0.5))
    for i,(nm,mode) in enumerate([("13 rcv postfader",0),("14 rcv preFX",1),("15 rcv postFX prefader",3)]):
        T.append(track(nm,None,extra=f"    AUXRECV 11 {mode} 1 0 0 0 0 0 0 -1:U 31 -1 ''\n"))
    # 16 volume envelope: 1.0 at 0 -> 0.25 at 1s (linear shape 0)
    env="""    <VOLENV2
      EGUID %s
      ACT 1 -1
      VIS 1 1 1
      LANEHEIGHT 0 0
      ARM 1
      DEFSHAPE 0 -1 -1
      PT 0 1 0
      PT 1 0.25 0
    >
""" % g()
    T.append(track("16 dc volenv 1->0.25", DC, extra=env, length=1.5))
    env2=env.replace("ACT 1 -1","ACT 1 -1\n      VOLTYPE 1")
    T.append(track("17 dc volenv faderscaled", DC, extra=env2.replace("EGUID {","EGUID {A"), length=1.5))
    # 18 pan envelope -1 -> +1 over 1 s
    penv="""    <PANENV2
      EGUID %s
      ACT 1 -1
      VIS 1 1 1
      LANEHEIGHT 0 0
      ARM 1
      DEFSHAPE 0 -1 -1
      PT 0 -1 0
      PT 1 1 0
    >
""" % g()
    T.append(track("18 dc panenv L->R", DC, extra=penv, length=1.5))
    return f"""<REAPER_PROJECT 0.1 "7.48/macOS-arm64" 0
  PANLAW {panlaw}
  PANMODE {panmode}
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
""" + "".join(T) + ">\n"
for pm,pl,nm in [(5,1,"t_pm5_law0"),(3,1,"t_pm3_law0"),(6,1,"t_pm6_law0"),(3,0.70794578,"t_pm3_lawm3"),(3,0.5,"t_pm3_lawm6")]:
    open(f"/mnt/user-data/outputs/daw_rpp/{nm}.rpp","w").write(proj(pm,pl,nm))
print("ok")

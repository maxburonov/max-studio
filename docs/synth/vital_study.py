# Vital preset study: reads .vitalbank (zip of json presets) and prints, per category (from the preset name), what is switched on and the typical
# envelope / filter / unison / effect settings in real units. Statistics only - presets are not copied.  usage: vital_study.py bank.vitalbank ...
import sys,zipfile,json,re,collections,statistics as st
CAT={'BS':'Bass','PD':'Pad','PL':'Pluck','LD':'Lead','SY':'Synth','SQ':'Seq','KY':'Keys','FX':'FX','AR':'Arp','CH':'Chord','ST':'Stab','BA':'Bass','KEY':'Keys','ARP':'Arp'}
def cat(name):
    m=re.search(r'-\s*([A-Z]{2,3})\s*-',name); return CAT.get(m.group(1),'Other') if m else 'Other'
def load(paths):
    out=[]
    for p in paths:
        z=zipfile.ZipFile(p)
        for n in z.namelist():
            if n.endswith('.vital'):
                try: j=json.loads(z.read(n)); out.append((n.split('/')[-1][:-6],j['settings']))
                except Exception: pass
    return out
q4=lambda v: v**4            # Vital stores envelope times as the 4th root of seconds
note2hz=lambda n: 8.1758*2**(n/12.0)
def med(v): v=sorted(v); return v[len(v)//2] if v else float('nan')
def main(paths):
    P=load(paths); by=collections.defaultdict(list)
    for n,s in P: by[cat(n)].append(s)
    print('presets',len(P),{k:len(v) for k,v in by.items()})
    def share(L,fn): return 100*sum(1 for s in L if fn(s))/len(L)
    for c,L in sorted(by.items(),key=lambda x:-len(x[1])):
        if len(L)<4: continue
        g=lambda k,d=0: [s.get(k,d) for s in L]
        print(f'\n== {c} ({len(L)})')
        print(f'  amp env: attack {med([q4(x) for x in g("env_1_attack")])*1000:.0f} ms, decay {med([q4(x) for x in g("env_1_decay")]):.2f} s, sustain {med(g("env_1_sustain")):.2f}, release {med([q4(x) for x in g("env_1_release")]):.2f} s')
        on=[s for s in L if s.get('filter_1_on',0)>0]
        if on: print(f'  filter 1 on {100*len(on)/len(L):.0f}%: cutoff {note2hz(med([s["filter_1_cutoff"] for s in on])):.0f} Hz, resonance {med([s["filter_1_resonance"] for s in on]):.2f}, drive {med([s.get("filter_1_drive",0) for s in on]):.1f} dB, key track {med([s.get("filter_1_keytrack",0) for s in on]):.2f}; models {dict(collections.Counter(int(s.get("filter_1_model",0)) for s in on))}')
        print(f'  filter 2 on {share(L,lambda s:s.get("filter_2_on",0)>0):.0f}%')
        for o in (1,2,3):
            a=[s for s in L if s.get(f'osc_{o}_on',0)>0]
            if a: print(f'  osc {o} on {100*len(a)/len(L):.0f}%: unison voices {med([s.get(f"osc_{o}_unison_voices",1) for s in a]):.0f}, detune {med([s.get(f"osc_{o}_unison_detune",0) for s in a]):.2f}, stereo spread {med([s.get(f"osc_{o}_stereo_spread",0) for s in a]):.2f}, level {med([s.get(f"osc_{o}_level",0) for s in a]):.2f}, transpose {med([s.get(f"osc_{o}_transpose",0) for s in a]):.0f}')
        print('  effects on: '+', '.join(f'{k} {share(L,lambda s,k=k:s.get(k+"_on",0)>0):.0f}%' for k in ('chorus','delay','reverb','distortion','compressor','eq','phaser','flanger','filter_fx')))
        for k in ('chorus','delay','reverb'):
            a=[s[k+'_dry_wet'] for s in L if s.get(k+'_on',0)>0 and k+'_dry_wet' in s]
            if a: print(f'    {k} mix when on: {med(a):.2f}')
        a=[s for s in L if s.get('reverb_on',0)>0]
        if a: print(f'    reverb: decay(raw) {med([s.get("reverb_decay_time",0) for s in a]):.2f}, size {med([s.get("reverb_size",0) for s in a]):.2f}, high-shelf cut {note2hz(med([s.get("reverb_high_shelf_cutoff",90) for s in a])):.0f} Hz gain {med([s.get("reverb_high_shelf_gain",0) for s in a]):.1f} dB, pre low cut {note2hz(med([s.get("reverb_pre_low_cutoff",0) for s in a])):.0f} Hz')
        a=[s for s in L if s.get('eq_on',0)>0]
        if a: print(f'    eq: low {med([s.get("eq_low_gain",0) for s in a]):.1f} dB, band {med([s.get("eq_band_gain",0) for s in a]):.1f} dB, high {med([s.get("eq_high_gain",0) for s in a]):.1f} dB')
        print(f'  voices: polyphony {med(g("polyphony",8)):.0f}, legato {share(L,lambda s:s.get("legato",0)>0):.0f}%, portamento {share(L,lambda s:s.get("portamento_time",-10)>-9):.0f}%, velocity track {med(g("velocity_track",0)):.2f}, stereo routing {med(g("stereo_routing",1)):.2f}')
        print(f'  modulation connections in use: {med([sum(1 for m in s.get("modulations",[]) if m.get("source") and m.get("destination")) for s in L]):.0f}; most used sources {dict(collections.Counter(m.get("source") for s in L for m in s.get("modulations",[]) if m.get("source")).most_common(5))}')
        print(f'    most used destinations {dict(collections.Counter(m.get("destination") for s in L for m in s.get("modulations",[]) if m.get("destination")).most_common(8))}')
if __name__=='__main__': main(sys.argv[1:])

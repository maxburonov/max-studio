# A standard MIDI file -> "start_s length_s note" lines for synthdemo's "events" mode.  usage: mid2events.py in.mid out.txt [bpm]
import sys,struct
def vlq(d,i):
    v=0
    while True:
        b=d[i];i+=1;v=(v<<7)|(b&0x7f)
        if not b&0x80:return v,i
def main(src,dst,bpm=None):
    d=open(src,'rb').read(); div=struct.unpack('>H',d[12:14])[0]; i=14; notes=[]; tempo=500000
    while True:
        i=d.find(b'MTrk',i)
        if i<0: break
        n=struct.unpack('>I',d[i+4:i+8])[0]; j=i+8; end=j+n; i=end; t=0; st=0; on={}
        while j<end:
            dv,j=vlq(d,j); t+=dv; b=d[j]
            if b==0xFF:
                ty=d[j+1]; ln,k=vlq(d,j+2)
                if ty==0x51: tempo=int.from_bytes(d[k:k+3],'big')
                j=k+ln; continue
            if b in (0xF0,0xF7): ln,k=vlq(d,j+1); j=k+ln; continue
            if b&0x80: st=b; j+=1
            hi=st&0xF0; a=d[j]; c=d[j+1] if hi not in (0xC0,0xD0) else 0; j+=1 if hi in (0xC0,0xD0) else 2
            if hi==0x90 and c>0: on[a]=t
            elif hi==0x80 or (hi==0x90 and c==0):
                if a in on: notes.append((on.pop(a),t,a))
    spt=(60.0/float(bpm) if bpm else tempo/1e6)/div
    notes.sort()
    with open(dst,'w') as f:
        for a,b,n in notes: f.write(f'{a*spt:.4f} {max(0.02,(b-a)*spt):.4f} {n}\n')
    return len(notes)
if __name__=='__main__': print(main(sys.argv[1],sys.argv[2],sys.argv[3] if len(sys.argv)>3 else None))

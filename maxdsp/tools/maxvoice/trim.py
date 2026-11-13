# cut the empty parts of a vocal: leading / trailing silence, and gaps longer than 0.4 s shortened to 0.15 s (10 ms fades)
import numpy as np,subprocess,json,sys
src,dst=sys.argv[1],sys.argv[2]
info=json.loads(subprocess.run(['ffprobe','-v','error','-show_entries','stream=sample_rate,channels,codec_name','-of','json',src],capture_output=True,text=True).stdout)['streams'][0]
sr=int(info['sample_rate']); ch=int(info['channels']); codec=info['codec_name']
x=np.frombuffer(subprocess.run(['ffmpeg','-loglevel','error','-i',src,'-f','f32le','-'],capture_output=True).stdout,np.float32).reshape(-1,ch)
m=np.abs(x).max(1); hop=int(.01*sr); n=len(m)//hop
lv=20*np.log10(np.sqrt(np.mean((x[:n*hop].reshape(n,hop,ch)**2),axis=(1,2)))+1e-12)
thr=max(lv.max()-45,-60)            # silence: 45 dB under the loudest 10 ms, at most -60 dBFS
act=lv>thr
# hold 60 ms around voice so breaths / consonant tails stay
k=6; a=np.convolve(act.astype(int),np.ones(2*k+1,int),'same')>0
keep=np.zeros(n,bool); i=0
while i<n:
    j=i
    while j<n and a[j]==a[i]: j+=1
    if a[i]: keep[i:j]=True
    else:
        L=j-i
        if i==0 or j==n: pass                                  # leading / trailing: drop
        elif L*0.01<=0.4: keep[i:j]=True                       # short gaps stay
        else: keep[i:i+7]=True; keep[j-8:j]=True               # long gap -> 0.15 s
    i=j
segs=[];i=0
while i<n:
    if keep[i]:
        j=i
        while j<n and keep[j]: j+=1
        segs.append((i*hop,j*hop)); i=j
    else: i+=1
f=int(.01*sr); out=[]
for s,e in segs:
    y=x[s:e].copy()
    if len(y)>2*f: r=np.linspace(0,1,f)[:,None]; y[:f]*=r; y[-f:]*=r[::-1]
    out.append(y)
y=np.concatenate(out)
fmt={'pcm_s16le':'pcm_s16le','pcm_s24le':'pcm_s24le','pcm_f32le':'pcm_s24le'}[codec]   # float written as 24-bit (size limit)
subprocess.run(['ffmpeg','-loglevel','error','-y','-f','f32le','-ar',str(sr),'-ac',str(ch),'-i','-','-c:a',fmt,dst],input=np.ascontiguousarray(y,np.float32).tobytes(),check=True)
print(f'{src.split("/")[-1]}: {len(x)/sr:.1f} s -> {len(y)/sr:.1f} s ({len(segs)} parts), {codec} -> {fmt}')

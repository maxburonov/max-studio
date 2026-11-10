import numpy as np, struct
def rd(f):
    b=open(f,'rb').read(); assert b[:4]==b'RIFF'
    i=12; fmt=None
    while i<len(b):
        cid=b[i:i+4]; n=struct.unpack('<I',b[i+4:i+8])[0]
        if cid==b'fmt ': fmt=struct.unpack('<HHIIHH',b[i+8:i+24])
        if cid==b'data': data=b[i+8:i+8+n]; break
        i+=8+n+(n&1)
    tag,ch,sr,_,_,bits=fmt
    if tag==3 or (tag==0xFFFE and bits==32): x=np.frombuffer(data,'<f4')
    elif bits==16: x=np.frombuffer(data,'<i2')/32768.
    elif bits==24:
        a=np.frombuffer(data,np.uint8).reshape(-1,3).astype(np.int32); x=(a[:,0]|(a[:,1]<<8)|(a[:,2]<<16)); x=np.where(x>=1<<23,x-(1<<24),x)/float(1<<23)
    else: x=np.frombuffer(data,'<i4')/2**31
    return x.reshape(-1,ch).astype(np.float64), sr

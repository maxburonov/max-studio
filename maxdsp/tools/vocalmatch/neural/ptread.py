# Reads a PyTorch .pt checkpoint WITHOUT running its pickle: a small opcode interpreter that only builds plain data
# (dicts, lists, numbers, strings). Calls (REDUCE) become tagged tuples; tensor records become numpy arrays.
import zipfile, pickletools, numpy as np
DT={'FloatStorage':np.float32,'HalfStorage':np.float16,'DoubleStorage':np.float64,'LongStorage':np.int64,'IntStorage':np.int32,'BoolStorage':np.bool_,'ByteStorage':np.uint8}
def read(path):
    z=zipfile.ZipFile(path); names=z.namelist()
    pk=[n for n in names if n.endswith('/data.pkl')][0]; root=pk[:-len('data.pkl')]
    data=z.read(pk)
    st=[]; memo={}; marks=[]
    def poptomark():
        m=marks.pop(); items=st[m:]; del st[m:]; return items
    for op,arg,pos in pickletools.genops(data):
        n=op.name
        if n in ('PROTO','FRAME'): continue
        elif n=='EMPTY_DICT': st.append({})
        elif n=='EMPTY_LIST': st.append([])
        elif n=='EMPTY_TUPLE': st.append(())
        elif n=='MARK': marks.append(len(st))
        elif n in ('BINUNICODE','SHORT_BINUNICODE','UNICODE','BININT','BININT1','BININT2','LONG1','BINFLOAT','SHORT_BINBYTES','BINBYTES','INT','LONG','FLOAT'): st.append(arg)
        elif n=='NEWTRUE': st.append(True)
        elif n=='NEWFALSE': st.append(False)
        elif n=='NONE': st.append(None)
        elif n=='TUPLE': st.append(tuple(poptomark()))
        elif n=='TUPLE1': st[-1:]=[(st[-1],)]
        elif n=='TUPLE2': st[-2:]=[tuple(st[-2:])]
        elif n=='TUPLE3': st[-3:]=[tuple(st[-3:])]
        elif n in ('BINPUT','LONG_BINPUT','PUT'): memo[arg]=st[-1]
        elif n=='MEMOIZE': memo[len(memo)]=st[-1]
        elif n in ('BINGET','LONG_BINGET','GET'): st.append(memo[arg])
        elif n=='GLOBAL': mod,name=arg.split(' ',1); st.append(('G',mod,name))
        elif n=='STACK_GLOBAL': name=st.pop(); mod=st.pop(); st.append(('G',mod,name))
        elif n=='BINPERSID': st.append(('P',st.pop()))
        elif n=='REDUCE':
            a=st.pop(); f=st.pop()
            st.append({} if f==('G','collections','OrderedDict') and a==() else ('R',f,a))
        elif n=='NEWOBJ': a=st.pop(); c=st.pop(); st.append(('R',c,a))
        elif n=='BUILD':
            s=st.pop()
            if not isinstance(st[-1],dict): st[-1]=('B',st[-1],s)
        elif n=='SETITEM': v=st.pop(); k=st.pop(); st[-1][k]=v
        elif n=='SETITEMS':
            it=poptomark(); d=st[-1]
            for i in range(0,len(it),2): d[it[i]]=it[i+1]
        elif n=='APPEND': v=st.pop(); st[-1].append(v)
        elif n=='APPENDS': it=poptomark(); st[-1].extend(it)
        elif n=='DICT': it=poptomark(); st.append({it[i]:it[i+1] for i in range(0,len(it),2)})
        elif n=='LIST': st.append(list(poptomark()))
        elif n=='STOP': break
        else: raise ValueError('opcode not handled: '+n)
    obj=st[-1]
    cache={}
    def conv(o):
        if isinstance(o,tuple) and len(o)==3 and o[0]=='R' and isinstance(o[1],tuple) and o[1][0]=='G':
            fn=o[1][1]+'.'+o[1][2]; a=o[2]
            if fn=='torch._utils._rebuild_tensor_v2':
                p=a[0]; assert p[0]=='P'; _,stype,key,loc,numel=p[1]
                dt=DT[stype[2]]
                if key not in cache: cache[key]=np.frombuffer(z.read(root+'data/'+key),dtype=dt)
                buf=cache[key]; off,size,stride=a[1],a[2],a[3]
                if len(size)==0: return buf[off].copy()
                return np.lib.stride_tricks.as_strided(buf[off:],shape=size,strides=[s*buf.itemsize for s in stride]).copy()
            if fn=='torch._utils._rebuild_parameter': return conv(a[0])
            if fn=='collections.OrderedDict': return dict(a[0]) if a else {}
            return ('call',fn,conv(a))
        if isinstance(o,tuple) and len(o)==3 and o[0]=='B': return conv(o[1]) if not isinstance(o[2],dict) else ({**conv(o[1]),**{k:conv(v) for k,v in o[2].items()}} if isinstance(conv(o[1]),dict) else conv(o[1]))
        if isinstance(o,dict): return {k:conv(v) for k,v in o.items()}
        if isinstance(o,list): return [conv(v) for v in o]
        if isinstance(o,tuple): return tuple(conv(v) for v in o)
        return o
    return conv(obj)

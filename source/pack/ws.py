# ws.py PID: what a process really keeps in RAM: program files, mapped files, own memory; the largest program files and own regions
import ctypes as C, ctypes.wintypes as W, sys, collections, os
k=C.WinDLL('kernel32',use_last_error=True); ps=C.WinDLL('psapi',use_last_error=True); pid=int(sys.argv[1])
class MBI(C.Structure): _fields_=[('Base',C.c_uint64),('Alloc',C.c_uint64),('AProt',W.DWORD),('Part',W.WORD),('Size',C.c_uint64),('State',W.DWORD),('Prot',W.DWORD),('Type',W.DWORD)]
class WSE(C.Structure): _fields_=[('Va',C.c_uint64),('Attr',C.c_uint64)]
k.OpenProcess.restype=W.HANDLE; h=k.OpenProcess(0x0400|0x0010,False,pid); k.VirtualQueryEx.argtypes=[W.HANDLE,C.c_uint64,C.POINTER(MBI),C.c_size_t]; k.VirtualQueryEx.restype=C.c_size_t
ps.QueryWorkingSetEx.argtypes=[W.HANDLE,C.c_void_p,W.DWORD]; ps.GetMappedFileNameW.argtypes=[W.HANDLE,C.c_uint64,W.LPWSTR,W.DWORD]
a=0; T=collections.Counter(); R=collections.Counter(); F=collections.Counter(); G=collections.Counter(); GR=collections.Counter(); m=MBI(); names={0x1000000:'program files',0x40000:'mapped files',0x20000:'own memory'}
while k.VirtualQueryEx(h,a,C.byref(m),C.sizeof(m)):
    if m.State==0x1000:
        n=m.Size//4096; t=names.get(m.Type,'?'); T[t]+=m.Size; res=0; i=0
        while i<n:
            c=min(n-i,65536); A=(WSE*c)()
            for j in range(c): A[j].Va=m.Base+(i+j)*4096
            ps.QueryWorkingSetEx(h,A,C.sizeof(A)); res+=sum(1 for e in A if e.Attr&1); i+=c
        R[t]+=res*4096
        if t!='own memory':
            b=C.create_unicode_buffer(400); ps.GetMappedFileNameW(h,m.Base,b,400); F[os.path.basename(b.value) or '(no name: shared with the graphics driver)']+=res*4096
        else: s='write-combined' if m.Prot&0x400 else 'executable' if m.Prot&0xf0 else 'normal'; G[s]+=m.Size; GR[s]+=res*4096
    a=m.Base+m.Size
print('WS', '; '.join(f'{t}: {R[t]/2**20:.0f} MB in RAM of {T[t]/2**20:.0f}' for t in T)); print('WS own', '; '.join(f'{s}: {GR[s]/2**20:.0f} of {G[s]/2**20:.0f}' for s in G)); print('WS files', '; '.join(f'{n} {v/2**20:.0f}' for n,v in F.most_common(14)))

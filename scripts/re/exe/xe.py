# research helper: strings -> references -> functions -> disassembly with names of strings and imports
import sys,struct,bisect,re,numpy as np,pefile,capstone,pickle,os
D=open(os.environ.get('X4EXE','X4.exe'),'rb').read(); pe=pefile.PE(data=D,fast_load=True); B=pe.OPTIONAL_HEADER.ImageBase
S=[(s.VirtualAddress,s.Misc_VirtualSize,s.PointerToRawData,s.SizeOfRawData,s.Name.rstrip(b'\0')) for s in pe.sections]
def off(r):
    for v,vs,p,rs,n in S:
        if v<=r<v+rs: return p+r-v
def rva(o):
    for v,vs,p,rs,n in S:
        if p<=o<p+rs: return v+o-p
T=S[0]; pd=[s for s in S if s[4]==b'.pdata'][0]
F=np.frombuffer(D[pd[2]:pd[2]+pd[1]//12*12],dtype='<u4').reshape(-1,3); F=F[F[:,0]>0]
starts=F[:,0].tolist()
def chain(i):   # chained unwind info -> the function it belongs to
    for _ in range(9):
        o=off(int(F[i][2]))
        if o is None or not (D[o]>>3)&4: return i
        n=D[o+2]; q=o+4+2*((n+1)&~1); b=struct.unpack_from('<I',D,q)[0]; i=bisect.bisect_right(starts,b)-1
    return i
def func(r):
    i=bisect.bisect_right(starts,r)-1
    if i<0 or r>=F[i][1]: return None
    return int(F[chain(i)][0])
def parts(f):
    out=[]; i=bisect.bisect_right(starts,f)-1
    while i<len(F) and (int(F[i][0])==f or (chain(i)<i and int(F[chain(i)][0])==f)): out.append((int(F[i][0]),int(F[i][1]))); i+=1
    return out
code=np.frombuffer(D,dtype=np.uint8,count=T[3],offset=T[2])
_t=None
def table():
    global _t
    if _t is None:
        n=len(code)-4; d=(code[:n].astype(np.uint32)|code[1:n+1].astype(np.uint32)<<8|code[2:n+2].astype(np.uint32)<<16|code[3:n+3].astype(np.uint32)<<24).astype(np.int32)
        _t=(np.arange(n,dtype=np.int64)+T[0]+4+d)
    return _t
def refs(r): return [int(x)+T[0] for x in np.nonzero(table()==r)[0]]
def strings(pat):
    return [(rva(m.start()),m.group()) for m in re.finditer(pat,D) if rva(m.start())]
imps={}
pe.parse_data_directories([1])
for d in pe.DIRECTORY_ENTRY_IMPORT:
    for i in d.imports: imps[i.address-B]=(i.name or b'#').decode()
def name(r):
    if r in imps: return imps[r]
    o=off(r)
    if o is None or r<T[0]+T[1]: return ''
    s=D[o:o+90].split(b'\0')[0]
    return repr(s.decode('latin1')) if len(s)>=2 and all(32<=c<127 or c in(9,10) for c in s) else ''
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64); md.detail=False
def dis(f,limit=100000):
    n=0
    for a,b in parts(f) or [(f,f+400)]:
        for i in md.disasm(D[off(a):off(b)],a):
            n+=1
            if n>limit: return
            t=''
            m=re.search(r'rip ([+-]) 0x([0-9a-f]+)',i.op_str)
            if m: g=i.address+i.size+int(m[2],16)*(1 if m[1]=='+' else -1); t=f'  ; {g:x} {name(g)}'
            print(f'{i.address:x} {i.mnemonic} {i.op_str}{t}')
if __name__=='__main__':
    c=sys.argv[1]
    if c=='s':
        for p in sys.argv[2:]:
            for r,s in strings(p.encode()):
                print(f'{r:x} {s[:120]!r}',' '.join(f'{func(x) or 0:x}@{x:x}' for x in refs(r)[:12]))
    elif c=='d': dis(int(sys.argv[2],16),int(sys.argv[3]) if len(sys.argv)>3 else 100000)
    elif c=='x': print(' '.join(f'{func(x) or 0:x}@{x:x}' for x in refs(int(sys.argv[2],16))[:60]))
    elif c=='n':   # strings and calls of a function, in order
        import io,contextlib
        b=io.StringIO()
        with contextlib.redirect_stdout(b): dis(int(sys.argv[2],16))
        for l in b.getvalue().splitlines():
            if "'" in l or '"' in l or ' call ' in l: print(l)

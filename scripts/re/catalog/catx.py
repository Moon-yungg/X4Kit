import sys, os, re
def read_cat(cat):
    out=[]; off=0
    for line in open(cat, encoding='utf-8', errors='replace'):
        line=line.rstrip('\r\n')
        if not line: continue
        p=line.rsplit(' ',3)
        path,size,ts,md5=p[0],int(p[1]),int(p[2]),p[3]
        out.append((path,off,size)); off+=size
    return out
def main():
    cmd=sys.argv[1]; cat=sys.argv[2]
    ents=read_cat(cat)
    if cmd=='ls':
        pat=re.compile(sys.argv[3]) if len(sys.argv)>3 else None
        for p,o,s in ents:
            if not pat or pat.search(p): print(s,p)
    elif cmd=='x':
        pat=re.compile(sys.argv[3]); outdir=sys.argv[4]
        dat=cat[:-4]+'.dat'
        with open(dat,'rb') as f:
            for p,o,s in ents:
                if pat.search(p):
                    f.seek(o); b=f.read(s)
                    d=os.path.join(outdir,p); os.makedirs(os.path.dirname(d),exist_ok=True)
                    open(d,'wb').write(b)
main()

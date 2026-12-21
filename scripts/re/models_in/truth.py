import os,re,sys
sys.path.insert(0,"src")
def rd(p): return {l.split("\t")[0]:l.rstrip("\n").split("\t") for l in open(p,encoding="utf8")}
u,a=rd("ufbx-on-ufbx.tsv"),rd("assimp-on-ufbx.tsv")
def box_obj(p):
    lo=[1e30]*3;hi=[-1e30]*3;n=0
    for l in open(p,encoding="utf8",errors="replace"):
        if l.startswith("v "):
            v=[float(x) for x in l.split()[1:4]]; n+=1
            for i in range(3): lo[i]=min(lo[i],v[i]);hi[i]=max(hi[i],v[i])
    return lo+hi
st={"ufbx":[0,0],"assimp":[0,0]};bad=[]
for k in u:
    base=re.sub(r"_\d{4}_(ascii|binary)\.fbx$","",k)
    o=base+".obj"
    if not os.path.exists(o): continue
    if a.get(k,["","0"])[1]!="1" or u[k][1]!="1": continue
    t=box_obj(o)
    if "#ufbx:" in open(o,encoding="utf8",errors="replace").read(3000): 
        pass
    size=max(1e-9,max(t[i+3]-t[i] for i in range(3)))
    for n,d in (("ufbx",u),("assimp",a)):
        try: b=[float(x) for x in d[k][12].split()]
        except: continue
        sz=max(1e-12,max(b[i+3]-b[i] for i in range(3)))
        # extents in proportion and centre: independent of the reference's unit
        best=min(max(abs(b[i]*s-t[i]) for i in range(6))/size for s in (1,100,39.3701,1/0.3048,1000,10))
        ok=best<0.01; st[n][not ok]+=1
        if not ok: bad.append((n,os.path.basename(k),round(best,3)))
print(st); names={}
for n,k,b in bad: names.setdefault(k,[]).append((n,b))
for k,v in names.items(): print(k,v)

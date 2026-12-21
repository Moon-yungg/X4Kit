import collections,re
def rd(p):
    d={}
    for l in open(p,encoding="utf8"):
        f=l.rstrip("\n").split("\t"); d[f[0]]=f
    return d
def num(f):
    try: return float(f[11]),[float(x) for x in f[12].split()]
    except Exception: return None
for l in ("ufbx","assimp"):
    u,a=rd(f"ufbx-on-{l}.tsv"),rd(f"assimp-on-{l}.tsv")
    why=collections.Counter(); same=diff=0; ex=[]
    ver=collections.Counter()
    for k in u:
        x,y=u[k],a.get(k)
        n=k.split("/")[-1]; m=re.search(r"_(\d{4})_(ascii|binary)",n)
        if x[1]=="1" and (not y or y[1]!="1"):
            why[(y[-1] if y else "none")[:110]]+=1
            if m: ver[m.group(1)+" "+m.group(2)]+=1
        if y and x[1]=="1" and y[1]=="1":
            p,q=num(x),num(y)
            if (x[3]==y[3]=="0") or not p or not q: continue
            s=max(1e-6,max(abs(v) for v in p[1])) if p[1][0]<1e29 else 1
            ok=x[3]==y[3] and all(abs(i-j)<0.002*s for i,j in zip(p[1],q[1])) and abs(p[0]-q[0])<=0.01*max(p[0],1e-9)
            same+=ok; diff+=not ok
            if not ok: ex.append((n[:60],x[3],y[3],x[11],y[11],x[12],y[12]))
        if x[1]!="1" and y and y[1]=="1": print("only assimp:",n,x[-1])
    print(l,"same",same,"different",diff); 
    for w in why.most_common(12): print("  assimp fails:",w)
    print("  ",ver.most_common(20))
    for e in ex[:45]: print("  ",*e,sep=" | ")

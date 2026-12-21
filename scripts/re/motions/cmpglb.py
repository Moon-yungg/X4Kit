import json,struct,sys,numpy as np
def load(p):
    d=open(p,'rb').read();n,=struct.unpack_from('<I',d,12);j=json.loads(d[20:20+n]);b=d[20+n+8:]
    def acc(i):
        a=j['accessors'][i];v=j['bufferViews'][a['bufferView']];c={'SCALAR':1,'VEC3':3,'VEC4':4,'MAT4':16}[a['type']]
        return np.frombuffer(b,'<f4',a['count']*c,v.get('byteOffset',0)+a.get('byteOffset',0)).reshape(-1,c)
    return j,acc
def qm(q):
    x,y,z,w=q/np.linalg.norm(q);return np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
def pos(p,times):
    j,acc=load(p);N=j['nodes'];par=[-1]*len(N)
    for i,n in enumerate(N):
        for c in n.get('children',[]):par[c]=i
    ch={}
    a=j['animations'][0]
    for c in a['channels']:
        s=a['samplers'][c['sampler']];ch[(c['target']['node'],c['target']['path'])]=(acc(s['input'])[:,0],acc(s['output']))
    out=[]
    for t in times:
        G={}
        def g(i):
            if i in G:return G[i]
            n=N[i];q=np.array(n.get('rotation',[0,0,0,1]),float);x=np.array(n.get('translation',[0,0,0]),float)
            for path in('rotation','translation'):
                if (i,path) in ch:
                    T,V=ch[(i,path)];k=np.searchsorted(T,t,side='right')-1;k=max(0,min(k,len(T)-1));v=V[k]
                    if k+1<len(T):
                        f=np.clip((t-T[k])/(T[k+1]-T[k]),0,1);w=V[k+1]
                        if path=='rotation' and v@w<0:w=-w
                        v=v*(1-f)+w*f
                    if path=='rotation':q=v
                    else:x=v
            M=np.eye(4);M[:3,:3]=qm(q)*np.array(n.get('scale',[1,1,1]));M[:3,3]=x
            G[i]=M if par[i]<0 else g(par[i])@M;return G[i]
        out.append({N[i].get('name','').lower():g(i) for i in range(len(N)) if 'mesh' not in N[i]})
    return out
if __name__=='__main__':
    T=np.linspace(0,float(sys.argv[3]) if len(sys.argv)>3 else 1.1,34);A=pos(sys.argv[1],T);B=pos(sys.argv[2],T)
    L=[('l upperarm','l forearm'),('l forearm','l hand'),('r upperarm','r forearm'),('l thigh','l calf'),('l calf','l foot'),('r thigh','r calf'),('r calf','r foot'),('l foot','l toe0'),('spine','spine2'),('spine2','neck'),('l hand','l finger2')]
    for a,b in L:
        a,b='bip01 '+a,'bip01 '+b;e=[]
        for x,y in zip(A,B):
            u=x[b][:3,3]-x[a][:3,3];v=y[b][:3,3]-y[a][:3,3];e.append(np.degrees(np.arccos(np.clip(u@v/np.linalg.norm(u)/np.linalg.norm(v),-1,1))))
        print(f'{a:20s} direction off by mean {np.mean(e):.2f} max {np.max(e):.2f} deg')
    for n in('pelvis','head','l foot','r foot','l toe0','l hand'):
        n='bip01 '+n;e=[np.linalg.norm(x[n][:3,3]-y[n][:3,3])*100 for x,y in zip(A,B)];r=[]
        for x,y in zip(A,B):
            D=x[n][:3,:3].T@y[n][:3,:3];r.append(np.degrees(np.arccos(np.clip((np.trace(D)-1)/2,-1,1))))
        print(f'{n:14s} place off mean {np.mean(e):.2f} max {np.max(e):.2f} cm, turn mean {np.mean(r):.2f} max {np.max(r):.2f} deg')
    # planted feet
    for name,X in(('game',A),('ours',B)):
        for f in('bip01 l toe0','bip01 r toe0'):
            P=np.array([x[f][:3,3] for x in X]);v=np.linalg.norm(np.diff(P,axis=0),axis=1)/np.diff(T)*100;print(name,f,'speed cm/s, slowest third mean',round(float(np.sort(v)[:11].mean()),1),'lowest y',round(P[:,1].min()*100,1))

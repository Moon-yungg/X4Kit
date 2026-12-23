"""Reads the scene tree the game ships beside each presentation (COLLADA). dae.py <file.dae> [depth]"""
import sys, xml.etree.ElementTree as ET
MAT={}
N='{http://www.collada.org/2005/11/COLLADASchema}'
def floats(e): return [float(x) for x in (e.text or '').split()]
class Node:
    def __init__(s,e,parent=None):
        s.name=e.get('name') or e.get('id'); s.id=e.get('id'); s.parent=parent; s.attrs={}; s.mats=[]; s.geom=None
        s.pos=[0,0,0]; s.scale=[1,1,1]; s.rot=[0,0,0]; s.type='node'; s.kids=[]
        for c in e:
            t=c.tag.replace(N,'')
            if t=='translate': s.pos=floats(c)
            elif t=='scale': s.scale=floats(c)
            elif t=='rotate': s.rot['XYZ'.index(c.get('sid','rotX')[3])]=floats(c)[3]
            elif t=='instance_geometry':
                s.type='model'; s.geom=c.get('url')[1:]
                s.mats=[MAT.get(m.get('target')[1:],m.get('symbol')) for m in c.iter(N+'instance_material')]
            elif t=='extra':
                for x in c.iter():
                    if len(x)==0 and x.text and x.text.strip(): s.attrs[x.tag.replace(N,'')]=x.text.strip()
                if s.attrs.get('AKType')=='AKText': s.type='text'
            elif t=='node': s.kids.append(Node(c,s))
    def walk(s):
        yield s
        for k in s.kids: yield from k.walk()
def load(p):
    r=ET.parse(p).getroot(); MAT.clear(); MAT.update({m.get('id'):m.get('name') for m in r.iter(N+'material')}); vs=r.find(f'{N}library_visual_scenes/{N}visual_scene'); return Node(vs),r
def show(n,d,mx):
    if d>mx: return
    a=n.attrs; ex=f" '{a.get('textstring','')}' {a.get('font')} {a.get('textsize')}" if n.type=='text' else ''
    print('  '*d+f"{n.name} [{n.type}] pos={[round(x,1) for x in n.pos]} scale={[round(x,2) for x in n.scale]} rot={[round(x) for x in n.rot]}{ex} {n.mats or ''}")
    for k in n.kids: show(k,d+1,mx)
if __name__=='__main__':
    n,r=load(sys.argv[1]); show(n,0,int(sys.argv[2]) if len(sys.argv)>2 else 3)
    print({c.tag.replace(N,''):len(c) for c in r})

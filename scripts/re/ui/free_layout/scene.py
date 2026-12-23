"""Stand-in for the game's scene engine (getElement, setAttribute, clone, goToSlide ...), built from the scene tree the
game ships beside each presentation (.dae). Unknown names and attributes are errors, so scripts are really checked."""
import sys, itertools
from pathlib import Path
import dae
NUM = {'position', 'scale', 'rotation', 'textcolor', 'diffuse'}
class El:
    ids = itertools.count(1)
    def __init__(s, name, typ, parent):
        s.name, s.type, s.parent, s.kids, s.a, s.slide, s.eid = name, typ, parent, [], {}, None, next(El.ids)
        if parent: parent.kids.append(s)
def build(n, parent=None):
    e = El(n.name, n.type, parent)
    for i, x in enumerate('xyz'):
        e.a['position.' + x], e.a['scale.' + x], e.a['rotation.' + x] = n.pos[i], n.scale[i], n.rot[i]
    e.a['opacity'] = 100.0; e.a['visible'] = 1
    if n.type == 'text':
        t = n.attrs; c = [float(v) for v in t.get('textcolor', '1 1 1 1').split()]
        e.a.update({'textstring': t.get('textstring', ''), 'font': t.get('font', ''), 'size': float(t.get('textsize', 10)),
                    'boxwidth': float(t.get('boxwidth', 1)), 'boxheight': float(t.get('boxheight', 1)), 'horzalign': int(t.get('horzalign', 1)),
                    'vertalign': int(t.get('vertalign', 1)), 'textcolor.r': c[0]*255, 'textcolor.g': c[1]*255, 'textcolor.b': c[2]*255, 'glowfactor': 0.0, 'wordwrap': False})
    for m in n.mats:
        k = El(m.replace('-lib', ''), 'material', e); k.a.update({'opacity': 100.0, 'glowfactor': 0.0, 'diffuse.r': 255, 'diffuse.g': 255, 'diffuse.b': 255})
        t = El('*', 'texture', k); t.a.update({'position.x': 0.0, 'position.y': 0.0, 'scale.x': 1.0, 'scale.y': 1.0, 'offset.x':0.0, 'offset.y':0.0, 'sourcepath': ''})
    for k in n.kids: build(k, e)
    return e
class Scene:
    def __init__(s, path):
        n, _ = dae.load(path); s.root = build(n); s.contract = El('UIContract', 'contract', s.root); s.log = []; s.missing = []; s.unknown = set()
    def get(s, path, parent=None):
        if path is None: raise KeyError('nil path')
        cur, parts = parent, path.split('.')
        if cur is None:
            if parts[0] != 'Scene': raise KeyError('no scene ' + path)
            cur, parts = s.root, parts[1:]
        while parts:
            if parts[0] == 'parent': cur, parts = cur.parent, parts[1:]; continue
            for n in range(len(parts), 0, -1):           # a name may hold dots itself
                w = '.'.join(parts[:n])
                hit = next((k for k in cur.kids if k.name == w or (k.type == 'texture' and n == 1)), None)
                if hit: cur, parts = hit, parts[n:]; break
            else: s.missing.append((path, parent.name if parent else None)); return None
        return cur
    def getA(s, e, k):
        if k not in e.a: s.unknown.add((e.type, k)); return 0.0
        return e.a[k]
    def setA(s, e, k, v):
        if k not in e.a: s.unknown.add((e.type, k))
        e.a[k] = v; s.log.append((e.eid, e.name, k, v))
    def slide(s, e, name): e.slide = name
    def clone(s, e, name):
        def cp(x, p, nm=None):
            c = El(nm or x.name, x.type, p); c.a = dict(x.a); c.slide = x.slide
            for k in x.kids: cp(k, c)
            return c
        return cp(e, e.parent, name)

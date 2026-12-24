# what order does this system give? (folders named to tell "_" from letters, digits, case)
import os,ctypes,tempfile
r=tempfile.mkdtemp()
for n in ['foo_a','fooa','fooZ','foo-b','foo1','Foob','foo.c','foo b','foo~','a_x','ab','A1']: os.makedirs(f'{r}/{n}')
from ctypes import wintypes as w
k=ctypes.windll.kernel32; k.FindFirstFileExW.restype=w.HANDLE; k.FindNextFileW.argtypes=[w.HANDLE,ctypes.c_void_p]
d=w.WIN32_FIND_DATAW(); h=k.FindFirstFileExW(r+'\\*',1,ctypes.byref(d),1,None,0); o=[]
while True:
    if d.cFileName[0]!='.': o.append(d.cFileName)
    if not k.FindNextFileW(h,ctypes.byref(d)): break
print(o); print('upper ==',o==sorted(o,key=str.upper),' lower ==',o==sorted(o,key=str.lower))

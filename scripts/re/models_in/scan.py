import subprocess, sys, os
E=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
for lib in ("ufbx","assimp"):
    for l in ("ufbx","assimp"):
        files=open(f"{E}/{l}.lst",encoding="utf8").read().split("\n"); files=[f for f in files if f]
        i=0; out=[]; crash=0
        while i<len(files):
            p=subprocess.Popen([f"{E}/rel/ev-{lib}.exe","scan",f"{E}/{l}.lst",str(i)],stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
            try: o,_=p.communicate(timeout=240); rc=p.returncode
            except subprocess.TimeoutExpired: p.kill(); o,_=p.communicate(); rc="timeout"
            ls=[x for x in o.decode("utf8","replace").replace("\r","").split("\n") if x]
            out+=ls; i+=len(ls)
            if rc!=0 and i<len(files): out.append(f"{files[i]}\t-1\t0\tCRASH {rc}"); crash+=1; i+=1
            elif rc==0: break
        open(f"{E}/{lib}-on-{l}.tsv","w",encoding="utf8").write("\n".join(out))
        print(lib,"on",l,"read",sum(x.split("\t")[1]=="1" for x in out),"of",len(files),"crash/timeouts",crash,"ms",sum(float(x.split("\t")[2]) for x in out),flush=True)

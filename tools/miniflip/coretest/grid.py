"""grid.py OUT SECS PAR FRAMES TAG... : one run of runcore per line of grid.txt (tag core game), PAR at a time, inside the container; result lines and a sheet of the last pictures"""
import subprocess,sys,os,concurrent.futures as cf,time,glob,re
os.chdir("/w/coretest"); out,secs,par,fr=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]),int(sys.argv[4]); only=set(sys.argv[5:])
jobs=[l.rstrip("\n").split("\t") for l in open("grid.txt") if l.strip() and l[0]!="#"]
jobs=[j for j in jobs if not only or j[0] in only]
def one(j):
    tag,core,game=j; sv="save/"+tag; os.makedirs(sv,exist_ok=True)
    so="cores/%s_libretro.so"%core
    if not os.path.exists(so): so="/t/usr/lib/libretro/%s_libretro.so"%core
    n=0; t=time.time()
    for f in glob.glob(out+"/"+tag+"-*.ppm"): os.remove(f)
    try:
        r=subprocess.run(["/w/build/qemu-user/qemu-arm","-L","/t","./runcore",so,game,"biosdir",sv,out+"/"+tag,str(fr),str(fr//4)],capture_output=True,timeout=secs,env={"LOWMEM":"1","HOME":"/tmp"})
        code=r.returncode; o=(r.stdout+r.stderr).decode(errors="replace")
    except subprocess.TimeoutExpired as e: code="time"; o=((e.stdout or b"")+(e.stderr or b"")).decode(errors="replace")
    m=re.search(r"(loaded in .*)",o); s=re.search(r"state (.*)",o); f=re.search(r"frames \d+ hash (\w+)",o); msg=re.findall(r"message: (.*)",o)
    return "%-12s %-20s code %-5s %4ds | %s | state %s | %s %s"%(tag,core,code,time.time()-t,m and m[1],s and s[1],"done" if f else "NOT DONE",msg[:1] or ("" if f else o.strip()[-160:].replace("\n"," / ")))
os.makedirs(out,exist_ok=True)
with cf.ThreadPoolExecutor(par) as ex:
    for r in ex.map(one,jobs): print(r,flush=True)

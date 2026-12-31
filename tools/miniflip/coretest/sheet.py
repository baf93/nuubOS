import glob,subprocess,sys,os
a=[]
for l in open("grid.txt"):
    t=l.split("\t")[0]; p=[]
    for d in sys.argv[2:]: p+=sorted(glob.glob(glob.escape(d+"/"+t)+"-[0-9]*.ppm"),key=lambda x:x[-9:])
    if p: a+=["-label",t,p[-1]]
subprocess.run(["magick","montage"]+a+["-tile","9x","-geometry","150x115+3+3",sys.argv[1]])

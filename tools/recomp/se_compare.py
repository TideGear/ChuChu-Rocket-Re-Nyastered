"""Plays one timeline in the recomp and in Flycast (both headless), then compares the screens and the sound key-ons (keyons.py).
usage: se_compare.py <name> <frames after Mode Select> <KEY@t,...> <shot t,t,...>
Times are frames after Mode Select is ready (cursor on 4P Battle); keys are DC names (A, B, START, UP, ..., L, R triggers), held 4 frames.
Output: local/recomp/se_modes/<name>/ (sheet.png: recomp on top, Flycast below). Flycast-only samples 032040 and 034060 are the boot's."""
import os,sys,subprocess,glob
from PIL import Image,ImageDraw
name,n,ev,sh=sys.argv[1],int(sys.argv[2]),sys.argv[3],[int(x) for x in sys.argv[4].split(',')]
R0,F0=1090,1700; d='local/recomp/se_modes/'+name; os.makedirs(d+'/save',exist_ok=True)
E=[(k,int(t)) for k,t in (e.split('@') for e in ev.split(',') if e)]
py=sys.executable
rk=','.join(['START@720-730,START@900-910,A@990-994']+['%s@%d-%d'%(k,R0+t,R0+t+4) for k,t in E])
sw={'A':'B','B':'A','X':'Y','Y':'X','L':'L2','R':'R2'}   # libretro names
fk=';'.join(['START@1350-1360;START@1510-1520']+['%s@%d-%d'%(sw.get(k,k),F0+t,F0+t+4) for k,t in E])
for f in glob.glob(d+'/*.csv')+glob.glob(d+'/r/*.png')+glob.glob(d+'/f_*.bmp'): os.remove(f)   # never compare stale output
ps=[subprocess.Popen([py,'tools/recomp/play.py','--frames',str(R0+n),'--sfx','--press',rk],env=dict(os.environ,RC_SFX_BUS=d+'/recomp.csv'),stdout=open(d+'/r.log','w'),stderr=subprocess.STDOUT),
 subprocess.Popen([py,'tools/recomp/shots.py',str(R0+max(sh)+5),d+'/r','--at',','.join(str(R0+t) for t in sh),'--press',rk],stdout=open(d+'/rs.log','w'),stderr=subprocess.STDOUT),
 subprocess.Popen([os.path.abspath('build/game/flyhost.exe'),os.path.abspath('local/handoff-check/flycast-reference/flycast_libretro.dll'),'local/dcsys',d+'/save','local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue',str(F0+n),d+'/f_',','.join(str(F0+t) for t in sh),fk],env=dict(os.environ,FLYCAST_AICA_BUS_TRACE=os.path.abspath(d+'/fly.csv')),stdout=open(d+'/f.log','w'),stderr=subprocess.STDOUT)]
rc=[p.wait() for p in ps]; print(name,rc)
if any(rc): sys.exit('a run failed (recomp, shots, Flycast): see the logs in '+d)
W=Image.new('RGB',(len(sh)*244,2*195)); dr=ImageDraw.Draw(W)
for i,t in enumerate(sh):
    for j,p in enumerate((glob.glob(d+'/r/*%d*.png'%(R0+t)),glob.glob(d+'/f_*%05d.bmp'%(F0+t)))):
        if p: W.paste(Image.open(p[0]).convert('RGB').resize((240,180)),(i*244,j*195+13))
        dr.text((i*244,j*195+1),('recomp ' if j==0 else 'flycast ')+str(t),fill='white')
W.save(d+'/sheet.png')
print(subprocess.run([py,'tools/recomp/keyons.py',d+'/recomp.csv',d+'/fly.csv'],capture_output=True,text=True).stdout[:2500])

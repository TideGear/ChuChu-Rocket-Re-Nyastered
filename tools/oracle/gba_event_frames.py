"""What the GBA game shows and plays for one roulette result, forced at the roll in the title demo: pictures, sounds and the tasks that start.
usage (from the project folder): py -3.12 tools/oracle/gba_event_frames.py <roll position 0-12> <output folder> [local player 0-3]
Positions: 0 Cat Mania, 1 Mouse Mania, 2 Speed Up, 3 Slow Down, 4 Place Arrows Again, 5 Everybody Move, 6 Cat Attack, 7 Mouse Monopoly, 8 special Mouse Mania,
9 Kitten Mania, 10 Stealing Mania, 11 Blindfold the Winner, 12 Night Time. Needs analysis/gba/ccr.gba; about 20 seconds. The demo ends near frame 3050."""
import os,sys; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from gba_oracle import GBA
from gba_session import run
from gba_render import render
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import *
pos=int(sys.argv[1]); out=sys.argv[2]; local=int(sys.argv[3]) if len(sys.argv)>3 else None; os.makedirs(out,exist_ok=True)
g=GBA('analysis/gba/ccr.gba'); uc=g.uc; reg=uc.reg_read; start=[None]; log=[]; seen={}
def at(a,f): uc.hook_add(UC_HOOK_CODE,lambda u,x,s,d:f(),begin=a,end=a)
def roll():
    if start[0] is None: start[0]=g.frame
    uc.reg_write(UC_ARM_REG_R3,pos)
at(0x08007d64,roll)                                      # the position is about to be kept: the banner, the event and the flag follow from it
def task():
    if start[0] is None: return
    f=reg(UC_ARM_REG_R1); k=(f,reg(UC_ARM_REG_LR)); n=seen.get(k,0); seen[k]=n+1
    if n==0: log.append((g.frame-start[0],'task %08x from %08x'%k))
at(0x080009f8,task); at(0x08000ab0,task)
def sound():
    if start[0] is not None: log.append((g.frame-start[0],'sound %02x'%(reg(UC_ARM_REG_R0)&0xffff)))
at(0x08024930,sound); at(0x080249a8,lambda:start[0] is not None and log.append((g.frame-start[0],'music %02x'%(reg(UC_ARM_REG_R0)&0xffff))))
if local is not None: at(0x080074ec,lambda:uc.mem_write(0x03004014,bytes([local])))
run(g,600,{420:'A',520:'A'})
while g.frame<3050 and start[0] is None: g.run_frames(1,0)
while g.frame<3040:
    g.run_frames(1,0); t=g.frame-start[0]
    if t%10==0: render(g).save('%s/%02d_%03d.png'%(out,pos,t))
print('position',pos,'roll at',start[0]); last=None; n={}
for t,w in log:
    n[w]=n.get(w,0)+1
    if n[w]<=2: print('  +%d %s'%(t,w))
print('  counts',{w:c for w,c in n.items() if c>2})

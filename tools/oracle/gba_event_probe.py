"""One roulette event of the GBA game, forced in the title demo and logged frame by frame: event, speeds, freeze, hidden mice and cats, clock, objects alive, scores and ranks.
usage (from the project folder): py -3.12 tools/oracle/gba_event_probe.py <ROM event 0-11, or 128 for the special Mouse Mania> [local player 0-3, for Blindfold]
Needs analysis/gba/ccr.gba; about 15 seconds. The demo ends near frame 3050, so the end of a 600-frame event is not seen."""
import sys,struct,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from gba_oracle import GBA
from gba_session import run
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
ev=int(sys.argv[1]); local=int(sys.argv[2]) if len(sys.argv)>2 else None; special=ev==0x80
g=GBA('analysis/gba/ccr.gba'); uc=g.uc; b=lambda a:uc.mem_read(a,1)[0]; h=lambda a:struct.unpack('<H',bytes(uc.mem_read(a,2)))[0]
n=[0]; draws=[0,0]
def ent(u,a,s,d):
    r=u.reg_read(UC_ARM_REG_R0); u.mem_write(r+0x19,bytes([ev&15])); u.mem_write(0x03002cc8,bytes([1 if special else 0]))
uc.hook_add(UC_HOOK_CODE,ent,begin=0x08007838,end=0x08007838)
def dr(k):
    def f(u,a,s,d): draws[k]+=1
    return f
uc.hook_add(UC_HOOK_CODE,dr(0),begin=0x08002da2,end=0x08002da2); uc.hook_add(UC_HOOK_CODE,dr(1),begin=0x080032ee,end=0x080032ee)
run(g,600,{420:'A',520:'A'})
last=None; g.run_frames(1800,0)
if local is not None: uc.hook_add(UC_HOOK_CODE,lambda u,a,s,d:u.mem_write(0x03004014,bytes([local])),begin=0x080074ec,end=0x080074ec)
while g.frame<3050:
    draws[:]=[0,0]; g.run_frames(1,0)
    c=[b(0x03002c60+i) for i in range(6)]
    rk=[struct.unpack('b',bytes([b(0x03002c12+20*i)]))[0] for i in range(4)]; sc=[struct.unpack('<h',bytes(uc.mem_read(0x03002c10+20*i,2)))[0] for i in range(4)]
    st=(b(0x03002cc4),h(0x03000134),h(0x03000136),b(0x03002ccc),b(0x03001730),b(0x03002c70)); clk=[b(0x03002db8+i) for i in range(3)]
    if st!=last or (g.frame%60==0 and b(0x03002cc4)<12): print(g.frame,'event',st[0],'speed',st[1:3],'freeze',st[3],'pause',st[4],'hide',st[5],'clock',clk,'alive',c,'draw mice/cats',draws,'score',sc,'rank',rk,flush=True)
    last=st

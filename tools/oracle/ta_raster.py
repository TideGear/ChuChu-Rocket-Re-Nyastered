# Raw TA capture rasteriser: textured strips x vertex intensity, nearest or bilinear, depth by 1/w. usage: py -3.12 -I tools/oracle/ta_raster.py (edit the paths in __main__); reproduces Flycast cat bodies at MAE ~10 levels, ratio 0.97/0.99
import sys
sys.path.insert(0,'tools/oracle')
import numpy as np
from PIL import Image
import ta_polys as P
def render(path,texmap,bil,gain=1.0):
    ps=P.polys(path); img=np.zeros((480,640,3)); z=np.zeros((480,640))
    for t,h,v in ps:
        if h[3] not in texmap: continue
        tex=texmap[h[3]]; th,tw=tex.shape[:2]
        for i in range(len(v)-2):
            a=v[i:i+3]; (x0,y0),(x1,y1),(x2,y2)=[(q[1],q[2]) for q in a]
            ar=(x1-x0)*(y2-y0)-(x2-x0)*(y1-y0)
            if abs(ar)<1e-6: continue
            xa,xb=int(max(0,np.floor(min(x0,x1,x2)))),int(min(639,np.ceil(max(x0,x1,x2))))
            ya,yb=int(max(0,np.floor(min(y0,y1,y2)))),int(min(479,np.ceil(max(y0,y1,y2))))
            if xa>xb or ya>yb: continue
            X,Y=np.meshgrid(np.arange(xa,xb+1)+.5,np.arange(ya,yb+1)+.5)
            w0=((x1-X)*(y2-Y)-(x2-X)*(y1-Y))/ar; w1=((x2-X)*(y0-Y)-(x0-X)*(y2-Y))/ar; w2=1-w0-w1
            m=(w0>=0)&(w1>=0)&(w2>=0)
            if not m.any(): continue
            iw=[q[3] for q in a]; ip=w0*iw[0]+w1*iw[1]+w2*iw[2]
            u=(w0*a[0][4]*iw[0]+w1*a[1][4]*iw[1]+w2*a[2][4]*iw[2])/ip
            vv=(w0*a[0][5]*iw[0]+w1*a[1][5]*iw[1]+w2*a[2][5]*iw[2])/ip
            I=w0*a[0][6]+w1*a[1][6]+w2*a[2][6]
            zs=z[ya:yb+1,xa:xb+1]; m&=ip>=zs; zs[m]=ip[m]
            if bil:
                fx=u*tw-.5; fy=vv*th-.5; x0i=np.floor(fx).astype(int); y0i=np.floor(fy).astype(int); ax=(fx-x0i)[...,None]; ay=(fy-y0i)[...,None]
                g=lambda yy,xx: tex[yy%th,xx%tw,:3].astype(float)
                c=(g(y0i,x0i)*(1-ax)+g(y0i,x0i+1)*ax)*(1-ay)+(g(y0i+1,x0i)*(1-ax)+g(y0i+1,x0i+1)*ax)*ay
            else:
                c=tex[(vv*th).astype(int)%th,(u*tw).astype(int)%tw,:3].astype(float)
            sub=img[ya:yb+1,xa:xb+1]; sub[m]=np.clip(c*I[...,None]*gain,0,255)[m]
    return img,(z>0)
if __name__=='__main__':
    tm={t:np.array(Image.open(f'local/cat-ta/tex/{t:08x}.png').convert('RGBA')) for t in (0x804a400,0x804a500,0x804a600,0x804a700)}
    shot=np.array(Image.open('local/cat-ta/s__00004.bmp').convert('RGB')).astype(float)
    for bil in (0,1):
        img,cov=render('local/cat-ta/c_00004_00.ta',tm,bil)
        e=cov.copy()
        for dy in (-1,0,1):
            for dx in (-1,0,1): e&=np.roll(np.roll(cov,dy,0),dx,1)
        d=np.abs(img-shot)[e]
        print('bilinear',bil,e.sum(),'MAE',d.mean(0).round(2),'ratio',(shot[e].sum(0)/np.maximum(img[e].sum(0),1)).round(3))

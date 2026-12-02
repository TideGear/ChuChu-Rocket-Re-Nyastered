import struct,sys
def polys(path):
    d=open(path,'rb').read(); o=0; out=[]
    while o+32<=len(d):
        w=struct.unpack_from('<I',d,o)[0]; t=w>>29
        if t in (4,5):
            col=(w>>4)&3; off=(w>>2)&1; size=64 if (t==4 and ((col==2 and off) or (w>>6)&1)) else 32
            hdr=struct.unpack_from('<4I',d,o); o+=size; vs=[]
            vsz=64 if t==5 else 32
            while o+vsz<=len(d) and struct.unpack_from('<I',d,o)[0]>>29==7:
                vs.append(struct.unpack_from('<%df'%(vsz//4),d,o)); o+=vsz
            out.append((t,hdr,vs)); continue
        o+=32
    return out
def key(p):
    t,h,v=p; return (h[0],h[2],h[3],len(v))
if __name__=='__main__':
    a=polys(f'local/ta-cap/g_{int(sys.argv[1]):05d}_00.ta'); b=polys(f'local/ta-cap/g_{int(sys.argv[2]):05d}_00.ta')
    kb={key(p) for p in b}
    for t,h,v in a:
        if (h[0],h[2],h[3],len(v)) in kb: continue
        xs=[x[1] for x in v]; ys=[x[2] for x in v]
        print('t',t,hex(h[0]),'tsp',hex(h[2]),'tex',hex(h[3]),'n',len(v),'bbox x %.1f..%.1f y %.1f..%.1f'%(min(xs),max(xs),min(ys),max(ys)),'z %.4f'%v[0][3])

"""Reference TA renderer for frames captured by the recomp runtime (docs/recomp.md S4): parses the raw TA parameter stream (what the game
wrote to the TA FIFO), draws opaque, punch-through and translucent lists into a 640x480 image with per-pixel depth, textures decoded from
the VRAM dump (twiddled, stride, VQ, mipmaps, 565/1555/4444, 4/8-bit palettes). CPU/NumPy on purpose: it is the correctness reference
the GPU path is compared against. Written from the public PowerVR2 documentation, not from emulator source.

usage: ta_render.py <frames dir> <frame index> <out.png>     (dir from dump_frames.py)"""
import json, os, struct, sys
import numpy as np
from PIL import Image

W, H = 640, 480


def twiddle_index(x, y, w, h):
    """Dreamcast twiddle: bits of y and x interleaved (x in the odd bit positions) over the smaller side; the longer side is stored in square blocks."""
    m = min(w, h); nb = m.bit_length() - 1
    idx = np.zeros_like(x)
    for b in range(nb):
        idx |= ((y >> b) & 1) << (2 * b)
        idx |= ((x >> b) & 1) << (2 * b + 1)
    hi = (x // m) if w > h else (y // m)
    return idx + hi * m * m


def decode_pixels(raw, fmt):
    """raw: uint16 array -> float RGBA in 0..1"""
    r = raw.astype(np.uint32)
    if fmt == 0:   # ARGB1555
        a = (r >> 15) & 1; R = (r >> 10) & 31; G = (r >> 5) & 31; B = r & 31
        return np.stack([R * 255 // 31, G * 255 // 31, B * 255 // 31, a * 255], -1) / 255.0
    if fmt == 1:   # RGB565
        R = (r >> 11) & 31; G = (r >> 5) & 63; B = r & 31
        return np.stack([R * 255 // 31, G * 255 // 63, B * 255 // 31, np.full_like(R, 255)], -1) / 255.0
    if fmt == 2:   # ARGB4444
        a = (r >> 12) & 15; R = (r >> 8) & 15; G = (r >> 4) & 15; B = r & 15
        return np.stack([R * 17, G * 17, B * 17, a * 17], -1) / 255.0
    raise ValueError('pixel format %d' % fmt)


# bytes of smaller levels before the full level of a square mip-mapped 16-bit texture (8x8 .. 1024x1024) / 2 = texels: 0x30, 0xb0, 0x2b0, 0xab0, 0x2ab0, 0xaab0, 0x2aab0, 0xaaab0 bytes
MIP_TEXELS = {8: 0x18, 16: 0x58, 32: 0x158, 64: 0x558, 128: 0x1558, 256: 0x5558, 512: 0x15558, 1024: 0x55558}


class Textures:
    def __init__(self, vram, pal, pal_mode):
        self.vram = vram; self.pal = pal; self.pal_mode = pal_mode; self.cache = {}

    def palette_color(self, idx):
        v = self.pal[idx]
        if self.pal_mode == 3:
            return np.stack([(v >> 16) & 255, (v >> 8) & 255, v & 255, (v >> 24) & 255], -1) / 255.0
        return decode_pixels(v & 0xffff, self.pal_mode)

    def get(self, tcw, tsp):
        key = (tcw, tsp & 0x3f)
        if key in self.cache: return self.cache[key]
        ws = 8 << ((tsp >> 3) & 7); hs = 8 << (tsp & 7)
        mip = (tcw >> 31) & 1; vq = (tcw >> 30) & 1; fmt = (tcw >> 27) & 7; stride = (tcw >> 26) & 1
        base = (tcw & 0x1fffff) << 3
        if mip and not vq and ws == hs and ws in MIP_TEXELS:       # a mip-mapped twiddled texture stores its smaller levels first; the full level starts after them
            base += int(MIP_TEXELS[ws] * {5: 0.5, 6: 1}.get(fmt, 2))              # 4-bit, 8-bit palette and 16-bit texels
        v = self.vram
        if vq:
            cb = np.frombuffer(v, '<u2', 1024 * 4, base).reshape(1024, 4)       # 1024-entry codebook of 2x2 texels
            n = ws * hs // 4
            idxs = np.frombuffer(v, 'u1', n, base + 2048)
            # each index covers a 2x2 block; blocks are twiddled over (w/2, h/2)
            bw, bh = ws // 2, hs // 2
            bx, by = np.meshgrid(np.arange(bw), np.arange(bh))
            ti = twiddle_index(bx, by, bw, bh)
            code = idxs[ti]                                                       # (bh, bw)
            blk = cb[code]                                                        # (bh, bw, 4): texel order (0,0),(0,1),(1,0),(1,1) with y as the low twiddle bit
            raw = np.zeros((hs, ws), np.uint16)
            raw[0::2, 0::2] = blk[..., 0]; raw[1::2, 0::2] = blk[..., 1]; raw[0::2, 1::2] = blk[..., 2]; raw[1::2, 1::2] = blk[..., 3]
            img = decode_pixels(raw, fmt)
        else:
            x, y = np.meshgrid(np.arange(ws), np.arange(hs))
            if fmt in (5, 6):
                bits = 4 if fmt == 5 else 8
                sel = (tcw >> 21) & 63 if bits == 4 else (tcw >> 25) & 3
                if stride: ti = y * ws + x
                else: ti = twiddle_index(x, y, ws, hs)
                if bits == 8:
                    px = np.frombuffer(v, 'u1', ws * hs, base)[ti]; pidx = px.astype(np.int64) + ((tcw >> 21) & 0x30) * 16 // 16 * 0 + (((tcw >> 25) & 3) << 8)
                else:
                    byte = np.frombuffer(v, 'u1', ws * hs // 2, base)[ti // 2]; px = (byte >> ((ti & 1) * 4)) & 15; pidx = px.astype(np.int64) + (((tcw >> 21) & 63) << 4)
                img = self.palette_color(pidx)
            else:
                if stride:
                    sw = ((tcw >> 25) & 1) and 0 or ws
                    ti = y * ws + x
                else: ti = twiddle_index(x, y, ws, hs)
                raw = np.frombuffer(v, '<u2', ws * hs, base)[ti]
                img = decode_pixels(raw, fmt)
        self.cache[key] = img
        return img


def parse(stream):
    """-> list of (list_type, header dict, [strips of vertex dicts]); handles the intensity/packed/floating colour types, 16-bit UV, strips"""
    out = []; o = 0; n = len(stream); cur = None; face = (1.0, 1.0, 1.0, 1.0)
    while o + 32 <= n:
        w0 = struct.unpack_from('<I', stream, o)[0]; t = w0 >> 29
        if t == 0 or t == 1 or t == 2 or t == 3 or t == 6:   # end of list, user clip, modifier volume, reserved
            o += 32; continue
        if t in (4, 5):
            ctrl, isp, tsp, tcw = struct.unpack_from('<4I', stream, o)
            col = (ctrl >> 4) & 3; offset = (ctrl >> 2) & 1; tex = (ctrl >> 3) & 1; uv16 = ctrl & 1; vol = (ctrl >> 6) & 1
            size = 32
            if t == 4 and ((col >= 2 and offset) or vol): size = 64
            fc = struct.unpack_from('<4f', stream, o + 16) if t == 4 and col == 2 else face
            if t == 4 and col == 2: face = fc
            cur = dict(type=t, list=(ctrl >> 24) & 7, ctrl=ctrl, isp=isp, tsp=tsp, tcw=tcw, col=col, tex=tex, uv16=uv16, offset=offset, face=face, strips=[[]])
            if t == 5: cur['sprite'] = struct.unpack_from('<4I', stream, o + 16)
            out.append(cur); o += size; continue
        if t == 7 and cur is not None:
            col = cur['col']; tex = cur['tex']
            f = struct.unpack_from('<8f', stream, o)
            if cur['type'] == 5:                       # sprite: one 64-byte vertex = A, B, C and D corners, 16-bit packed UVs for A, B, C
                size = 64
                if o + 64 <= n:
                    g = struct.unpack_from('<16f', stream, o); wd = struct.unpack_from('<16I', stream, o)
                    def uv(pk): return (struct.unpack('<f', struct.pack('<I', pk & 0xffff0000))[0], struct.unpack('<f', struct.pack('<I', (pk << 16) & 0xffffffff))[0])
                    (au, av), (bu, bv), (cu, cv) = uv(wd[13]), uv(wd[14]), uv(wd[15])
                    bc = cur['sprite'][0]; base = ((bc >> 16 & 255) / 255, (bc >> 8 & 255) / 255, (bc & 255) / 255, (bc >> 24 & 255) / 255)
                    az, bz, cz = g[3], g[6], g[9]
                    quad = [dict(x=g[1], y=g[2], z=az, u=au, v=av, base=base, off=None), dict(x=g[4], y=g[5], z=bz, u=bu, v=bv, base=base, off=None),
                            dict(x=g[10], y=g[11], z=az + cz - bz, u=au + cu - bu, v=av + cv - bv, base=base, off=None), dict(x=g[7], y=g[8], z=cz, u=cu, v=cv, base=base, off=None)]
                    cur['strips'] = [quad]                 # strip order A, B, D, C covers the whole quad with two triangles
                o += size; continue
            else:
                size = 64 if (col == 1 and tex) else 32
                x, y, z = f[1], f[2], f[3]
                v = dict(x=x, y=y, z=z, u=0.0, v=0.0, base=None, off=None)
                if tex:
                    if cur['uv16']:
                        pk = struct.unpack_from('<I', stream, o + 16)[0]
                        v['u'] = struct.unpack('<f', struct.pack('<I', pk & 0xffff0000))[0]; v['v'] = struct.unpack('<f', struct.pack('<I', (pk << 16) & 0xffffffff))[0]
                        ci = o + 24                       # 16-bit UV vertices keep a reserved word at +20 (leftover FPU data), base at +24, offset at +28
                    else: v['u'], v['v'] = f[4], f[5]; ci = o + 24
                else: ci = o + 24
                if col == 0: pc = struct.unpack_from('<I', stream, ci)[0]; v['base'] = ((pc >> 16 & 255) / 255, (pc >> 8 & 255) / 255, (pc & 255) / 255, (pc >> 24 & 255) / 255)
                elif col == 1: a, r, g, b = struct.unpack_from('<4f', stream, o + (24 if False else 24)) if not tex else struct.unpack_from('<4f', stream, o + 32); v['base'] = (r, g, b, a)
                else:                                    # intensity: the stage background carries 2.5 and Flycast's frame is the saturated 1.0 (background 8 vs 19-23 levels)
                    v['base'] = min(max(struct.unpack_from('<f', stream, ci)[0], 0.0), 1.0); v['off'] = min(max(struct.unpack_from('<f', stream, ci + 4)[0], 0.0), 1.0)
                v['eos'] = bool(w0 & (1 << 28))
            cur['strips'][-1].append(v)
            if v['eos']: cur['strips'].append([])
            o += size; continue
        o += 32
    return out


def render(stream, vram, pal, pal_mode, bg=(0, 0, 0)):
    tex = Textures(vram, pal, pal_mode)
    polys = parse(stream)
    color = np.zeros((H, W, 3)); color[:] = bg; depth = np.zeros((H, W))   # depth holds 1/w; larger = nearer; 0 = background
    order = {0: 0, 4: 1, 2: 2, 1: 3, 3: 3}                                     # opaque, punch-through, translucent
    def zkey(p):                                                                  # auto-sort: farthest (smallest 1/w) first; stable for equal depth
        zs = [v['z'] for s in p['strips'] for v in s]
        return min(zs) if zs else 0.0
    for lt in (0, 4, 2):
        sel = [p for p in polys if p['list'] == lt and p['type'] in (4, 5)]
        if lt == 2: sel.sort(key=zkey)
        for p in sel:
            tsp = p['tsp']; isp = p['isp']
            dmode = isp >> 29; zwrite = not (isp >> 26) & 1
            src_i = tsp >> 29; dst_i = (tsp >> 26) & 7; use_alpha = (tsp >> 20) & 1; ign_ta = (tsp >> 19) & 1
            shade = (tsp >> 6) & 3; filt = (tsp >> 13) & 3; flip_u = (tsp >> 17) & 1; flip_v = (tsp >> 18) & 1; clamp_u = (tsp >> 16) & 1; clamp_v = (tsp >> 15) & 1
            img = tex.get(p['tcw'], tsp) if p['tex'] else None
            for strip in p['strips']:
                for i in range(len(strip) - 2):
                    tri = strip[i:i + 3]
                    draw_tri(color, depth, tri, p, img, dmode, zwrite, lt, src_i, dst_i, use_alpha, ign_ta, shade, filt, flip_u, flip_v, clamp_u, clamp_v)
    return np.clip(color * 255 + 0.5, 0, 255).astype(np.uint8)


def sample(img, u, v, filt, flip_u, flip_v, clamp_u, clamp_v):
    th, tw = img.shape[:2]
    def wrap(c, n, flip, clamp):
        if clamp: return np.clip(c, 0, n - 1e-4)
        if flip:
            m = np.mod(c, 2 * n); return np.where(m >= n, 2 * n - m - 1e-4, m)
        return np.mod(c, n)
    uu = wrap(u * tw, tw, flip_u, clamp_u); vv = wrap(v * th, th, flip_v, clamp_v)
    if filt == 0:
        return img[vv.astype(int).clip(0, th - 1), uu.astype(int).clip(0, tw - 1)]
    uu = uu - 0.5; vv = vv - 0.5
    x0 = np.floor(uu).astype(int); y0 = np.floor(vv).astype(int); fx = (uu - x0)[..., None]; fy = (vv - y0)[..., None]
    def at(yy, xx):
        xx = np.clip(xx, 0, tw - 1) if clamp_u else xx % tw; yy = np.clip(yy, 0, th - 1) if clamp_v else yy % th
        return img[yy, xx]
    return (at(y0, x0) * (1 - fx) * (1 - fy) + at(y0, x0 + 1) * fx * (1 - fy) + at(y0 + 1, x0) * (1 - fx) * fy + at(y0 + 1, x0 + 1) * fx * fy)


def blend_factor(i, srcc, dstc, srca, dsta, is_src):
    if i == 0: return 0.0
    if i == 1: return 1.0
    if i == 2: return dstc if is_src else srcc
    if i == 3: return 1 - dstc if is_src else 1 - srcc
    if i == 4: return srca
    if i == 5: return 1 - srca
    if i == 6: return dsta
    return 1 - dsta


def draw_tri(color, depth, tri, p, img, dmode, zwrite, lt, src_i, dst_i, use_alpha, ign_ta, shade, filt, flip_u, flip_v, clamp_u, clamp_v):
    (x0, y0), (x1, y1), (x2, y2) = [(t['x'], t['y']) for t in tri]
    ar = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
    if not np.isfinite(ar) or abs(ar) < 1e-9: return                    # NaN / infinite vertices draw nothing (Puzzle Edit's data check sends one NaN quad)
    xa = max(int(np.floor(min(x0, x1, x2))), 0); xb = min(int(np.ceil(max(x0, x1, x2))), W - 1)
    ya = max(int(np.floor(min(y0, y1, y2))), 0); yb = min(int(np.ceil(max(y0, y1, y2))), H - 1)
    if xa > xb or ya > yb: return
    X, Y = np.meshgrid(np.arange(xa, xb + 1) + 0.5, np.arange(ya, yb + 1) + 0.5)
    w0 = ((x1 - X) * (y2 - Y) - (x2 - X) * (y1 - Y)) / ar; w1 = ((x2 - X) * (y0 - Y) - (x0 - X) * (y2 - Y)) / ar; w2 = 1 - w0 - w1
    sg = 1 if ar > 0 else -1                                                       # a pixel centre exactly on a shared edge belongs to one triangle only (top-left rule): no double blend on a quad's diagonal
    def edge_ok(ax, ay, bx, by): dx, dy = (bx - ax) * sg, (by - ay) * sg; return dy < 0 or (dy == 0 and dx > 0)
    def cov(w, ok): return (w > 1e-9) | ((w >= -1e-9) & ok)
    m = cov(w0, edge_ok(x1, y1, x2, y2)) & cov(w1, edge_ok(x2, y2, x0, y0)) & cov(w2, edge_ok(x0, y0, x1, y1))
    if not m.any(): return
    iw = [t['z'] for t in tri]
    z = w0 * iw[0] + w1 * iw[1] + w2 * iw[2]
    cur = depth[ya:yb + 1, xa:xb + 1]
    if lt == 2: ok = z >= cur                                                       # pre-sorted translucent: no own depth test, hidden only by opaque/punch-through depth
    else: ok = {0: np.zeros_like(m), 1: z < cur, 2: z == cur, 3: z <= cur, 4: z > cur, 5: z != cur, 6: z >= cur, 7: np.ones_like(m)}[dmode]
    m &= ok
    if not m.any(): return
    zz = np.where(z == 0, 1, z)
    def persp(a0, a1, a2): return (w0 * a0 * iw[0] + w1 * a1 * iw[1] + w2 * a2 * iw[2]) / zz
    # vertex colour
    def vcol(t):
        b = t['base']
        if isinstance(b, tuple): return np.array(b)
        fc = p['face']; return np.array([fc[1], fc[2], fc[3], fc[0]]) * (b if b is not None else 1.0)
    cs = [vcol(t) for t in tri]
    base = sum(w[..., None] * c for w, c in zip((w0, w1, w2), cs)) if p['isp'] >> 23 & 1 else np.broadcast_to(cs[2], w0.shape + (4,))
    if img is not None:
        u = persp(tri[0]['u'], tri[1]['u'], tri[2]['u']); v = persp(tri[0]['v'], tri[1]['v'], tri[2]['v'])
        tx = sample(img, u, v, filt, flip_u, flip_v, clamp_u, clamp_v)
        if shade == 0: rgb = tx[..., :3]; a = tx[..., 3]
        elif shade == 1: rgb = tx[..., :3] * base[..., :3]; a = base[..., 3]
        elif shade == 2: rgb = tx[..., :3] * tx[..., 3:4] + base[..., :3] * (1 - tx[..., 3:4]); a = base[..., 3]
        else: rgb = tx[..., :3] * base[..., :3]; a = tx[..., 3] * base[..., 3]
        if ign_ta: a = base[..., 3] if shade != 0 else np.ones_like(a)
    else:
        rgb = base[..., :3]; a = base[..., 3]
    if not use_alpha: a = np.ones_like(a)
    if lt == 4: m &= a >= 0.5                                                      # punch-through: alpha test
    sub = color[ya:yb + 1, xa:xb + 1]
    if lt == 2:
        sf = np.broadcast_to(blend_factor(src_i, rgb, sub, a[..., None], 1.0, True), rgb.shape) if src_i < 2 else blend_factor(src_i, rgb, sub, a[..., None], 1.0, True)
        df = blend_factor(dst_i, rgb, sub, a[..., None], 1.0, False)
        res = rgb * sf + sub * df
    else: res = rgb
    sub[m] = np.clip(res[m], 0, 1)
    if zwrite and lt != 2: cur[m] = z[m]                                           # translucent surfaces never write depth


def load_frame(d, i):
    ta = open(os.path.join(d, 'f%04d.ta' % i), 'rb').read()
    vram = open(os.path.join(d, 'vram.bin'), 'rb').read()
    pal = np.frombuffer(open(os.path.join(d, 'pal.bin'), 'rb').read(), '<u4')
    pvr = np.frombuffer(open(os.path.join(d, 'pvr.bin'), 'rb').read(), '<u4')
    return ta, vram, pal, int(pvr[0x108 // 4] & 3)


if __name__ == '__main__':
    d, i, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    ta, vram, pal, pm = load_frame(d, i)
    Image.fromarray(render(ta, vram, pal, pm)).save(out)
    print('wrote', out)

// Headless node boot of the wasm build (rc.mjs / rc.wasm from build.sh). Same inputs and RAM init as tools/recomp/boot.py.
// usage: node tools/recomp/web/boot_web.mjs <build dir> <frames>
// Writes <build dir>/dump/f.ta, vram.bin, pal.bin, pm.txt for the TA frame shown at vblank <frames> (render.py turns it into a PNG).
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, '../../..');
const OUT = path.resolve(process.argv[2] || path.join(ROOT, 'local/recomp/web'));
const frames = Number(process.argv[3] || 5);
const { default: RcModule } = await import(pathToFileURL(path.join(OUT, 'rc.mjs')).href);
const M = await RcModule({ print: () => {}, printErr: (s) => { if (!/^(vmu|pack|maple)/.test(s)) console.error(s); } });
const ram = M.ccall('rc_ram_ptr', 'number', [], []);
const HEAP = () => M.HEAPU8;
const pv = (a) => M.ccall('rc_pvr_word', 'number', ['number'], [a]);

// BIOS: ROM font block (rc_set_bios), constants block at 0x8c000000, IP.BIN at 0x8c008000, 1ST_READ.BIN at 0x8c010000
const rom = fs.readFileSync(path.join(ROOT, 'local/recomp/rom_font.bin'));
const bios = new Uint8Array(0x100000 + rom.length); bios.set(rom, 0x100000);
const bp = M._malloc(bios.length); HEAP().set(bios, bp);
M.ccall('rc_set_bios', null, ['number', 'number'], [bp, bios.length]);
M.ccall('rc_flash_load', 'number', ['string'], [path.join(ROOT, 'local/recomp/flash.bin')]);
// boot.py bios_block(): the BIOS constant words and bytes at the start of RAM
const dv = new DataView(HEAP().buffer);
for (const [o, v] of [[0xb0, 0x8c003c00], [0xb4, 0x8c003b80], [0xb8, 0x8c003d00], [0xbc, 0x8c001000], [0xe0, 0x8c000800], [0x48, 1]]) dv.setUint32(ram + o, v, true);
for (const [o, v] of [[0x2c, 0x16], [0x70, 0x30], [0x71, 0x30], [0x72, 0x31], [0x73, 0x31], [0x74, 0x30]]) HEAP()[ram + o] = v;
HEAP().set(fs.readFileSync(path.join(ROOT, 'local/recomp/IP.BIN')), ram + 0x8000);
HEAP().set(fs.readFileSync(path.join(ROOT, 'local/cache/assets/dreamcast/files/1ST_READ.BIN')), ram + 0x10000);
if (M.ccall('rc_disc_load', 'number', ['string'], [path.join(ROOT, 'local/recomp/disc.iso')]) < 0) throw new Error('disc load failed');
M.ccall('rc_set_trace', null, ['number'], [0]);

const dump = path.join(OUT, 'dump');
const fp = M.addFunction((f) => {
  if (f >= frames) {                                        // the newest completed TA frame at this vblank, as shots.py --at does
    const c = M.ccall('rc_frame_count', 'number', [], []);
    if (c > 0) {
      const i = c - 1, len = M.ccall('rc_frame_len', 'number', ['number'], [i & 3]), ptr = M.ccall('rc_frame_data', 'number', ['number'], [i & 3]);
      const vp = M.ccall('rc_vram_ptr', 'number', [], []);
      const pal = new Uint32Array(1024); for (let k = 0; k < 1024; k++) pal[k] = pv(0x5f9000 + 4 * k);
      fs.mkdirSync(dump, { recursive: true });
      fs.writeFileSync(path.join(dump, 'f.ta'), Buffer.from(HEAP().slice(ptr, ptr + len)));
      fs.writeFileSync(path.join(dump, 'vram.bin'), Buffer.from(HEAP().slice(vp, vp + 0x800000)));
      fs.writeFileSync(path.join(dump, 'pal.bin'), Buffer.from(pal.buffer));
      fs.writeFileSync(path.join(dump, 'pm.txt'), String(pv(0x5f8108) & 3));
      console.log(`dumped TA frame ${i} (${len / 32} units) at vblank ${f}`);
    }
  }
  return f >= frames ? 1 : 0;
}, 'ii');
M.ccall('rc_set_frame_cb', null, ['number'], [fp]);
const rc = M.ccall('rc_boot', 'number', ['number', 'number'], [0x8c008300, 0x8d000000]);
console.log(`rc=${rc} what=${M.ccall('rc_err_what', 'string', [], [])} frames=${M.ccall('rc_frame_no', 'number', [], [])}`);

/* AICA voice bank, C port of tools/aica_pcm.SampleStream (write_register, render_stereo, decode, filter, advance loop)
   and tools/recomp/aica_voices.VoiceBank (write, kyonex, render). The reference is the semantics; the tables come from
   rc_aica_tables.inc (the same formulas, precomputed). Built into rc.dll with the other runtime files. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rc_runtime.h"
#include "rc_aica_tables.inc"

uint8_t* rc_aram_ptr(void);  /* rc_hw.c */

typedef int64_t i64;

typedef struct { i64 attack, release, decay1, decay2, decay2_value; } rc_aeg;
typedef struct { i64 active, deltas[4], targets[4], resonance, cached, coef[3], exponent; } rc_flt;
typedef struct {
    i64 sample_address, position, fraction, s0, s1, lfo_counter, lfo_phase, enabled, looped;
    i64 amp_value, amp_state, filter_value, filter_state, filter_prev1, filter_prev2, filter_fraction;
    i64 adpcm_quant, adpcm_loop_quant, adpcm_loop_prev, adpcm_in_loop;
} rc_st;
typedef struct {
    uint32_t w[18];                  /* this voice's own register words (as in the reference's channel dict) */
    int pcm_mode, loop, loop_link, pan, direct_level, total_level, pitch_row;
    i64 loop_start, loop_end, rate, period, att[2], dsp_att;
    rc_aeg aeg;
    rc_flt flt;
    rc_st st;
} rc_voice;

static const int LEVELS[16] = {255, 112, 104, 96, 88, 80, 72, 64, 56, 48, 40, 32, 24, 16, 8, 0};
static const int ADPCM_STEP[8] = {230, 230, 230, 230, 307, 409, 512, 614};

static uint8_t* g_ram;
static rc_voice g_voice[64];
static uint8_t g_live[64];
static uint8_t g_regs[64 * 128];
static int g_skipped;

static i64 clampi(i64 v, i64 lo, i64 hi) { return v < lo ? lo : v > hi ? hi : v; }
static i64 rate_index(i64 rate, i64 rate_scale) { return clampi(rate * 2 + rate_scale, 0, 63); }
static i64 end_of(const rc_voice* v) { i64 e = v->loop_end; return v->pcm_mode == 3 ? ((e + 3) & ~3LL) : e; }

static i64 sample_addr(const uint32_t* w, int pcm_mode) {
    i64 a = ((i64)(w[0] & 127) << 16) | (w[1] & 0xffff);
    return pcm_mode == 0 ? (a & ~1LL) : a;
}

/* Derives every channel-dependent value from v->w. The AEG and filter groups are recomputed here; callers decide
   whether to keep their latched copies (write_register semantics). */
static void derive(rc_voice* v) {
    const uint32_t* w = v->w;
    int octave = (w[6] >> 11) & 15, fns = w[6] & 1023;
    i64 rate = 1024 + fns;
    v->pcm_mode = (w[0] >> 7) & 3;
    v->loop = (w[0] & 0x200) != 0;
    v->loop_link = (w[5] & 0x4000) != 0;
    v->loop_start = w[2] & 0xffff;
    v->loop_end = w[3] & 0xffff;
    v->rate = (octave & 8) ? rate >> (16 - octave) : rate << octave;
    int freq = (w[7] >> 10) & 31, division = 128 >> (freq >> 2);
    v->period = (division - 1) * 4 + division * (((~freq) & 3) + 1);
    v->pitch_row = (w[7] >> 5) & 7;
    v->pan = w[9] & 31;
    v->direct_level = (w[9] >> 8) & 15;
    v->total_level = (w[10] >> 8) & 255;

    i64 rate_scale = 0;
    int key_scale = (w[5] >> 10) & 15;
    if (key_scale < 15) {
        int signed_octave = (octave ^ 8) - 8;
        rate_scale += (fns >> 9) & 1;
        rate_scale += clampi((key_scale + signed_octave) * 2, 0, 1 << 20);
    }
    rc_aeg a;
    a.attack = ATTACK_DELTA[rate_index((i64)(w[4] & 31), rate_scale)];
    a.release = DECAY_DELTA[rate_index((i64)(w[5] & 31), rate_scale)];
    a.decay1 = DECAY_DELTA[rate_index((i64)((w[4] >> 6) & 31), rate_scale)];
    a.decay2 = DECAY_DELTA[rate_index((i64)((w[4] >> 11) & 31), rate_scale)];
    a.decay2_value = (i64)(((w[5] >> 5) & 31) << 5);
    v->aeg = a;

    int any = 0;
    for (int i = 11; i < 16; i++) any |= (w[i] & 0x1fff) < 0x1ff8;
    rc_flt f;
    memset(&f, 0, sizeof f);
    f.active = !(w[10] & 32) && (any || (w[10] & 31) != 4);
    if (f.active) {
        f.deltas[0] = DECAY_DELTA[rate_index((i64)((w[16] >> 8) & 31), rate_scale)];
        f.deltas[1] = DECAY_DELTA[rate_index((i64)(w[16] & 31), rate_scale)];
        f.deltas[2] = DECAY_DELTA[rate_index((i64)((w[17] >> 8) & 31), rate_scale)];
        f.deltas[3] = DECAY_DELTA[rate_index((i64)(w[17] & 31), rate_scale)];
        for (int i = 0; i < 4; i++) f.targets[i] = (i64)(w[12 + i] & 0x1fff) << 16;
        f.resonance = RESONANCE[w[10] & 31];
        f.cached = -1;
    }
    v->flt = f;

    int levels_direct = LEVELS[v->direct_level];
    v->att[0] = v->att[1] = v->total_level + levels_direct;
    v->att[(v->pan & 16) ? 1 : 0] += LEVELS[(~v->pan) & 15];
    v->dsp_att = v->total_level + LEVELS[(w[8] >> 4) & 15];
}

/* The constructor's checks; a failing voice is skipped and keeps its old state. */
static int valid(const rc_voice* v) {
    uint32_t lfo = v->w[7];
    if (v->w[0] & 0x400) return 0;
    if (((lfo >> 8) & 3) == 3 || (((lfo >> 3) & 3) == 3 && (lfo & 7))) return 0;
    if (v->st.lfo_counter < 1 || v->st.lfo_counter > v->period) return 0;
    if (v->st.fraction < 0 || v->st.fraction >= 1024) return 0;
    return 1;
}

static i64 aram16(i64 off) { return (i64)(int16_t)(g_ram[off] | (g_ram[off + 1] << 8)); }
static int nibble(i64 address, i64 pos) { return (g_ram[(address + (pos >> 1)) & 0x1fffff] >> (4 * (pos & 1))) & 15; }

static i64 adpcm(int nib, i64 prev, i64* quant) {
    int mag = nib & 7;
    i64 delta = (*quant * (2 * mag + 1)) >> 3;
    if (delta > 32767) delta = 32767;
    i64 s = prev + ((nib & 8) ? -delta : delta);
    *quant = clampi((*quant * ADPCM_STEP[mag]) >> 8, 127, 24576);
    return clampi(s, -32768, 32767);
}

static void decode(rc_voice* v, int last) {
    rc_st* s = &v->st;
    int mode = v->pcm_mode;
    if (mode < 2 && !last) return;
    i64 position = s->position, address = s->sample_address;
    i64 start = v->loop_start, end = end_of(v);
    i64 following = position + 1;
    if (following >= end && end > start) following = start;
    if (mode == 0) {
        s->s0 = aram16((address + 2 * position) & 0x1ffffe);
        s->s1 = aram16((address + 2 * following) & 0x1ffffe);
    } else if (mode == 1) {
        s->s0 = (i64)(int8_t)g_ram[(address + position) & 0x1fffff] * 256;
        s->s1 = (i64)(int8_t)g_ram[(address + following) & 0x1fffff] * 256;
    } else {
        i64 previous = s->s0, quant = s->adpcm_quant;
        if (position == start) {
            if (!s->adpcm_in_loop) {
                s->adpcm_loop_quant = quant;
                s->adpcm_loop_prev = previous;
                s->adpcm_in_loop = 1;
            } else if (mode == 2) {
                quant = s->adpcm_loop_quant;
                previous = s->adpcm_loop_prev;
            }
        }
        i64 sample = adpcm(nibble(address, position), previous, &quant);
        s->s0 = sample;
        s->adpcm_quant = quant;
        s->s1 = 0;
        if (last) {
            if (following == start && s->adpcm_in_loop && mode == 2) {
                quant = s->adpcm_loop_quant;
                sample = s->adpcm_loop_prev;
            }
            s->s1 = adpcm(nibble(address, following), sample, &quant);
        }
    }
}

static void key_on(rc_voice* v) {
    rc_st* s = &v->st;
    if (s->amp_state != 3) return;
    s->enabled = 1;
    s->amp_state = 0;
    s->amp_value = 640LL << 16;
    s->filter_state = 0;
    s->filter_value = (i64)(v->w[11] & 0x1fff) << 16;
    s->filter_prev1 = s->filter_prev2 = s->filter_fraction = 0;
    s->position = 0;
    s->fraction = 0;
    s->looped = 0;
    s->s0 = 0;
    s->adpcm_quant = 127;
    s->adpcm_loop_quant = 0;
    s->adpcm_loop_prev = 0;
    s->adpcm_in_loop = 0;
    decode(v, 1);
}

static void key_off(rc_voice* v) {
    if (v->st.amp_state == 3) return;
    v->st.amp_state = 3;
    v->st.filter_state = 3;
}

/* from_registers: a new voice from a KYONEX, or -1 style failure (returns 0) when the constructor would raise. */
static int voice_create(rc_voice* v, const uint32_t* w) {
    memset(v, 0, sizeof *v);
    memcpy(v->w, w, sizeof v->w);
    derive(v);
    rc_st* s = &v->st;
    s->sample_address = sample_addr(w, v->pcm_mode);
    s->lfo_counter = v->period;
    s->lfo_phase = 0;
    s->enabled = 1;
    s->amp_value = 0x3ffLL << 16;
    s->amp_state = 3;
    s->filter_value = (i64)(w[11] & 0x1fff) << 16;
    s->filter_state = 3;
    if (!valid(v)) return 0;
    key_on(v);
    return 1;
}

/* write_register: returns 0 when applied, -1 when the reference would raise (voice unchanged). */
static int voice_write(rc_voice* v, int off, int size, uint32_t value) {
    if (off % 4 >= 2) return -1;
    rc_voice t = *v;
    uint8_t bytes[sizeof t.w];
    memcpy(bytes, t.w, sizeof bytes);
    for (int i = 0; i < size; i++) bytes[off + i] = (uint8_t)(value >> (8 * i));
    memcpy(t.w, bytes, sizeof bytes);
    derive(&t);
    if (off == 0 || off == 4 || off == 5) t.st.sample_address = sample_addr(t.w, t.pcm_mode);
    if (off == 0x1c || off == 0x1d) {
        t.st.lfo_counter = t.period;
        if (t.w[7] & 0x8000) t.st.lfo_phase = 0;
    }
    int aeg_write = off == 0x10 || off == 0x11 || off == 0x14 || off == 0x15 || off == 0x18 || off == 0x19;
    int flt_write = off == 0x18 || off == 0x19 || off == 0x28 || (off >= 0x2c && off <= 0x45 && (off & 3) < 2);
    if (!aeg_write) t.aeg = v->aeg;
    if (!flt_write) t.flt = v->flt;
    if (!valid(&t)) return -1;
    *v = t;
    return 0;
}

static i64 attenuation_offset(const rc_voice* v) {
    if (v->w[10] & 64) return 0;
    uint32_t lfo = v->w[7];
    i64 alfo = 0;
    int depth = lfo & 7;
    if (depth) {
        int phase = (int)v->st.lfo_phase, wave = (lfo >> 3) & 3, value;
        if (wave == 0) value = phase;
        else if (wave == 1) value = (phase & 128) ? 255 : 0;
        else value = 2 * ((phase & 127) ^ ((phase & 128) ? 127 : 0));
        alfo = value >> (8 - depth);
    }
    i64 total = alfo + (v->st.amp_value >> 18);
    return total < 255 ? total : 255;
}

static i64 filter_run(rc_voice* v, i64 sample) {
    rc_flt* f = &v->flt;
    rc_st* s = &v->st;
    if (!f->active) return sample;
    i64 value = s->filter_value >> 16;
    if (value != f->cached) {
        i64 exponent = value >> 9, mantissa = (value & 511) | 512;
        i64 a0 = (((mantissa * (1LL << 30)) >> ((15 - exponent) * 2)) * ((mantissa - 1) / 8)) >> 17;
        i64 feedback = (mantissa << exponent) << 5;
        i64 product = f->resonance * feedback;
        i64 mag = product < 0 ? -product : product;
        feedback += (mag / 4096) * (product < 0 ? -1 : 1);
        f->coef[0] = a0;
        f->coef[1] = (1LL << 31) - feedback - a0;
        f->coef[2] = (1LL << 30) - feedback;
        f->exponent = exponent;
        f->cached = value;
    }
    i64 fraction = f->exponent ? s->filter_fraction : 0;
    i64 acc = -f->coef[0] * sample + f->coef[1] * s->filter_prev1 - f->coef[2] * s->filter_prev2 - fraction;
    i64 out = acc >> 30;
    s->filter_fraction = out * (1LL << 30) - acc;
    s->filter_prev2 = s->filter_prev1;
    s->filter_prev1 = clampi(out, -524288, 524287);
    return s->filter_prev1;
}

static void filter_envelope(rc_voice* v) {
    rc_flt* f = &v->flt;
    rc_st* s = &v->st;
    if (!f->active) return;
    i64 phase = s->filter_state, value = s->filter_value, target = f->targets[phase], delta = f->deltas[phase];
    if (value < target) {
        s->filter_value = value + delta < target ? value + delta : target;
    } else if (value > target) {
        s->filter_value = value - delta > target ? value - delta : target;
    } else if (phase < 2) {
        s->filter_state = phase + 1;
    }
}

/* Renders count samples of one voice, adding its stereo output into acc (interleaved L,R). */
static void voice_render(rc_voice* v, int count, int32_t* acc) {
    rc_st* s = &v->st;
    for (int n = 0; n < count; n++) {
        if (!s->enabled) continue;
        i64 fraction = s->fraction;
        i64 sample = ((s->s0 * (1024 - fraction)) >> 10) + ((s->s1 * fraction) >> 10);
        i64 signal = filter_run(v, sample * 16);
        i64 ofs = attenuation_offset(v);
        i64 p0 = (signal * GAINS[clampi(ofs + v->att[0], 0, 255)]) >> 19;
        i64 p1 = (signal * GAINS[clampi(ofs + v->att[1], 0, 255)]) >> 19;
        if (p0 + p1 == 0) {
            p0 = p1 = (signal * GAINS[clampi(ofs + v->dsp_att, 0, 255)]) >> 19;
        }
        acc[2 * n] += (int32_t)p0;
        acc[2 * n + 1] += (int32_t)p1;

        if (s->amp_state == 0 && v->aeg.attack) {
            s->amp_value -= ((s->amp_value << 16) / v->aeg.attack) + 1;
            if ((s->amp_value >> 16) <= 0) {
                s->amp_value = 0;
                if (!v->loop_link) s->amp_state = 1;
            }
        } else if (s->amp_state == 1) {
            s->amp_value += v->aeg.decay1;
            if ((s->amp_value >> 16) >= v->aeg.decay2_value) s->amp_state = 2;
        } else if (s->amp_state == 2) {
            s->amp_value += v->aeg.decay2;
            if ((s->amp_value >> 16) >= 0x3ff) { s->amp_value = 0x3ffLL << 16; s->amp_state = 3; }
        } else if (s->amp_state == 3) {
            s->amp_value += v->aeg.release;
            if ((s->amp_value >> 16) >= 0x3ff) {
                s->amp_value = 0x3ffLL << 16;
                s->enabled = 0;
                s->position = 0;
                continue;
            }
        }
        filter_envelope(v);

        int phase = (int)s->lfo_phase, wave = (v->w[7] >> 8) & 3, level;
        if (wave == 0) level = phase;
        else if (wave == 1) level = (phase & 128) ? 255 : 0;
        else level = 2 * (phase < 128 ? (phase & 127) : (127 - (phase & 127)));
        i64 accumulated = fraction + ((v->rate * PITCH[v->pitch_row][level]) >> 10);
        i64 advance = accumulated >> 10;
        s->fraction = accumulated & 1023;

        for (i64 step = 0; step < advance; step++) {
            i64 position = s->position + 1;
            if (v->loop_link && s->amp_state == 0 && position >= v->loop_start) s->amp_state = 1;
            if (position >= end_of(v)) {
                int stop;
                if (v->loop_start > end_of(v)) {
                    stop = position >= v->loop_start;
                } else {
                    stop = !v->loop;
                    s->looped = 1;
                    position = v->loop_start;
                }
                if (stop) {
                    s->looped = 1;
                    s->enabled = 0;
                    s->amp_state = 3;
                    s->amp_value = 0x3ffLL << 16;
                    position = 0;
                }
            }
            s->position = position;
            decode(v, step == advance - 1);
        }

        s->lfo_counter -= 1;
        if (s->lfo_counter == 0) {
            s->lfo_counter = v->period;
            s->lfo_phase = (phase + 1) & 255;
        }
    }
}

RC_EXPORT void rc_vb_init(void) {
    memset(g_voice, 0, sizeof g_voice);
    memset(g_live, 0, sizeof g_live);
    memset(g_regs, 0, sizeof g_regs);
    g_skipped = 0;
    g_ram = rc_aram_ptr();
}

static void kyonex(void) {
    for (int ch = 0; ch < 64; ch++) {
        const uint32_t* w = (const uint32_t*)(g_regs + ch * 128);
        int on = (w[0] & 0x4000) != 0;
        rc_voice* s = g_live[ch] ? &g_voice[ch] : NULL;
        if (on && (!s || s->st.amp_state == 3)) {
            rc_voice nv;
            if (voice_create(&nv, w)) {
                g_voice[ch] = nv;
                g_live[ch] = 1;
            } else {
                g_skipped++;
                g_live[ch] = 0;
            }
        } else if (!on && s && s->st.amp_state != 3) {
            key_off(s);
        }
    }
}

RC_EXPORT void rc_vb_write(int ch, int off, int size, uint32_t value) {
    if (ch < 0 || ch >= 64 || off < 0 || size < 1 || size > 4 || off + size > 128) return;
    if (off < 0x48 && off + size > 0x48) return;
    uint32_t mask = size >= 4 ? 0xffffffffu : (1u << (8 * size)) - 1;
    value &= mask;
    uint8_t* regs = g_regs + ch * 128;
    for (int i = 0; i < size; i++) regs[off + i] = (uint8_t)(value >> (8 * i));
    uint32_t ctrl = (uint32_t)regs[0] | ((uint32_t)regs[1] << 8);
    if (off < 2 && (ctrl & 0x8000) && (off == 1 || size == 2)) {
        regs[1] &= 0x7f;
        kyonex();
    } else if (g_live[ch] && off >= 4 && off < 0x48 && (size == 1 || size == 2) && off % size == 0) {
        if (voice_write(&g_voice[ch], off, size, value) < 0) g_skipped++;
    }
}

RC_EXPORT int rc_vb_render(int count, int16_t* out) {
    if (count <= 0) return 0;
    int32_t* acc = (int32_t*)calloc((size_t)count * 2, sizeof(int32_t));
    if (!acc) return 0;
    for (int ch = 0; ch < 64; ch++) {
        if (!g_live[ch]) continue;
        rc_voice* v = &g_voice[ch];
        voice_render(v, count, acc);
        if (v->st.amp_state == 3 && (v->st.amp_value >> 16) >= 0x3ff) g_live[ch] = 0;
    }
    for (int i = 0; i < count * 2; i++) out[i] = (int16_t)clampi(acc[i], -32768, 32767);
    free(acc);
    return count;
}

RC_EXPORT int rc_vb_skipped(void) { return g_skipped; }

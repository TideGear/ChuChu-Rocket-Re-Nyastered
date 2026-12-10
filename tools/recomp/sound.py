#!/usr/bin/env python3
"""Audio for the recomp (goal 3, S5): the CD audio tracks the game asks the GD-ROM for, and later the sound-chip voices.

Music is CD audio. The game issues GD-ROM PLAY (cmd 20; p0 first track, p1 last track, p2 low nibble repeat count, 0xf = forever), PAUSE (22) before each
new PLAY, and the BIOS HLE (rc_bios.c, `rc_cdda_get`) records them in order. `Cdda` plays the disc's audio tracks (raw 16-bit stereo 44.1 kHz, 2352-byte
sectors) from those events; `Mixer` pulls 44.1 kHz stereo per video frame (735 samples at 60 Hz) and can write a WAV (headless) or hand the samples to a
playback callback (`--window` only).

usage: sound.py <cue dir> <events as cmd:p0:p1:p2@frame,...> <frames> <out.wav>     (a standalone check of the track player)"""
import os, re, struct, sys, wave
import numpy as np

RATE = 44100
SPF = RATE // 60                              # samples per 60 Hz video frame (735)


def tracks(cue_dir):
    """Track number -> (path, first sector offset): audio tracks are separate raw files in the cue sheet."""
    cue = [f for f in os.listdir(cue_dir) if f.lower().endswith('.cue')][0]
    out = {}; cur = None
    for line in open(os.path.join(cue_dir, cue), encoding='latin-1'):
        m = re.match(r'\s*FILE "(.*)" BINARY', line)
        if m: cur = os.path.join(cue_dir, m.group(1))
        m = re.match(r'\s*TRACK (\d+) (\w+)', line)
        if m and m.group(2) == 'AUDIO': out[int(m.group(1))] = cur
    return out


class Cdda:
    def __init__(self, cue_dir):
        self.files = tracks(cue_dir); self.maps = {}
        self.track = 0; self.last = 0; self.pos = 0; self.repeat = 0; self.playing = False

    def _pcm(self, t):
        if t not in self.maps:
            self.maps[t] = np.memmap(self.files[t], dtype='<i2', mode='r').reshape(-1, 2)
        return self.maps[t]

    def event(self, cmd, p0, p1, p2):
        if cmd in (20, 21):
            self.track, self.last = p0, max(p0, p1); self.pos = 0; self.playing = p0 in self.files
            self.repeat = p2 & 15
        elif cmd in (22, 23, 33):
            self.playing = False

    def pull(self, n):
        out = np.zeros((n, 2), np.int16); got = 0
        while self.playing and got < n:
            pcm = self._pcm(self.track); take = min(n - got, len(pcm) - self.pos)
            out[got:got + take] = pcm[self.pos:self.pos + take]; got += take; self.pos += take
            if self.pos >= len(pcm):
                if self.track < self.last: self.track += 1; self.pos = 0
                elif self.repeat == 15: self.pos = 0
                else: self.playing = False
        return out


class Mixer:
    """One call per video frame: collects new CD audio events from the recomp, returns that frame's samples, optionally records them."""
    def __init__(self, cue_dir, wav=None, sink=None):
        self.cd = Cdda(cue_dir); self.seen = 0; self.wav = None; self.sink = sink
        if wav:
            self.wav = wave.open(wav, 'wb'); self.wav.setnchannels(2); self.wav.setsampwidth(2); self.wav.setframerate(RATE)

    def frame(self, L=None, events=(), extra=None):
        if L is not None:
            o = (__import__('ctypes').c_uint32 * 4)()
            while L.rc_cdda_get(self.seen, o): self.cd.event(*o); self.seen += 1
        for e in events: self.cd.event(*e)
        pcm = self.cd.pull(SPF)
        if extra is not None: pcm = (pcm.astype('int32') + extra).clip(-32768, 32767).astype('int16')
        if self.wav: self.wav.writeframes(pcm.tobytes())
        if self.sink: self.sink(pcm)
        return pcm

    def close(self):
        if self.wav: self.wav.close(); self.wav = None


if __name__ == '__main__':
    cue_dir, evs, frames, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
    sched = {}
    for e in [x for x in evs.split(',') if x]:
        a, f = e.split('@'); sched.setdefault(int(f), []).append(tuple(int(v) for v in a.split(':')))
    m = Mixer(cue_dir, out)
    for f in range(frames): m.frame(events=sched.get(f, ()))
    m.close()

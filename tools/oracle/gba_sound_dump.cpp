// Writes what game/app/gba_sound.hpp does with one song, frame by frame, for tools/oracle/gba_sound_check.py: 33 tone registers, then 2 x 176 mixed samples.
// With a third argument of "wav" it writes the rendered 44100 Hz sound instead.
// usage: gba_sound_dump <sound.bin> <song> <frames|wav> <out>
#include "../../game/app/gba_sound.hpp"
#include <cstdlib>
int main(int argc, char** argv) {
    if (argc < 5) return 2;
    gbasound::Bank bank; if (!bank.load(argv[1])) return 3;
    FILE* f = fopen(argv[4], "wb"); if (!f) return 4;
    if (!strcmp(argv[3], "wav")) {
        const auto r = gbasound::render(bank, atoi(argv[2])); const uint32_t n = uint32_t(r.pcm.size() * 2), rate = 44100, bytes = 176400, total = n + 36, sixteen = 16; const uint16_t one = 1, two = 2, four = 4, bits = 16;
        fwrite("RIFF", 1, 4, f); fwrite(&total, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sixteen, 4, 1, f); fwrite(&one, 2, 1, f); fwrite(&two, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&bytes, 4, 1, f); fwrite(&four, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&n, 4, 1, f);
        fwrite(r.pcm.data(), 1, n, f); printf("%d seconds %.2f loop %d from %.2f to %.2f\n", atoi(argv[2]), r.pcm.size() / 88200.0, r.loop, r.loopStart / 88200.0, r.loopEnd / 88200.0);
    } else {
        gbasound::Player p(bank); if (!p.start(atoi(argv[2]))) return 5;
        for (int i = 0; i < atoi(argv[3]); ++i) { p.step(); fwrite(p.tones.r, 1, 0x22, f); fwrite(p.pcm, 1, sizeof p.pcm, f); }
        if (p.unknown) return 6;
    }
    fclose(f); return 0;
}

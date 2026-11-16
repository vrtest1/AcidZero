// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
// Headless check on the Mac: plays the demo pattern, saves out/preview.ppm (panel) and out/preview.wav.
#include "acidzero.hpp"
#include <vector>
#include <chrono>
int main() {
    az::AcidZero a;
    a.key('z', false); a.key('z', false);          // cursor to step 15 (wraps), just to show the cursor
    a.key('c', false); a.key('c', false); a.key('c', false); a.key('c', false); // cursor step 3
    a.togglePlay();
    std::vector<int16_t> pcm(az::SR * 8);
    auto t0 = std::chrono::steady_clock::now();
    a.process(pcm.data(), (int)pcm.size() / 2);
    static uint32_t px[az::W * az::H];
    a.render(px);
    a.process(pcm.data() + pcm.size() / 2, (int)pcm.size() / 2);
    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("8.0s audio in %.3fs (%.1f%% of one core on this Mac)\n", s, 100 * s / 8);
    FILE* f = fopen("out/preview.ppm", "wb"); fprintf(f, "P6\n%d %d\n255\n", az::W, az::H);
    for (int i = 0; i < az::W * az::H; i++) { uint8_t rgb[3] = {(uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i]}; fwrite(rgb, 1, 3, f); }
    fclose(f);
    f = fopen("out/preview.wav", "wb"); uint32_t dl = pcm.size() * 2, rl = 36 + dl, sr = az::SR, br = az::SR * 2, fl = 16; uint16_t fm = 1, ch = 1, ba = 2, bp = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&rl, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fl, 4, 1, f); fwrite(&fm, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bp, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&dl, 4, 1, f);
    fwrite(pcm.data(), 2, pcm.size(), f); fclose(f);
}

// SPDX-License-Identifier: MIT
// Local addition: 909-style drum sounds, all synthesised here (no samples). Each drum is worked out once
// at start-up into a buffer, so playing costs next to nothing. Two sets: one voiced for the small speaker
// (the kick leans on its click and saturated harmonics), one for headphones (deep kick, softer hats, stereo).
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>

namespace az {
constexpr int NDRUM = 8;
enum { BD, SD, CP, CH, OH, LT, HT, CY };
static const char* const kDrumName[NDRUM] = {"BD", "SD", "CP", "CH", "OH", "LT", "HT", "CY"};

class Drums {
public:
    explicit Drums(double sr) : sr_(sr) { for (int s = 0; s < 2; s++) for (int d = 0; d < NDRUM; d++) { make(s, d); finish(s, d); } }
    bool phones = false;

    void hit(int d, float gain) {
        if (d == CH) stop(OH);          // the closed hat cuts the open one
        stop(d);
        pos_[d] = 0; gain_[d] = gain; cur_[d] = &buf_[phones][d];
        static const float pan[NDRUM] = {0, 0, 0.15f, -0.3f, 0.3f, -0.45f, 0.45f, 0.4f};
        const float p = phones ? pan[d] : 0;
        left_[d] = p > 0 ? 1 - p : 1; right_[d] = p < 0 ? 1 + p : 1;
    }
    void next(float& l, float& r) {
        l = clickL_; r = clickR_; clickL_ *= 0.99f; clickR_ *= 0.99f;      // fades what a cut-off sound left behind, so cuts don't click
        for (int d = 0; d < NDRUM; d++) {
            if (pos_[d] < 0) continue;
            const float v = (*cur_[d])[pos_[d]] * gain_[d];
            l += v * left_[d]; r += v * right_[d];
            if (++pos_[d] >= (int)cur_[d]->size()) pos_[d] = -1;
        }
    }
private:
    double sr_;
    std::vector<float> buf_[2][NDRUM];
    const std::vector<float>* cur_[NDRUM] = {};
    int pos_[NDRUM] = {-1, -1, -1, -1, -1, -1, -1, -1};
    float gain_[NDRUM] = {}, left_[NDRUM] = {}, right_[NDRUM] = {};
    float clickL_ = 0, clickR_ = 0;
    uint32_t seed_ = 0x1234567;

    void stop(int d) {
        if (pos_[d] < 0) return;
        const float v = (*cur_[d])[pos_[d]] * gain_[d];
        clickL_ += v * left_[d]; clickR_ += v * right_[d]; pos_[d] = -1;
    }
    double noise() { seed_ ^= seed_ << 13; seed_ ^= seed_ >> 17; seed_ ^= seed_ << 5; return seed_ / 2147483648.0 - 1.0; }
    static double ex(double t, double tau) { return t < 0 ? 0 : std::exp(-t / tau); }

    struct Svf {     // two-pole filter: hp / bp / lp
        double g, k, a, s1 = 0, s2 = 0, hp = 0, bp = 0, lp = 0;
        Svf(double f, double q, double sr) : g(std::tan(M_PI * f / sr)), k(1 / q), a(1 / (1 + g * (g + 1 / q))) {}
        void run(double x) { hp = (x - (g + k) * s1 - s2) * a; bp = g * hp + s1; s1 = g * hp + bp; lp = g * bp + s2; s2 = g * bp + lp; }
    };

    void make(int set, int d) {
        static const double len[NDRUM] = {0.55, 0.35, 0.40, 0.11, 0.55, 0.50, 0.42, 1.30};
        const int n = (int)(len[d] * sr_);
        std::vector<float>& b = buf_[set][d]; b.resize(n);
        Svf f1(d == CP ? 1150 : d == BD ? 2500 : d == SD ? 1400 : d == CY ? 5200 : 7500, d == CP ? 1.6 : 0.7, sr_), f2(d == BD ? 110 : d == SD ? 8500 : 7000, 0.7, sr_);
        double ph = 0, ph2 = 0, mp[6] = {};
        static const double metal[6] = {2056.0, 3042.0, 3699.0, 5220.0, 5400.0, 8000.0};
        for (int i = 0; i < n; i++) {
            const double t = i / sr_; double x = 0;
            switch (d) {
            case BD: if (set == 1) {
                ph += (47 + 62 * ex(t, 0.05) + 220 * ex(t, 0.008)) / sr_;
                const double body = std::sin(2 * M_PI * ph) * (t < 0.06 ? 1 : ex(t - 0.06, 0.17));
                f1.run(noise());
                x = std::tanh(body * 1.7) + 0.25 * f1.bp * ex(t, 0.004) + 0.35 * ex(t, 0.0012);
                break;
            } else {
                ph += (54 + 70 * ex(t, 0.045) + 260 * ex(t, 0.009)) / sr_;
                const double body = std::sin(2 * M_PI * ph) * (t < 0.04 ? 1 : ex(t - 0.04, 0.16));
                f1.run(noise());
                f2.run(std::tanh(body * 4.5) + 0.12 * body * body);      // harmonics a small speaker can play; the sub is trimmed
                x = f2.hp + 0.9 * f2.bp + 0.5 * f1.bp * ex(t, 0.005) + 0.8 * ex(t, 0.0015);
                break; }
            case SD: {
                ph += (185 + 60 * ex(t, 0.02)) / sr_; ph2 += (330 + 90 * ex(t, 0.02)) / sr_;
                f1.run(noise()); f2.run(f1.hp);
                x = 0.75 * std::sin(2 * M_PI * ph) * ex(t, 0.075) + 0.4 * std::sin(2 * M_PI * ph2) * ex(t, 0.045) + (set ? 1.25 : 1.7) * f2.lp * ex(t, 0.095);
                break; }
            case CP: {
                f1.run(noise());
                const double e = t < 0.010 ? ex(t, 0.005) : t < 0.020 ? ex(t - 0.010, 0.005) : t < 0.030 ? ex(t - 0.020, 0.005) : ex(t - 0.030, 0.075);
                x = f1.bp * e;
                break; }
            case CH: case OH: case CY: {
                for (int m = 0; m < 6; m++) { mp[m] += metal[m] * (d == CY ? 0.81 : 1.0) / sr_; mp[m] -= std::floor(mp[m]); x += mp[m] < 0.5 ? 0.12 : -0.12; }
                f1.run(x + 0.55 * noise()); f2.run(f1.hp);
                if (d == CH) x = f1.hp * ex(t, 0.022);
                else if (d == OH) x = f1.hp * (t < 0.06 ? 1 : ex(t - 0.06, 0.13));
                else x = (0.8 * f1.hp + 0.4 * f2.hp) * (0.55 * ex(t, 0.35) + 0.6 * ex(t, 0.05));
                break; }
            case LT: case HT: {
                const double base = d == LT ? 98 : 165;
                ph += base * (1 + 0.75 * ex(t, 0.03)) / sr_;
                f2.run(noise());
                x = std::tanh(1.6 * std::sin(2 * M_PI * ph)) * ex(t, d == LT ? 0.15 : 0.11) + 0.12 * f2.lp * ex(t, 0.012);
                break; }
            }
            b[i] = (float)x;
        }
    }
    void finish(int set, int d) {       // same peak for all, then the mix; short fade at the very end
        static const float mixes[2][NDRUM] = {{0.85f, 0.72f, 0.68f, 0.44f, 0.38f, 0.66f, 0.62f, 0.38f},
                                              {0.95f, 0.62f, 0.50f, 0.25f, 0.23f, 0.62f, 0.56f, 0.24f}};
        const float* mix = mixes[set]; auto& b = buf_[set][d];
        float pk = 1e-6f; for (float v : b) pk = std::fmax(pk, std::fabs(v));
        const int n = (int)b.size(), fade = (int)(0.02 * sr_);
        for (int i = 0; i < n; i++) b[i] *= mix[d] / pk * (i > n - fade ? (float)(n - i) / fade : 1.f);
    }
};
}  // namespace az

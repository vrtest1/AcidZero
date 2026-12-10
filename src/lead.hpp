// SPDX-License-Identifier: MIT
// Local addition: the lead (melody) synth. One voice (a chord uses three), fourteen sounds, vibrato, and an echo in time with the tempo.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace az {
constexpr int NLEAD = 14;
static const char* const kLeadName[NLEAD] = {"SAW", "SOFT", "PLUCK", "ORGAN", "SQUARE", "BELL", "STRINGS", "BRASS", "E.PIANO", "FLUTE", "SYNC", "CHIP", "PIANO", "GUITAR"};

class Lead {
public:
    explicit Lead(double sr, bool withEcho = true) : sr_((float)sr), bl_(withEcho ? (size_t)(sr * 1.6) : 1), br_(bl_.size()) {}
    int wave = 0;
    float tone = 0.6f, length = 0.4f, vib = 0.3f, echo = 0.4f;      // 0..1
    int echoLen = 10000;                                            // samples

    void on(int note, bool accent) {
        hz_ = 440.f * std::pow(2.f, (note - 69) / 12.f);
        if (wave == 12 || np_) click_ += last_;       // the piano starts afresh each time: fade out what it cuts off
        if (wave == 12) strike(accent); else np_ = 0;
        if (wave == 13) pluck(accent); else plucked_ = false;
        acc_ = accent ? 1.f : 0.72f; gate_ = true; rise_ = true; fenv_ = accent ? 1.25f : 0.9f; age_ = 0;
    }
    void off() { gate_ = false; }
    float dry() { const float x = voice(); click_ *= 0.985f; return x; }
    void next(float& l, float& r) { addEcho(dry(), l, r); }
    void addEcho(float x, float& l, float& r) {
        const size_t n = (size_t)echoLen < bl_.size() ? echoLen : bl_.size() - 1;
        if (w_ >= n) w_ = 0;
        const float dl = bl_[w_], dr = br_[w_];
        lpL_ += (dl - lpL_) * 0.35f; lpR_ += (dr - lpR_) * 0.35f;       // each repeat a little duller
        bl_[w_] = x + lpR_ * 0.45f + 1e-20f; br_[w_] = lpL_ * 0.75f + 1e-20f;      // left, right, left ...
        w_++;
        l = x + dl * echo * 0.75f; r = x + dr * echo * 0.75f;
    }

private:
    float sr_;
    std::vector<float> bl_, br_; size_t w_ = 0;
    float hz_ = 440, acc_ = 0.8f, env_ = 0, fenv_ = 0, age_ = 0, ic1_ = 0, ic2_ = 0, g_ = 0.1f, inc_ = 0.01f, lfo_ = 0;
    float ph_[3] = {0, 0.31f, 0.67f}, lpL_ = 0, lpR_ = 0, kRel_ = 0, kDec_ = 0, kAtk_ = 0, kF_ = 0;
    bool gate_ = false, rise_ = false; int ctl_ = 0;
    float click_ = 0, last_ = 0, nlp_ = 0; unsigned seed_ = 0x2545F491;
    // piano: each partial is a rotating pair of numbers with its own decay
    static constexpr int NP = 12;
    float pc_[NP], ps_[NP], rc_[NP], rs_[NP]; int np_ = 0; float thump_ = 0;
    // guitar: a plucked string (a delay line one wave long that slowly loses its highs) into an overdriven amplifier
    std::vector<float> str_ = std::vector<float>(2048); unsigned sw_ = 0; bool plucked_ = false;
    float sl_ = 0, loss_ = 0.99f, soft_ = 0.4f, dc_ = 0, gl_ = 0;
    void pluck(bool accent) {
        const float L = sr_ / hz_; const int n = std::min(2040, (int)L + 4), pp = std::max(1, (int)(L * 0.13f));
        float t[2048], lp = 0, mean = 0, e = 0;
        for (int i = 0; i < n; i++) { const float p = i / L; lp += (0.55f * (1 - 2 * (p - (int)p)) + 0.5f * noise() - lp) * (accent ? 0.75f : 0.5f); t[i] = lp; }
        for (int i = 0; i < n; i++) { str_[i] = t[i] - 0.7f * t[i >= pp ? i - pp : i - pp + n]; mean += str_[i] / n; }      // picked near the bridge
        for (int i = 0; i < n; i++) { str_[i] -= mean; e += str_[i] * str_[i] / n; }
        const float k = e > 0 ? 0.35f / std::sqrt(e) : 0;
        for (int i = 0; i < n; i++) str_[i] *= k;
        sw_ = n; sl_ = 0; plucked_ = true;
    }
    float guitar() {
        const float D = 1 / inc_ - soft_; const int d = (int)D; const float t = 1 - (D - d);
        auto at = [&](int k) { return str_[(sw_ - d + k) & 2047]; };
        const float a = at(-2), b = at(-1), c = at(0), e = at(1);
        const float y = b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - e + t * (3 * (b - c) + e - a)));
        str_[sw_++ & 2047] = loss_ * (y + (sl_ - y) * soft_) + 1e-20f; sl_ = y;
        float o = std::tanh((5 + 16 * tone) * y + 0.25f);
        dc_ += (o - dc_) * 0.009f; gl_ += (o - dc_ - gl_) * 0.45f;
        return 0.8f * gl_;
    }
    float noise() { seed_ ^= seed_ << 13; seed_ ^= seed_ >> 17; seed_ ^= seed_ << 5; return (int)seed_ / 2147483648.f; }
    void strike(bool accent) {
        const float B = 0.00035f * (hz_ / 262.f), bright = 0.55f + 0.5f * (1 - tone) - (accent ? 0.15f : 0);
        const float life = (0.5f + 2.6f * length) * std::pow(262.f / hz_, 0.45f);       // seconds, for the lowest partial
        np_ = 0; float sum = 0;
        for (int n = 1; n <= NP; n++) {
            const float f = hz_ * n * std::sqrt((1 + B * n * n) / (1 + B));
            if (f > 11000) break;
            const float a = std::pow((float)n, -bright * 1.5f) * (0.25f + std::fabs(std::sin(3.14159265f * n / 8.f)));      // struck an eighth along the string
            const float d = std::exp(-1 / (life / (1 + 0.28f * (n - 1) + 0.02f * n * n) * sr_)), w = 6.2831853f * f / sr_;
            pc_[np_] = 0; ps_[np_] = a * ((n & 1) ? 1 : -1); sum += a * a;
            rc_[np_] = std::cos(w) * d; rs_[np_] = std::sin(w) * d; np_++;
        }
        const float k = sum > 0 ? 0.75f / std::sqrt(sum) : 0;
        for (int i = 0; i < np_; i++) ps_[i] *= k;
        thump_ = accent ? 0.5f : 0.3f;
    }
    float piano() {
        float x = 0;
        for (int i = 0; i < np_; i++) {
            const float c = pc_[i] * rc_[i] - ps_[i] * rs_[i], s = pc_[i] * rs_[i] + ps_[i] * rc_[i];
            pc_[i] = c; ps_[i] = s; x += c;
        }
        thump_ *= 0.9965f; nlp_ += (noise() - nlp_) * 0.12f;
        return x + nlp_ * thump_;
    }

    static float blep(float p, float d) { if (p < d) { p /= d; return p + p - p * p - 1; } if (p > 1 - d) { p = (p - 1) / d; return p * p + p + p + 1; } return 0; }
    float step(int i, float mul) { float& p = ph_[i]; p += inc_ * mul; if (p >= 1) p -= 1; return p; }
    float saw(int i, float mul) { const float p = step(i, mul); return 2 * p - 1 - blep(p, inc_ * mul); }
    float pulse(int i, float w) { const float p = step(i, 1); float q = p + 1 - w; if (q >= 1) q -= 1; return (p < w ? 1.f : -1.f) + blep(p, inc_) - blep(q, inc_) - (2 * w - 1); }
    static float sn(float p) { return std::sin(6.2831853f * p); }
    float coef(float seconds) const { return 1 - std::exp(-1 / (seconds * sr_)); }

    void control() {            // every 32 samples
        const bool decays = wave == 2 || wave == 5 || wave == 8 || wave == 12;
        static const float atk[NLEAD] = {0.003f, 0.022f, 0.0012f, 0.003f, 0.0025f, 0.001f, 0.10f, 0.025f, 0.0015f, 0.05f, 0.004f, 0.001f, 0.0008f, 0.001f};
        if (wave == 12 && np_ == 0 && gate_) strike(false);       // switched to the piano while a note sounds
        if (wave == 13) {
            if (!plucked_ && gate_) pluck(false);
            loss_ = std::exp(-6.9f / (hz_ * (4 + 6 * length))); soft_ = std::fmin(0.5f, std::fmax(0.06f, 0.5f * std::pow(330.f / hz_, 1.3f)));
        }
        age_ += 32 / sr_; lfo_ += 5.4f * 32 / sr_; if (lfo_ >= 1) lfo_ -= 1;
        const float depth = std::fmin(1.f, std::fmax(0.f, (age_ - 0.15f) / 0.25f)) * vib * 0.45f * (wave == 8 || wave == 12 ? 0 : 1);      // comes in late, up to about half a semitone
        inc_ = hz_ * std::pow(2.f, sn(lfo_) * depth / 12.f) / sr_;
        if (wave == 11 && age_ < 0.022f) inc_ *= 2;        // CHIP: a blip an octave up to start with
        kAtk_ = coef(atk[wave]); kRel_ = coef(wave == 12 ? 0.06f + length * 0.35f : wave == 13 ? 0.015f + length * 0.12f : wave == 6 ? 0.12f + length * 0.9f : decays ? 0.03f + length * 0.5f : 0.012f + length * length * 0.6f);
        kDec_ = decays ? coef(wave == 12 ? 30.f : wave == 8 ? 0.5f + length * 1.8f : 0.07f + length * length * 1.6f) : 0; kF_ = coef(wave == 2 ? 0.04f + length * 0.25f : wave == 5 ? 0.12f + length * 0.5f : wave == 8 ? 0.22f + length * 0.4f : wave == 10 ? 0.35f : 0.16f);
        static const float fAmt[NLEAD] = {1.6f, 0.4f, 3.0f, 0, 0.8f, 0, 0.2f, 0, 0, 0, 0.5f, 0, 0, 0};
        float fc = 350.f * std::pow(2.f, tone * 5.2f + fenv_ * fAmt[wave]) * (0.5f + hz_ / 880.f);
        if (wave == 7) fc *= 0.35f + 2.4f * (1 - std::exp(-age_ / 0.06f)) * (0.45f + 0.55f * std::exp(-age_ / 0.5f)) * acc_;      // BRASS opens as it speaks
        if (wave == 13) fc = 1500.f * std::pow(2.f, tone * 1.6f);       // the speaker cabinet
        fc = std::fmin(fc, sr_ * 0.4f); g_ = std::tan(3.14159265f * fc / sr_);
    }
    float voice() {
        if (--ctl_ < 0) { ctl_ = 31; control(); }
        if (rise_) { env_ += (1.05f - env_) * kAtk_; if (env_ >= 1) { env_ = 1; rise_ = false; } }
        else if (kDec_ > 0) env_ -= env_ * kDec_;
        if (!gate_) { rise_ = false; env_ -= env_ * kRel_; }
        fenv_ -= fenv_ * kF_;
        if (env_ < 1e-4f && !gate_) { env_ = 0; last_ = 0; return click_; }
        float x = 0;
        switch (wave) {
        case 0: x = 0.42f * (saw(0, 1) + saw(1, 1.0045f) + saw(2, 0.9958f)); break;
        case 1: { const float p = step(0, 1); x = 1.1f * (4 * std::fabs(p - 0.5f) - 1) + 0.4f * sn(p * 2); break; }
        case 2: x = 0.75f * pulse(0, 0.3f); break;
        case 3: { const float p = step(0, 1); x = 0.5f * sn(p) + 0.32f * sn(p * 2) + 0.25f * sn(p * 3) + tone * (0.18f * sn(p * 4) + 0.12f * sn(p * 6) + 0.1f * sn(p * 8)); break; }
        case 4: x = 0.6f * pulse(0, 0.5f); break;
        case 6: x = 0.40f * (saw(0, 1) + saw(1, 1.0085f) + saw(2, 0.992f)); break;
        case 7: x = 0.55f * (saw(0, 1) + saw(1, 1.003f)); break;
        case 8: { const float p = step(0, 1), m = step(1, 1), q = step(2, 14); x = 0.8f * sn(p + (0.05f + 0.28f * tone) * fenv_ * acc_ * sn(m)) + 0.07f * tone * fenv_ * fenv_ * sn(q); break; }
        case 9: { const float p = step(0, 1); nlp_ += (noise() - nlp_) * 0.25f; x = 0.75f * sn(p) + (0.05f + 0.22f * tone) * sn(p * 2) + 0.06f * sn(p * 3) + nlp_ * (0.035f + 0.16f * std::exp(-age_ / 0.05f)); break; }
        case 10: { const float p = step(0, 1), q = p * (1.5f + 2.5f * tone + 2.2f * fenv_); x = 1.15f * std::tanh(2.2f * sn(q - std::floor(q))) * (1 - p); break; }
        case 11: x = 0.62f * pulse(0, 0.125f); break;
        case 12: x = piano(); break;
        case 13: x = plucked_ ? guitar() : 0; break;
        default: { const float p = step(0, 1), m = step(1, 3.5f); x = 0.85f * sn(p + (0.06f + 0.5f * tone) * fenv_ * sn(m)); break; }
        }
        if (wave < 3 || wave == 4 || wave == 6 || wave == 7 || wave == 10 || wave == 13) {       // low-pass
            const float k = 1.05f, a = 1 / (1 + g_ * (g_ + k)), v3 = x - ic2_, v1 = a * ic1_ + a * g_ * v3, v2 = ic2_ + g_ * v1;
            ic1_ = 2 * v1 - ic1_; ic2_ = 2 * v2 - ic2_; x = v2;
        }
        static const float level[NLEAD] = {1, 1, 1, 1, 1, 1, 1.2f, 1, 0.95f, 0.95f, 0.85f, 1.15f, 1, 1};
        last_ = x * env_ * acc_ * level[wave];
        return last_ + click_;
    }
};
}  // namespace az

// SPDX-License-Identifier: AGPL-3.0-only
// Drum kits for OB Loops: 16 one-shot samples, loaded from WAV files in a
// folder or made in code (the built-in kit). Pure C++: no JUCE, no hardware.
//
// A kit folder on the card: "OB Loops/Kits/<kit name>/". A file whose name
// starts with a pad number ("01 Kick.wav" .. "16 Crash.wav") goes on that pad;
// the others fill the free pads in name order.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace obloops {

// As stock: 8 banks (A-H) of 16 pads per drum track. OB Sampler has up to 16 drum tracks; a pad's
// number counts across them: pad p is track p / TrackPads, bank (p / 16) % 8, the physical pad p % 16.
// OB Loops only uses track 1 (pads 0..127).
constexpr int BankPads = 16, Banks = 8, TrackPads = BankPads * Banks, MaxTracks = 16, DrumPads = TrackPads * MaxTracks;
inline int track_of(int pad) { return pad / TrackPads; }
constexpr int KitPads = 16; // a kit folder fills bank A
inline char bank_letter(int bank) { return char('A' + bank % Banks); }

// A set of pads (one bit each), and one that threads hand each other.
struct PadBits {
    std::array<uint32_t, DrumPads / 32> w {};
    void set(int p) { w[size_t(p >> 5)] |= 1u << (p & 31); }
    void reset(int p) { w[size_t(p >> 5)] &= ~(1u << (p & 31)); }
    void flip(int p) { w[size_t(p >> 5)] ^= 1u << (p & 31); }
    bool test(int p) const { return p >= 0 && p < DrumPads && (w[size_t(p >> 5)] >> (p & 31) & 1u); }
    bool any() const { for (auto x : w) if (x) return true; return false; }
    void clear() { w.fill(0); }
    static PadBits all() { PadBits b; b.w.fill(~0u); return b; }
};
struct AtomicPadBits {
    std::array<std::atomic<uint32_t>, DrumPads / 32> w {};
    void set(int p) { if (p >= 0 && p < DrumPads) w[size_t(p >> 5)].fetch_or(1u << (p & 31), std::memory_order_acq_rel); }
    void add(const PadBits& b) { for (size_t i = 0; i < w.size(); ++i) if (b.w[i]) w[i].fetch_or(b.w[i], std::memory_order_acq_rel); }
    void store(const PadBits& b) { for (size_t i = 0; i < w.size(); ++i) w[i].store(b.w[i], std::memory_order_release); }
    PadBits load() const { PadBits b; for (size_t i = 0; i < w.size(); ++i) b.w[i] = w[i].load(std::memory_order_acquire); return b; }
    PadBits take() { PadBits b; for (size_t i = 0; i < w.size(); ++i) b.w[i] = w[i].exchange(0, std::memory_order_acq_rel); return b; }
};

struct Sample {
    std::vector<float> data; // interleaved stereo
    int64_t frames = 0;
    std::string name;
};

struct Kit {
    std::string name;
    std::array<Sample, KitPads> pads;
    int64_t longest() const { int64_t n = 0; for (auto& p : pads) n = std::max(n, p.frames); return n; }
};

// ---------- WAV ----------
namespace wav {
inline uint32_t u32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
inline uint16_t u16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

// Reads PCM 8/16/24/32-bit or float 32-bit, any channel count (the first two
// are used), resampled (linear) to `rate`, at most `max_seconds`. False on
// anything else.
inline bool read(const std::string& path, double rate, Sample& out, double max_seconds = 4.0) {
    // Only the chunk headers and the frames used are read, so a long recording
    // on the card costs no more than a short sound.
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t head[12];
    if (std::fread(head, 1, 12, f) != 12 || std::memcmp(head, "RIFF", 4) || std::memcmp(head + 8, "WAVE", 4)) { std::fclose(f); return false; }
    unsigned format = 0, channels = 0, bits = 0; double file_rate = 0;
    long data_at = -1; size_t data_size = 0;
    for (int chunks = 0; chunks < 64; ++chunks) {
        uint8_t ch[8];
        if (std::fread(ch, 1, 8, f) != 8) break;
        uint32_t len = u32(ch + 4);
        long body = std::ftell(f);
        if (!std::memcmp(ch, "fmt ", 4) && len >= 16) {
            uint8_t fmt[40] {};
            size_t got = std::fread(fmt, 1, std::min<size_t>(len, sizeof fmt), f);
            if (got >= 16) { format = u16(fmt); channels = u16(fmt + 2); file_rate = u32(fmt + 4); bits = u16(fmt + 14); }
            if (format == 0xfffe && got >= 26) format = u16(fmt + 24);
        } else if (!std::memcmp(ch, "data", 4)) { data_at = body; data_size = len; if (format) break; }
        if (std::fseek(f, body + long(len) + long(len & 1), SEEK_SET) != 0) break;
    }
    if (data_at < 0 || !channels || channels > 64 || file_rate < 8000 || !(format == 1 || format == 3) ||
        (format == 3 && bits != 32) || (format == 1 && bits != 8 && bits != 16 && bits != 24 && bits != 32)) { std::fclose(f); return false; }
    size_t frame_bytes = channels * (bits / 8);
    size_t wanted = std::min(data_size / frame_bytes, size_t(max_seconds * file_rate) + 2);
    std::vector<uint8_t> bytes(wanted * frame_bytes);
    std::fseek(f, data_at, SEEK_SET);
    size_t got = std::fread(bytes.data(), 1, bytes.size(), f);
    std::fclose(f);
    const uint8_t* data = bytes.data();
    data_size = got - got % frame_bytes;
    size_t step = channels * (bits / 8);
    size_t in_frames = data_size / step;
    auto value = [&](size_t frame, unsigned ch) -> float {
        const uint8_t* p = data + frame * step + std::min(ch, channels - 1) * (bits / 8);
        if (format == 3) { float v; std::memcpy(&v, p, 4); return v; }
        switch (bits) {
        case 8: return (float(p[0]) - 128.f) / 128.f;
        case 16: return float(int16_t(u16(p))) / 32768.f;
        case 24: return float(int32_t(uint32_t(p[0]) << 8 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 24) >> 8) / 8388608.f;
        default: return float(int32_t(u32(p))) / 2147483648.f;
        }
    };
    double ratio = file_rate / rate;
    int64_t frames = std::min<int64_t>(int64_t(double(in_frames) / ratio), int64_t(max_seconds * rate));
    out.data.assign(size_t(frames) * 2, 0.f);
    for (int64_t i = 0; i < frames; ++i) {
        double x = double(i) * ratio; size_t a = size_t(x); float k = float(x - double(a));
        size_t b = std::min(a + 1, in_frames - 1);
        for (unsigned ch = 0; ch < 2; ++ch)
            out.data[size_t(i) * 2 + ch] = value(a, ch) * (1 - k) + value(b, ch) * k;
    }
    out.frames = frames;
    return frames > 0;
}

// Writes 24-bit stereo PCM.
inline bool write(const std::string& path, const Sample& s, double rate) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    uint32_t data_size = uint32_t(s.frames * 6);
    auto put32 = [&](uint32_t v) { uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)}; std::fwrite(b, 1, 4, f); };
    auto put16 = [&](uint16_t v) { uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)}; std::fwrite(b, 1, 2, f); };
    std::fwrite("RIFF", 1, 4, f); put32(36 + data_size); std::fwrite("WAVEfmt ", 1, 8, f);
    put32(16); put16(1); put16(2); put32(uint32_t(rate)); put32(uint32_t(rate) * 6); put16(6); put16(24);
    std::fwrite("data", 1, 4, f); put32(data_size);
    std::vector<uint8_t> buf(static_cast<size_t>(data_size));
    for (int64_t i = 0; i < s.frames * 2; ++i) {
        int32_t v = int32_t(std::lround(std::clamp(s.data[size_t(i)], -1.f, 0.9999999f) * 8388607.f));
        buf[size_t(i) * 3] = uint8_t(v); buf[size_t(i) * 3 + 1] = uint8_t(v >> 8); buf[size_t(i) * 3 + 2] = uint8_t(v >> 16);
    }
    bool ok = std::fwrite(buf.data(), 1, buf.size(), f) == buf.size();
    return std::fclose(f) == 0 && ok;
}
} // namespace wav

// ---------- folders ----------
inline std::vector<std::string> list_dir(const std::string& dir, bool folders) {
    std::vector<std::string> names;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            struct stat st {};
            if (stat((dir + "/" + n).c_str(), &st) != 0) continue;
            if (folders ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode)) names.push_back(n);
        }
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    return names;
}

inline std::string lower(std::string s) { for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c))); return s; }

// Loads a kit folder; false when it holds no readable WAV.
inline bool load_kit(const std::string& dir, const std::string& name, double rate, Kit& kit) {
    kit.name = name;
    for (auto& p : kit.pads) { p.data.clear(); p.frames = 0; p.name.clear(); }
    std::vector<std::string> rest;
    for (auto& f : list_dir(dir, false)) {
        if (f.size() < 5 || lower(f.substr(f.size() - 4)) != ".wav") continue;
        int pad = -1;
        if (f.size() > 2 && std::isdigit(static_cast<unsigned char>(f[0])) && std::isdigit(static_cast<unsigned char>(f[1])) && !std::isdigit(static_cast<unsigned char>(f[2])))
            pad = (f[0] - '0') * 10 + (f[1] - '0') - 1;
        if (pad >= 0 && pad < KitPads && kit.pads[size_t(pad)].frames == 0) {
            if (wav::read(dir + "/" + f, rate, kit.pads[size_t(pad)])) kit.pads[size_t(pad)].name = f.substr(0, f.size() - 4);
        } else rest.push_back(f);
    }
    for (auto& f : rest) {
        auto free_pad = std::find_if(kit.pads.begin(), kit.pads.end(), [](const Sample& s) { return s.frames == 0; });
        if (free_pad == kit.pads.end()) break;
        if (wav::read(dir + "/" + f, rate, *free_pad)) free_pad->name = f.substr(0, f.size() - 4);
    }
    return kit.longest() > 0;
}

// ---------- the built-in kit, made in code ----------
namespace synth {
struct Noise { uint32_t s = 0x2545f491; float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(int32_t(s)) / 2147483648.f; } };
// One-pole high and low pass, enough for drums.
struct OnePole { float a = 0, z = 0; void lp(float hz, double rate) { a = float(std::exp(-2 * M_PI * hz / rate)); }
    float low(float x) { z = x * (1 - a) + z * a; return z; } float high(float x) { return x - low(x); } };

template <class Voice>
inline Sample make(const char* name, double seconds, double rate, float pan, Voice&& voice) {
    Sample s; s.name = name; s.frames = int64_t(seconds * rate); s.data.resize(size_t(s.frames) * 2);
    float peak = 0;
    for (int64_t i = 0; i < s.frames; ++i) {
        float v = voice(double(i) / rate);
        s.data[size_t(i) * 2] = v * (pan > 0 ? 1 - pan : 1.f);
        s.data[size_t(i) * 2 + 1] = v * (pan < 0 ? 1 + pan : 1.f);
        peak = std::max(peak, std::fabs(v));
    }
    // Fade the last 5 ms so every sound ends at silence.
    int64_t fade = std::min<int64_t>(s.frames, int64_t(0.005 * rate));
    for (int64_t i = 0; i < fade; ++i) { float k = float(i) / float(fade); s.data[size_t(s.frames - 1 - i) * 2] *= k; s.data[size_t(s.frames - 1 - i) * 2 + 1] *= k; }
    (void)peak;
    return s;
}
inline float env(double t, double decay) { return float(std::exp(-t / decay)); }
} // namespace synth

inline Kit builtin_kit(double rate) {
    using namespace synth;
    Kit kit; kit.name = "Built-in";
    auto tone = [](double t, double f0, double f1, double sweep) {
        // phase of a sine sweeping from f0+f1 down to f0
        return std::sin(2 * M_PI * (f0 * t + f1 * sweep * (1 - std::exp(-t / sweep))));
    };
    Noise n; OnePole hp, lp;
    kit.pads[0] = make("Kick", 0.6, rate, 0, [&](double t) { return float(tone(t, 50, 120, 0.03) * env(t, 0.18) * 0.95 + (t < 0.002 ? 0.4 : 0)); });
    kit.pads[1] = make("Kick 2", 0.45, rate, 0, [&](double t) { return float(std::tanh(1.8 * tone(t, 58, 160, 0.02) * env(t, 0.12)) * 0.9); });
    hp.lp(1800, rate);
    kit.pads[2] = make("Snare", 0.35, rate, 0.05f, [&](double t) { return float(tone(t, 185, 60, 0.02) * env(t, 0.05) * 0.5 + hp.high(n.next()) * env(t, 0.11) * 0.6); });
    hp.lp(1200, rate);
    kit.pads[3] = make("Clap", 0.4, rate, -0.05f, [&](double t) {
        double burst = (t < 0.03) ? env(std::fmod(t, 0.01), 0.003) : env(t - 0.03, 0.12);
        return float(hp.high(n.next()) * burst * 0.7); });
    hp.lp(7000, rate);
    kit.pads[4] = make("Closed hat", 0.08, rate, 0.25f, [&](double t) { return float(hp.high(n.next()) * env(t, 0.018) * 0.55); });
    hp.lp(6500, rate);
    kit.pads[5] = make("Open hat", 0.5, rate, 0.25f, [&](double t) { return float(hp.high(n.next()) * env(t, 0.16) * 0.45); });
    kit.pads[6] = make("Rim", 0.1, rate, -0.15f, [&](double t) { return float((std::sin(2 * M_PI * 1700 * t) * 0.6 + std::sin(2 * M_PI * 820 * t) * 0.4) * env(t, 0.012) * 0.8); });
    hp.lp(4000, rate);
    kit.pads[7] = make("Shaker", 0.14, rate, 0.3f, [&](double t) { return float(hp.high(n.next()) * (1 - env(t, 0.01)) * env(t, 0.035) * 0.6); });
    kit.pads[8] = make("Low tom", 0.6, rate, -0.3f, [&](double t) { return float(tone(t, 90, 40, 0.06) * env(t, 0.2) * 0.8); });
    kit.pads[9] = make("Mid tom", 0.5, rate, -0.1f, [&](double t) { return float(tone(t, 130, 50, 0.05) * env(t, 0.17) * 0.8); });
    kit.pads[10] = make("High tom", 0.45, rate, 0.15f, [&](double t) { return float(tone(t, 180, 60, 0.04) * env(t, 0.14) * 0.8); });
    kit.pads[11] = make("Sub 808", 1.4, rate, 0, [&](double t) { return float(std::tanh(1.4 * tone(t, 49, 40, 0.015)) * env(t, 0.55) * 0.85); });
    kit.pads[12] = make("Cowbell", 0.35, rate, 0.2f, [&](double t) {
        double sq = (std::fmod(t * 540, 1.0) < 0.5 ? 1 : -1) + (std::fmod(t * 800, 1.0) < 0.5 ? 1 : -1);
        return float(sq * 0.2 * env(t, 0.08)); });
    kit.pads[13] = make("Bell", 1.2, rate, -0.2f, [&](double t) { return float((std::sin(2 * M_PI * 880 * t) + 0.5 * std::sin(2 * M_PI * 2390 * t)) * env(t, 0.35) * 0.35); });
    hp.lp(2500, rate);
    kit.pads[14] = make("Snap", 0.15, rate, 0.1f, [&](double t) { return float(hp.high(n.next()) * env(t, 0.02) * 0.8 + std::sin(2 * M_PI * 1500 * t) * env(t, 0.006) * 0.3); });
    hp.lp(5000, rate); lp.lp(9000, rate);
    kit.pads[15] = make("Crash", 1.8, rate, -0.25f, [&](double t) { return float(lp.low(hp.high(n.next())) * env(t, 0.6) * 0.4); });
    return kit;
}

} // namespace obloops

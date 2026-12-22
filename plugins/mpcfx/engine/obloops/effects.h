// SPDX-License-Identifier: AGPL-3.0-only
// OB Loops / OB Sampler effects: our own, for the pads, tracks, submixes, the master, the
// Knob FX and the input. One FxSlot holds the state of every effect type, so changing the
// type never allocates. Up to 9 settings each (FxKnobs), 0..1, shown as 3 rows of 3 so the
// MPC's K1-K3 turn one row at a time; the first row is the effect's main three (the ones
// it always had: old projects keep their sound). Audio thread only.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "obloops/instruments/fxpack/FxPackEngine.h"

namespace obloops {

// New types go at the end: projects store the number.
enum class FxType : uint8_t { None, Filter, Delay, Reverb, Lofi, Drive, Glue, Duck, Limit, EnvFilter, Punch, Tape, EQ, KillEQ, Width, Pitch,
                              Chorus, Flanger, Phaser, Tremolo, Count };
constexpr int FxTypes = int(FxType::Count);
constexpr int FxKnobs = 9, FxRows = 3;
constexpr std::array<const char*, size_t(FxType::Count)> fx_names {{"Off", "Filter", "Delay", "Reverb", "Lofi", "Drive", "Compressor", "Duck", "Limit", "Env Filter",
    "Punch", "Tape", "EQ", "Kill EQ", "Width", "Pitch", "Chorus", "Flanger", "Phaser", "Tremolo"}};
// The 16x16 pixel icon of each (brand_sprites.inc).
constexpr std::array<const char*, size_t(FxType::Count)> fx_icons {{"", "fx_filter", "fx_delay", "fx_reverb", "fx_lofi", "fx_drive", "fx_comp", "fx_duck", "fx_limit",
    "fx_envf", "fx_punch", "fx_tape", "fx_eq", "fx_killeq", "fx_width", "fx_pitch", "fx_chorus", "fx_flanger", "fx_phaser", "fx_tremolo"}};

// How a setting reads.
enum class FxUnit : uint8_t { Pct, Db, Hz, Ms, Choice, Semis, Cents, Bip, Ratio, Sweep, Raw };
struct FxParam {
    const char* name = "";
    float def = 0;
    FxUnit unit = FxUnit::Pct;
    float lo = 0, hi = 100;          // Hz, Ms and Ratio with lo > 0 turn on a log scale
    const char* const* list = nullptr; // Choice: the names
    uint8_t count = 0;               // Choice: how many
    bool lin = false;                // Ms with lo > 0 on a straight scale
};

// Tempo divisions, in beats.
constexpr std::array<double, 10> delay_beats {{0.125, 1.0 / 6, 0.25, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1.0, 1.5, 2.0}};
inline constexpr const char* delay_list[] = {"1/32", "1/16T", "1/16", "1/8T", "1/8", "1/8 dot", "1/4T", "1/4", "1/4 dot", "1/2"};
constexpr std::array<const char*, 10> delay_names {{"1/32", "1/16T", "1/16", "1/8T", "1/8", "1/8 dot", "1/4T", "1/4", "1/4 dot", "1/2"}};
constexpr std::array<double, 10> sync_beats {{4.0, 2.0, 4.0 / 3, 1.0, 2.0 / 3, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125}};
inline constexpr const char* sync_list[] = {"1 bar", "1/2", "1/2T", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
inline constexpr const char* lfo_list[] = {"Off", "1 bar", "1/2", "1/2T", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
// Duck's K3: how often it pumps, in beats; the last one follows a pad's hits (Kick).
constexpr std::array<double, 5> duck_beats {{2.0, 1.0, 0.5, 0.25, 0.0}};
constexpr std::array<const char*, 5> duck_names {{"1/2", "1/4", "1/8", "1/16", "Kick"}};
inline constexpr const char* duck_list[] = {"1/2", "1/4", "1/8", "1/16", "Kick"};
inline constexpr const char* slope_list[] = {"12 dB", "24 dB"};
inline constexpr const char* delay_mode_list[] = {"Ping-pong", "Stereo", "Mono"};
inline constexpr const char* drive_type_list[] = {"Tube", "Tape", "Fuzz", "Fold"};
inline constexpr const char* band_list[] = {"Full", "Lows", "Highs"};
inline constexpr const char* envf_mode_list[] = {"Band", "Low"};
inline constexpr const char* voices_list[] = {"1", "2", "3"};
inline constexpr const char* stages_list[] = {"4", "6", "8", "12"};
inline constexpr const char* shape_list[] = {"Sine", "Triangle", "Square", "Ramp"};

// Every type's settings, in the order of the knobs: row 1 K1-K3, row 2 K1-K3, row 3 K1-K3.
inline constexpr std::array<std::array<FxParam, FxKnobs>, size_t(FxType::Count)> fx_params {{
    {{}},
    {{ FxParam{"Sweep", 0.3f, FxUnit::Sweep}, FxParam{"Reso", 0.3f}, FxParam{"Drive", 0.f},
       FxParam{"Slope", 0.f, FxUnit::Choice, 0, 0, slope_list, 2}, FxParam{"LFO", 0.f, FxUnit::Choice, 0, 0, lfo_list, 11}, FxParam{"LFO depth", 0.5f},
       FxParam{"Env amount", 0.5f, FxUnit::Bip, -100, 100}, FxParam{"Env speed", 0.45f, FxUnit::Ms, 10, 800}, FxParam{"Mix", 1.f} }},
    {{ FxParam{"Time", 0.45f, FxUnit::Choice, 0, 0, delay_list, 10}, FxParam{"Feedback", 0.4f}, FxParam{"Mix", 0.3f},
       FxParam{"Mode", 0.f, FxUnit::Choice, 0, 0, delay_mode_list, 3}, FxParam{"Low cut", 0.f, FxUnit::Hz, 20, 1000}, FxParam{"High cut", 0.4f, FxUnit::Hz, 1000, 20000},
       FxParam{"Wobble", 0.f}, FxParam{"Drive", 0.f}, FxParam{"Width", 1.f} }},
    {{ FxParam{"Size", 0.5f}, FxParam{"Tone", 0.5f}, FxParam{"Mix", 0.3f},
       FxParam{"Pre-delay", 0.1f, FxUnit::Ms, 0, 200}, FxParam{"Low cut", 0.15f, FxUnit::Hz, 20, 1000}, FxParam{"Width", 1.f},
       FxParam{"Motion", 0.3f}, FxParam{"Diffusion", 0.6f}, FxParam{"Duck", 0.f} }},
    {{ FxParam{"Bits", 0.4f, FxUnit::Raw, 16, 4}, FxParam{"Rate", 0.4f}, FxParam{"Mix", 1.f},
       FxParam{"Cutoff", 0.655f, FxUnit::Hz, 500, 20000}, FxParam{"Noise", 0.f}, FxParam{"Crackle", 0.f},
       FxParam{"Wow", 0.f}, FxParam{"Drive", 0.f}, FxParam{"Mono", 0.f} }},
    {{ FxParam{"Drive", 0.4f}, FxParam{"Tone", 0.5f}, FxParam{"Level", 0.6f},
       FxParam{"Type", 0.f, FxUnit::Choice, 0, 0, drive_type_list, 4}, FxParam{"Low cut", 0.f, FxUnit::Hz, 20, 800}, FxParam{"Mix", 1.f},
       FxParam{"Bias", 0.f}, FxParam{"Low", 0.5f, FxUnit::Db, -12, 12}, FxParam{"High", 0.5f, FxUnit::Db, -12, 12} }},
    {{ FxParam{"Amount", 0.5f}, FxParam{"Speed", 0.5f}, FxParam{"Makeup", 0.5f, FxUnit::Db, -3, 15},
       FxParam{"Ratio", 0.378f, FxUnit::Ratio, 1.5f, 20}, FxParam{"Knee", 0.25f, FxUnit::Db, 0, 12}, FxParam{"Mix", 1.f},
       FxParam{"SC low cut", 0.f, FxUnit::Hz, 20, 500}, FxParam{"Detect", 0.f, FxUnit::Raw, 0, 1}, FxParam{} }},
    {{ FxParam{"Depth", 0.6f}, FxParam{"Release", 0.5f}, FxParam{"Rate", 0.3f, FxUnit::Choice, 0, 0, duck_list, 5},
       FxParam{"Curve", 0.333f}, FxParam{"Attack", 0.301f, FxUnit::Ms, 0.5f, 50}, FxParam{"Band", 0.f, FxUnit::Choice, 0, 0, band_list, 3},
       FxParam{}, FxParam{}, FxParam{} }},
    {{ FxParam{"Push", 0.3f, FxUnit::Db, 0, 12}, FxParam{"Release", 0.4f, FxUnit::Ms, 20, 520, nullptr, 0, true}, FxParam{"Ceiling", 0.9f, FxUnit::Db, -6, 0},
       FxParam{"Soft clip", 0.f}, FxParam{"Link", 1.f}, FxParam{},
       FxParam{}, FxParam{}, FxParam{} }},
    {{ FxParam{"Sense", 0.5f}, FxParam{"Reso", 0.6f}, FxParam{"Mix", 1.f},
       FxParam{"Range", 0.6f}, FxParam{"Speed", 0.5f}, FxParam{"Mode", 0.f, FxUnit::Choice, 0, 0, envf_mode_list, 2},
       FxParam{}, FxParam{}, FxParam{} }},
    {{ FxParam{"Punch", 0.5f}, FxParam{"Body", 0.3f}, FxParam{"Mix", 1.f},
       FxParam{"Grit", 0.25f}, FxParam{}, FxParam{},
       FxParam{}, FxParam{}, FxParam{} }},
    {{ FxParam{"Drive", 0.35f}, FxParam{"Wow", 0.2f}, FxParam{"Mix", 1.f},
       FxParam{"Warmth", 0.5f}, FxParam{"Hiss", 0.f}, FxParam{},
       FxParam{}, FxParam{}, FxParam{} }},
    {{ FxParam{"Low", 0.5f, FxUnit::Db, -12, 12}, FxParam{"Mid", 0.5f, FxUnit::Db, -12, 12}, FxParam{"High", 0.5f, FxUnit::Db, -12, 12},
       FxParam{"Low freq", 0.4648f, FxUnit::Hz, 30, 400}, FxParam{"Mid freq", 0.47321f, FxUnit::Hz, 200, 6000}, FxParam{"High freq", 0.667f, FxUnit::Hz, 2000, 16000},
       FxParam{"Mid Q", 0.283f, FxUnit::Ratio, 0.3f, 6}, FxParam{"Low cut", 0.f, FxUnit::Hz, 20, 1000}, FxParam{"High cut", 1.f, FxUnit::Hz, 1000, 20000} }},
    {{ FxParam{"Low", 0.5f, FxUnit::Raw}, FxParam{"Mid", 0.5f, FxUnit::Raw}, FxParam{"High", 0.5f, FxUnit::Raw},
       FxParam{"Low split", 0.495f, FxUnit::Hz, 80, 800}, FxParam{"High split", 0.44f, FxUnit::Hz, 1000, 8000}, FxParam{},
       FxParam{}, FxParam{}, FxParam{} }},
    {{ FxParam{"Width", 0.5f, FxUnit::Pct, 0, 200}, FxParam{"Bass mono", 0.f}, FxParam{"Mix", 1.f},
       FxParam{"Mono below", 0.483f, FxUnit::Hz, 60, 400}, FxParam{"Spread", 0.f, FxUnit::Ms, 0, 20}, FxParam{},
       FxParam{}, FxParam{}, FxParam{} }},
    {{ FxParam{"Semitones", 0.5f, FxUnit::Semis, -12, 12}, FxParam{"Fine", 0.5f, FxUnit::Cents, -50, 50}, FxParam{"Mix", 1.f},
       FxParam{"Grain", 0.4f, FxUnit::Ms, 20, 120, nullptr, 0, true}, FxParam{"Voice 2", 0.5f, FxUnit::Semis, -24, 24}, FxParam{"Voice 2 lvl", 0.f},
       FxParam{}, FxParam{}, FxParam{} }},
    {{ FxParam{"Rate", 0.54f, FxUnit::Hz, 0.05f, 5}, FxParam{"Depth", 0.4f}, FxParam{"Mix", 0.5f},
       FxParam{"Voices", 0.5f, FxUnit::Choice, 0, 0, voices_list, 3}, FxParam{"Delay", 0.489f, FxUnit::Ms, 5, 30}, FxParam{"Width", 1.f},
       FxParam{"Tone", 1.f, FxUnit::Hz, 1000, 20000}, FxParam{"Feedback", 0.f, FxUnit::Pct, 0, 70}, FxParam{} }},
    {{ FxParam{"Rate", 0.4f, FxUnit::Hz, 0.02f, 5}, FxParam{"Depth", 0.7f}, FxParam{"Feedback", 0.76f, FxUnit::Bip, -95, 95},
       FxParam{"Manual", 0.49f, FxUnit::Ms, 0.3f, 8}, FxParam{"Width", 1.f}, FxParam{"Mix", 0.5f},
       FxParam{}, FxParam{}, FxParam{} }},
    {{ FxParam{"Rate", 0.45f, FxUnit::Hz, 0.03f, 6}, FxParam{"Depth", 0.7f}, FxParam{"Mix", 0.5f},
       FxParam{"Stages", 0.375f, FxUnit::Choice, 0, 0, stages_list, 4}, FxParam{"Feedback", 0.3f, FxUnit::Pct, 0, 90}, FxParam{"Centre", 0.463f, FxUnit::Hz, 200, 4000},
       FxParam{"Width", 0.5f}, FxParam{}, FxParam{} }},
    {{ FxParam{"Rate", 0.55f, FxUnit::Choice, 0, 0, sync_list, 10}, FxParam{"Depth", 0.6f}, FxParam{"Shape", 0.f, FxUnit::Choice, 0, 0, shape_list, 4},
       FxParam{"Pan", 0.f}, FxParam{"Smooth", 0.3f}, FxParam{},
       FxParam{}, FxParam{}, FxParam{} }},
}};
// The rows' names, as the editor shows them.
inline constexpr std::array<std::array<const char*, FxRows>, size_t(FxType::Count)> fx_row_names {{
    {{"", "", ""}}, {{"Main", "Slope + LFO", "Envelope"}}, {{"Main", "Mode + tone", "Character"}}, {{"Main", "Space", "Motion"}},
    {{"Main", "Tone + noise", "Wear"}}, {{"Main", "Type", "Bias + EQ"}}, {{"Main", "Ratio + knee", "Detector"}}, {{"Main", "Shape", ""}},
    {{"Main", "Character", ""}}, {{"Main", "Range", ""}}, {{"Main", "Grit", ""}}, {{"Main", "Colour", ""}},
    {{"Gain", "Frequency", "Q + cuts"}}, {{"Bands", "Splits", ""}}, {{"Main", "Bass + spread", ""}}, {{"Main", "Grain + voice 2", ""}},
    {{"Main", "Voices", "Tone + feedback"}}, {{"Main", "Manual", ""}}, {{"Main", "Stages", "Stereo"}}, {{"Main", "Pan", ""}},
}};

// How many settings a type has (its last named one + 1), and how many rows that makes.
inline int fx_param_count(FxType t) {
    int n = 0;
    for (int k = 0; k < FxKnobs; ++k) if (fx_params[size_t(t)][size_t(k)].name[0]) n = k + 1;
    return n;
}
inline int fx_row_count(FxType t) { return (fx_param_count(t) + 2) / 3; }
inline const FxParam& fx_param(FxType t, int k) { return fx_params[size_t(t)][size_t(std::clamp(k, 0, FxKnobs - 1))]; }
inline float fx_default(FxType t, int k) { return fx_param(t, k).def; }

// The first row's names and defaults (OB Stage keeps three knobs).
constexpr std::array<std::array<const char*, 3>, size_t(FxType::Count)> make_fx_knobs() {
    std::array<std::array<const char*, 3>, size_t(FxType::Count)> o {};
    for (size_t t = 0; t < size_t(FxType::Count); ++t) for (size_t k = 0; k < 3; ++k) o[t][k] = fx_params[t][k].name;
    return o;
}
constexpr std::array<std::array<float, 3>, size_t(FxType::Count)> make_fx_defaults() {
    std::array<std::array<float, 3>, size_t(FxType::Count)> o {};
    for (size_t t = 0; t < size_t(FxType::Count); ++t) for (size_t k = 0; k < 3; ++k) o[t][k] = fx_params[t][k].def;
    return o;
}
inline constexpr auto fx_knobs = make_fx_knobs();
inline constexpr auto fx_defaults = make_fx_defaults();

// A setting's value on its own scale (Hz, ms, dB...), from 0..1.
inline float fx_scaled(const FxParam& p, float x) {
    x = std::clamp(x, 0.f, 1.f);
    switch (p.unit) {
    case FxUnit::Hz: case FxUnit::Ms: case FxUnit::Ratio:
        if (p.lo > 0 && !p.lin) return p.lo * std::pow(p.hi / p.lo, x);
        return p.lo + (p.hi - p.lo) * x;
    case FxUnit::Pct: return p.lo + (p.hi - p.lo) * x;
    default: return p.lo + (p.hi - p.lo) * x;
    }
}
inline int fx_choice(const FxParam& p, float x) { return std::clamp(int(std::clamp(x, 0.f, 1.f) * float(p.count)), 0, std::max(0, int(p.count) - 1)); }
// The 0..1 that picks choice i (its middle).
inline float fx_choice_at(const FxParam& p, int i) { return (float(i) + 0.5f) / float(std::max<uint8_t>(1, p.count)); }

// What a setting reads, for the screen.
inline std::string fx_value_text(FxType t, int k, float x) {
    const FxParam& p = fx_param(t, k);
    char b[32];
    auto num = [&](float v, const char* unit) {
        if (std::fabs(v) >= 100 || std::fabs(v - std::round(v)) < 0.05f) std::snprintf(b, sizeof b, "%d%s", int(std::lround(v)), unit);
        else std::snprintf(b, sizeof b, "%.1f%s", double(v), unit);
        return std::string(b);
    };
    switch (p.unit) {
    case FxUnit::Choice: return p.list ? p.list[fx_choice(p, x)] : "";
    case FxUnit::Sweep:
        if (x > 0.47f && x < 0.53f) return "Open";
        if (x < 0.5f) { std::snprintf(b, sizeof b, "Low %d", int(std::lround((0.47f - x) / 0.47f * 100))); return b; }
        std::snprintf(b, sizeof b, "High %d", int(std::lround((x - 0.53f) / 0.47f * 100))); return b;
    case FxUnit::Db: {
        float v = fx_scaled(p, x);
        if (p.lo == -p.hi && std::fabs(x - 0.5f) < 0.02f) return "Flat";
        std::snprintf(b, sizeof b, "%s%.1f dB", v > 0.05f ? "+" : "", double(v)); return b;
    }
    case FxUnit::Hz: {
        float v = fx_scaled(p, x);
        if (v >= 1000) { std::snprintf(b, sizeof b, v >= 9950 ? "%.0f kHz" : "%.1f kHz", double(v / 1000)); return b; }
        if (v >= 20) { std::snprintf(b, sizeof b, "%d Hz", int(std::lround(v))); return b; }
        return num(v, " Hz");
    }
    case FxUnit::Ms: { float v = fx_scaled(p, x); if (v >= 1000) { std::snprintf(b, sizeof b, "%.2f s", double(v / 1000)); return b; } return num(v, " ms"); }
    case FxUnit::Semis: { int v = int(std::lround(fx_scaled(p, x))); std::snprintf(b, sizeof b, "%s%d st", v > 0 ? "+" : "", v); return b; }
    case FxUnit::Cents: { int v = int(std::lround(fx_scaled(p, x))); std::snprintf(b, sizeof b, "%s%d ct", v > 0 ? "+" : "", v); return b; }
    case FxUnit::Bip: { int v = int(std::lround(fx_scaled(p, x))); std::snprintf(b, sizeof b, "%s%d%%", v > 0 ? "+" : "", v); return b; }
    case FxUnit::Ratio: { float v = fx_scaled(p, x); std::snprintf(b, sizeof b, v < 10 ? "%.1f:1" : "%.0f:1", double(v)); return b; }
    case FxUnit::Raw:
        if (t == FxType::Lofi && k == 0) { std::snprintf(b, sizeof b, "%d bit", int(std::lround(16.f - x * 12.f))); return b; }
        if (t == FxType::KillEQ) {
            if (x < 0.02f) return "Kill";
            if (std::fabs(x - 0.5f) < 0.02f) return "Flat";
            float db = x < 0.5f ? 20.f * std::log10((x / 0.5f) * (x / 0.5f)) : 20.f * std::log10(1.f + (x - 0.5f) * 2.f);
            std::snprintf(b, sizeof b, "%s%d dB", db > 0 ? "+" : "", int(std::lround(db))); return b;
        }
        if (t == FxType::Glue && k == 7) return x < 0.05f ? "Peak" : x > 0.95f ? "RMS" : "Peak/RMS " + std::to_string(int(std::lround(x * 100))) + "%";
        return std::to_string(int(std::lround(x * 100)));
    case FxUnit::Pct: default: {
        float v = fx_scaled(p, x);
        std::snprintf(b, sizeof b, "%d%%", int(std::lround(v))); return b;
    }
    }
}

// The effect picker's groups (the list), each opening a grid of icons.
struct FxCategory { const char* name; const char* blurb; std::array<FxType, 6> types; int count; };
constexpr int FxCategories = 6;
inline constexpr std::array<FxCategory, FxCategories> fx_categories {{
    {"Space", "Delay and reverb", {{FxType::Reverb, FxType::Delay}}, 2},
    {"EQ & Filter", "Shape the tone", {{FxType::EQ, FxType::Filter, FxType::EnvFilter, FxType::KillEQ}}, 4},
    {"Dynamics", "Squash, duck, limit", {{FxType::Glue, FxType::Limit, FxType::Duck, FxType::Punch}}, 4},
    {"Colour", "Drive, tape, lofi", {{FxType::Drive, FxType::Tape, FxType::Lofi}}, 3},
    {"Modulation", "Movement", {{FxType::Chorus, FxType::Flanger, FxType::Phaser, FxType::Tremolo}}, 4},
    {"Stereo & Pitch", "Width and shift", {{FxType::Width, FxType::Pitch}}, 2},
}};
// Every effect, in the list's order (the picker's "All effects").
inline std::vector<FxType> fx_all() {
    std::vector<FxType> o;
    for (const auto& c : fx_categories) for (int i = 0; i < c.count; ++i) o.push_back(c.types[size_t(i)]);
    return o;
}

// The beat for the effects that follow it: where the transport is (frames), and
// whether the Duck's trigger pad started a hit this frame. One per engine.
struct FxClock { int64_t pos = 0; bool kick = false; };

class FxSlot {
public:
    void prepare(double rate) {
        rate_ = rate;
        delay_.assign(size_t(2.5 * rate) * 2, 0.f);
        // Reverb: 4 x 4 feedback delay network, lengths in ms (mutually prime-ish), room to wobble.
        const std::array<double, 4> ms {{29.7, 37.1, 41.1, 43.7}};
        for (size_t i = 0; i < 4; ++i) { verb_len_[i] = int(ms[i] * 1e-3 * rate * 2.2); verb_[i].assign(size_t(verb_len_[i]) + 32, 0.f); }
        const std::array<double, 2> pre {{5.0, 7.7}};
        for (size_t i = 0; i < 2; ++i) { ap_len_[i] = int(pre[i] * 1e-3 * rate); ap_[i].assign(size_t(ap_len_[i]) * 2, 0.f); }
        predelay_.assign(size_t(0.21 * rate) + 2, 0.f);
        envf_.prepare(rate); punch_.prepare(rate); tape_.prepare(rate);
        reset();
    }
    FxType type() const { return type_; }
    void set_type(FxType t) {
        if (t == type_) return;
        type_ = t;
        for (size_t k = 0; k < size_t(FxKnobs); ++k) { knob_[k] = fx_params[size_t(t)][k].def; smooth_[k] = knob_[k]; }
        count_ = fx_param_count(t);
        reset();
    }
    void set_knob(int k, float v) { if (k >= 0 && k < FxKnobs) knob_[size_t(k)] = std::clamp(v, 0.f, 1.f); }
    void settle() { smooth_ = knob_; } // knobs at their values at once, no glide (setting up)
    float knob(int k) const { return k >= 0 && k < FxKnobs ? knob_[size_t(k)] : 0.f; }
    void set_bypass(bool b) { bypass_ = b; }
    bool bypass() const { return bypass_; }
    void set_beat(double frames) { beat_frames_ = frames; }
    void set_clock(const FxClock* c) { clock_ = c; }
    // Send mode (Delay and Reverb): K3 is how much goes in, and what is
    // already in keeps ringing when it is turned down.
    void set_send(bool send) { send_ = send; }

    void process(float& l, float& r) {
        for (size_t k = 0; k < size_t(count_); ++k) smooth_[k] += (knob_[k] - smooth_[k]) * 0.002f;
        ++tick_;
        if (send_) {
            // An idle send costs nothing once its tail has died away.
            float in = std::max(std::fabs(l), std::fabs(r)) * smooth_[2];
            if (in > 1e-5f) idle_ = 0; else if (idle_ < int64_t(rate_ * 12)) ++idle_;
            if (idle_ >= int64_t(rate_ * 12)) return;
            if (type_ == FxType::Delay) delay(l, r); else if (type_ == FxType::Reverb) reverb(l, r);
            return;
        }
        float target = bypass_ || type_ == FxType::None ? 0.f : 1.f;
        wet_ += (target - wet_) * 0.003f;
        if (wet_ < 1e-4f && target == 0.f) return;
        float dl = l, dr = r;
        namespace fp = openbeat::fxpack;
        switch (type_) {
        case FxType::Filter: filter(dl, dr); break;
        case FxType::Delay: delay(dl, dr); break;
        case FxType::Reverb: reverb(dl, dr); break;
        case FxType::Lofi: lofi(dl, dr); break;
        case FxType::Drive: drive(dl, dr); break;
        case FxType::Glue: glue(dl, dr); break;
        case FxType::Duck: duck(dl, dr); break;
        case FxType::Limit: limit(dl, dr); break;
        case FxType::EnvFilter:
            envf_.setParam(fp::EnvelopeFilter::Sensitivity, smooth_[0]); envf_.setParam(fp::EnvelopeFilter::Resonance, smooth_[1]); envf_.setParam(fp::EnvelopeFilter::Mix, smooth_[2]);
            envf_.setParam(fp::EnvelopeFilter::Range, smooth_[3]); envf_.setParam(fp::EnvelopeFilter::Speed, smooth_[4]);
            envf_.setParam(fp::EnvelopeFilter::Mode, float(choice(5)));
            envf_.process(&dl, &dr, 1);
            break;
        case FxType::Punch:
            punch_.setParam(fp::DrumPunch::Punch, smooth_[0]); punch_.setParam(fp::DrumPunch::Body, smooth_[1]); punch_.setParam(fp::DrumPunch::Mix, smooth_[2]);
            punch_.setParam(fp::DrumPunch::Grit, smooth_[3]);
            punch_.process(&dl, &dr, 1);
            break;
        case FxType::Tape:
            tape_.setParam(fp::Tape::Drive, smooth_[0]); tape_.setParam(fp::Tape::Wow, smooth_[1]); tape_.setParam(fp::Tape::Mix, smooth_[2]);
            tape_.setParam(fp::Tape::Warmth, smooth_[3]); tape_.setParam(fp::Tape::Hiss, smooth_[4]);
            tape_.process(&dl, &dr, 1);
            break;
        case FxType::EQ: eq(dl, dr); break;
        case FxType::KillEQ: kill_eq(dl, dr); break;
        case FxType::Width: width(dl, dr); break;
        case FxType::Pitch: pitch(dl, dr); break;
        case FxType::Chorus: chorus(dl, dr); break;
        case FxType::Flanger: flanger(dl, dr); break;
        case FxType::Phaser: phaser(dl, dr); break;
        case FxType::Tremolo: tremolo(dl, dr); break;
        default: break;
        }
        if (!std::isfinite(dl) || !std::isfinite(dr)) { reset(); dl = l; dr = r; } // never let a blow-up through
        l += (dl - l) * wet_; r += (dr - r) * wet_;
    }

private:
    // ---------- helpers ----------
    float scaled(int k) const { return fx_scaled(fx_params[size_t(type_)][size_t(k)], smooth_[size_t(k)]); }
    int choice(int k) const { return fx_choice(fx_params[size_t(type_)][size_t(k)], knob_[size_t(k)]); }
    float onepole(float hz) const { return 1.f - std::exp(-2.f * float(M_PI) * std::clamp(hz, 1.f, float(rate_) * 0.45f) / float(rate_)); }
    // A one-pole coefficient that is worked out again only when its frequency moves.
    struct Coef { float hz = -1, a = 1; };
    float coef(Coef& c, float hz) { if (std::fabs(hz - c.hz) > c.hz * 1e-3f + 1e-3f) { c.hz = hz; c.a = onepole(hz); } return c.a; }
    // The phase (0..1) of something that turns once every `beats` beats, from our own frame count.
    double sync_phase(double beats) const { return std::fmod(double(tick_) / std::max(1.0, beats * beat_frames_), 1.0); }
    float noise() { rng_ = rng_ * 1664525u + 1013904223u; return float(int32_t(rng_)) * (1.f / 2147483648.f); }
    // A read from the stereo delay line `back` frames behind the write head (fractional).
    float tap(int ch, double back) const {
        const int n = int(delay_.size() / 2);
        double at = double(dpos_) - back;
        while (at < 0) at += n;
        int i0 = int(at) % n, i1 = (i0 + 1) % n; float f = float(at - std::floor(at));
        return delay_[size_t(i0) * 2 + size_t(ch)] * (1 - f) + delay_[size_t(i1) * 2 + size_t(ch)] * f;
    }
    void write(float l, float r) { delay_[size_t(dpos_) * 2] = l; delay_[size_t(dpos_) * 2 + 1] = r; }
    void advance() { if (++dpos_ >= int(delay_.size() / 2)) dpos_ = 0; }
    static float lfo_shape(int shape, double ph) { // 0..1
        switch (shape) {
        case 1: return float(ph < 0.5 ? ph * 2 : 2 - ph * 2);
        case 2: return ph < 0.5 ? 1.f : 0.f;
        case 3: return float(1 - ph);
        default: return float(0.5 + 0.5 * std::sin(2 * M_PI * ph));
        }
    }

    void reset() {
        std::fill(delay_.begin(), delay_.end(), 0.f);
        for (auto& v : verb_) std::fill(v.begin(), v.end(), 0.f);
        for (auto& v : ap_) std::fill(v.begin(), v.end(), 0.f);
        std::fill(predelay_.begin(), predelay_.end(), 0.f);
        ic1_ = ic2_ = ic3_ = ic4_ = {}; hold_ = {}; hold_count_ = 0; env_ = 0; damp_ = {}; tone_ = {}; dtone_ = {}; dhp_ = {};
        duck_t_ = 1e9; duck_step_ = -1; lim_gain_ = {{1, 1}};
        envf_.reset(); punch_.reset(); tape_.reset();
        for (auto& b : eq_) b.z = {};
        eq_at_.fill(-1);
        xo_ = {}; ppos_ = 0; pphase_ = {}; fenv_ = 0; lfo_ph_ = 0; fb_ = {}; ap_z_ = {}; trem_g_ = {{1, 1}}; dc_ = {}; hp_ = {}; lp_ = {};
        crackle_ = 0; wow_ph_ = 0; rms_ = 0; sc_ = {};
    }

    // ---------- Filter: Sweep (left low-pass, middle open, right high-pass), Reso, Drive; Slope, LFO, Env ----------
    void filter(float& l, float& r) {
        const float dl = l, dr = r;
        float s = smooth_[0], mod = 0;
        if (int lfo = choice(4)) mod += float(std::sin(2 * M_PI * sync_phase(sync_beats[size_t(lfo - 1)]))) * smooth_[5] * 0.47f;
        const float amt = (smooth_[6] - 0.5f) * 2.f;
        if (std::fabs(amt) > 0.01f) {
            float in = std::max(std::fabs(l), std::fabs(r));
            float rel = coef(env_rel_, 1000.f / scaled(7)), atk = coef(env_atk_, 200.f);
            fenv_ += (in - fenv_) * (in > fenv_ ? atk : rel);
            mod += amt * std::min(1.f, fenv_ * 3.f) * 0.47f;
        }
        if (mod != 0) {
            if (s > 0.47f && s < 0.53f) s = 0.47f - std::fabs(mod);
            else if (s <= 0.47f) s = std::clamp(s + mod, 0.f, 0.469f);
            else s = std::clamp(s + mod, 0.531f, 1.f);
        }
        float drive = 1.f + smooth_[2] * 4.f;
        if (s > 0.47f && s < 0.53f) { // open in the middle
            if (smooth_[2] > 0.01f) { l = std::tanh(l * drive) / std::tanh(drive); r = std::tanh(r * drive) / std::tanh(drive); }
        } else {
            bool high = s >= 0.53f;
            bool moving = mod != 0;
            if ((!moving || (tick_ & 7) == 0) && (std::fabs(s - coef_s_) > 1e-4f || std::fabs(smooth_[1] - coef_res_) > 1e-4f)) {
                coef_s_ = s; coef_res_ = smooth_[1];
                float a = high ? (s - 0.53f) / 0.47f : (0.47f - s) / 0.47f; // 0 at the middle, 1 at the ends
                float hz = high ? 20.f * std::pow(400.f, a) : 20000.f * std::pow(0.004f, a);
                hz = std::clamp(hz, 20.f, float(rate_ * 0.45));
                float g = std::tan(float(M_PI) * hz / float(rate_));
                float q = 0.6f + smooth_[1] * 5.4f;
                coef_k_ = 1.f / q;
                coef_a1_ = 1.f / (1.f + g * (g + coef_k_)); coef_a2_ = g * coef_a1_; coef_a3_ = g * coef_a2_;
            }
            const bool steep = choice(3) == 1;
            float k = coef_k_, a1 = coef_a1_, a2 = coef_a2_, a3 = coef_a3_;
            auto svf = [&](float x, float& c1, float& c2, float kk) {
                float v3 = x - c2;
                float v1 = a1 * c1 + a2 * v3;
                float v2 = c2 + a2 * c1 + a3 * v3;
                c1 = 2.f * v1 - c1; c2 = 2.f * v2 - c2;
                return high ? x - kk * v1 - v2 : v2;
            };
            auto run = [&](float x, size_t ch) {
                if (smooth_[2] > 0.01f) x = std::tanh(x * drive) / std::tanh(drive);
                float y = svf(x, ic1_[ch], ic2_[ch], k);
                if (steep) y = svf(y, ic3_[ch], ic4_[ch], k);
                return y * (1.f - 0.45f * smooth_[1]); // resonance is loud: level it out
            };
            l = run(l, 0); r = run(r, 1);
        }
        const float mix = smooth_[8];
        l = dl + (l - dl) * mix; r = dr + (r - dr) * mix;
    }

    // ---------- Delay: Time (tempo), Feedback, Mix; Mode, Low cut, High cut; Wobble, Drive, Width ----------
    void delay(float& l, float& r) {
        int frames = int(delay_.size() / 2);
        double want = std::clamp(delay_beats[size_t(choice(0))] * beat_frames_, 64.0, double(frames - 600));
        dtime_ += (want - dtime_) * 0.0005; // glides when the tempo or time changes
        if (dtime_ < 64) dtime_ = want;
        double t = dtime_;
        if (smooth_[6] > 0.001f) { wow_ph_ += 0.6 / rate_; if (wow_ph_ > 1) wow_ph_ -= 1; t += double(smooth_[6]) * 0.004 * rate_ * (1 + std::sin(2 * M_PI * wow_ph_)); }
        float yl = tap(0, t), yr = tap(1, t);
        // Each repeat through the tone filters (the high cut darkens them, like tape).
        float hc = coef(hc_, scaled(5)), lc = coef(lc_, scaled(4));
        dtone_[0] += (yl - dtone_[0]) * hc; dtone_[1] += (yr - dtone_[1]) * hc;
        dhp_[0] += (dtone_[0] - dhp_[0]) * lc; dhp_[1] += (dtone_[1] - dhp_[1]) * lc;
        float ol = dtone_[0] - (smooth_[4] > 0.005f ? dhp_[0] : 0.f), orr = dtone_[1] - (smooth_[4] > 0.005f ? dhp_[1] : 0.f);
        float fb = smooth_[1] * 0.92f;
        float send = send_ ? smooth_[2] : 1.f;
        float pre = 1.f + smooth_[7] * 3.f, post = 1.f / (1.f + smooth_[7] * 1.5f);
        int mode = choice(3);
        float il = l * send, ir = r * send;
        if (mode == 2) il = ir = (il + ir) * 0.5f;
        float wl = mode == 0 ? il + orr * fb : il + ol * fb;     // ping-pong: left takes right's repeat
        float wr = mode == 0 ? ir + ol * fb : ir + orr * fb;
        write(std::tanh(wl * pre) * post, std::tanh(wr * pre) * post);
        advance();
        // Width of the repeats: mono .. as they are.
        float m = (ol + orr) * 0.5f, sd = (ol - orr) * 0.5f * smooth_[8];
        ol = m + sd; orr = m - sd;
        if (send_) { l += ol * 0.8f; r += orr * 0.8f; return; }
        float mix = smooth_[2];
        l = l * (1 - mix * 0.5f) + ol * mix;
        r = r * (1 - mix * 0.5f) + orr * mix;
    }

    // ---------- Reverb: Size, Tone, Mix; Pre-delay, Low cut, Width; Motion, Diffusion, Duck ----------
    void reverb(float& l, float& r) {
        float size = 0.55f + smooth_[0] * 0.42f;           // feedback
        float bright = 0.15f + smooth_[1] * 0.75f;         // damping low-pass coefficient
        float in = (l + r) * 0.5f * (send_ ? smooth_[2] : 1.f);
        // Pre-delay.
        {
            const int n = int(predelay_.size());
            predelay_[size_t(pre_pos_)] = in;
            int back = std::clamp(int(scaled(3) * 1e-3f * float(rate_)), 0, n - 1);
            int at = pre_pos_ - back; if (at < 0) at += n;
            in = predelay_[size_t(at)];
            if (++pre_pos_ >= n) pre_pos_ = 0;
        }
        // Two allpasses diffuse the input.
        float diff = 0.3f + smooth_[7] * 0.45f;
        for (size_t a = 0; a < 2; ++a) {
            auto& buf = ap_[a]; int n = ap_len_[a];
            float y = buf[size_t(ap_pos_[a])];
            float x = in + y * diff;
            buf[size_t(ap_pos_[a])] = x;
            in = y - x * diff;
            ap_pos_[a] = (ap_pos_[a] + 1) % n;
        }
        // Motion: two of the lines wobble a few samples, so the tail shimmers instead of ringing.
        std::array<float, 4> o;
        const float motion = smooth_[6] * 14.f;
        wow_ph_ += 0.9 / rate_; if (wow_ph_ > 1) wow_ph_ -= 1;
        for (size_t i = 0; i < 4; ++i) {
            const int len = verb_len_[i];
            if (motion > 0.01f && (i == 1 || i == 3)) {
                float m = motion * float(0.5 + 0.5 * std::sin(2 * M_PI * (wow_ph_ + (i == 3 ? 0.37 : 0.0))));
                float at = float(verb_pos_[i]) + m;
                int i0 = int(at), i1 = i0 + 1; float f = at - float(i0);
                i0 %= len; i1 %= len;
                o[i] = verb_[i][size_t(i0)] * (1 - f) + verb_[i][size_t(i1)] * f;
            } else o[i] = verb_[i][size_t(verb_pos_[i])];
        }
        // Householder mix.
        float sum = (o[0] + o[1] + o[2] + o[3]) * 0.5f;
        for (size_t i = 0; i < 4; ++i) {
            float x = (o[i] - sum) * size;
            damp_[i] += (x - damp_[i]) * bright;
            verb_[i][size_t(verb_pos_[i])] = damp_[i] + in * 0.35f;
            verb_pos_[i] = (verb_pos_[i] + 1) % verb_len_[i];
        }
        float wl = (o[0] + o[2]) * 0.6f, wr = (o[1] + o[3]) * 0.6f;
        // Low cut on the tail, then its width.
        float lc = coef(lc_, scaled(4));
        hp_[0] += (wl - hp_[0]) * lc; hp_[1] += (wr - hp_[1]) * lc;
        wl -= hp_[0]; wr -= hp_[1];
        float m = (wl + wr) * 0.5f, sd = (wl - wr) * 0.5f * smooth_[5];
        wl = m + sd; wr = m - sd;
        // Duck: the tail steps back while you play.
        if (smooth_[8] > 0.005f) {
            float x = std::max(std::fabs(l), std::fabs(r));
            env_ += (x - env_) * (x > env_ ? coef(env_atk_, 100.f) : coef(env_rel_, 3.f));
            float g = 1.f - smooth_[8] * std::min(1.f, env_ * 4.f);
            wl *= g; wr *= g;
        }
        if (send_) { l += wl * 0.8f; r += wr * 0.8f; return; }
        float mix = smooth_[2];
        l = l * (1 - mix * 0.4f) + wl * mix;
        r = r * (1 - mix * 0.4f) + wr * mix;
    }

    // ---------- Lofi: Bits, Rate, Mix; Cutoff, Noise, Crackle; Wow, Drive, Mono ----------
    void lofi(float& l, float& r) {
        float il = l, ir = r;
        if (smooth_[7] > 0.005f) { float d = 1.f + smooth_[7] * 6.f; il = std::tanh(il * d) / std::tanh(d); ir = std::tanh(ir * d) / std::tanh(d); }
        if (smooth_[8] > 0.005f) { float m = (il + ir) * 0.5f; il += (m - il) * smooth_[8]; ir += (m - ir) * smooth_[8]; }
        if (smooth_[6] > 0.005f) { // wow: a slow wobble through a short delay
            write(il, ir);
            wow_ph_ += 0.7 / rate_; if (wow_ph_ > 1) wow_ph_ -= 1;
            double back = 2 + double(smooth_[6]) * 0.006 * rate_ * (0.5 + 0.5 * std::sin(2 * M_PI * wow_ph_) + 0.15 * std::sin(2 * M_PI * wow_ph_ * 7.3));
            il = tap(0, back); ir = tap(1, back);
            advance();
        }
        float bits = 16.f - smooth_[0] * 12.f;                     // 16 .. 4 bits
        float levels = std::pow(2.f, bits - 1);
        int hold = 1 + int(smooth_[1] * smooth_[1] * 15.f);        // 44.1k .. ~2.8k
        if (hold_count_++ % uint32_t(hold) == 0) { hold_[0] = std::round(il * levels) / levels; hold_[1] = std::round(ir * levels) / levels; }
        // A soft low-pass takes the edge off, like an old sampler's output (two poles).
        float a = coef(hc_, scaled(3));
        tone_[0] += (hold_[0] - tone_[0]) * a; tone_[1] += (hold_[1] - tone_[1]) * a;
        dtone_[0] += (tone_[0] - dtone_[0]) * a; dtone_[1] += (tone_[1] - dtone_[1]) * a;
        float ol = dtone_[0], orr = dtone_[1];
        if (smooth_[4] > 0.002f) { float n = smooth_[4] * 0.03f; ol += noise() * n; orr += noise() * n; }
        if (smooth_[5] > 0.002f) { // crackle: rare little clicks, dying fast
            if (noise() > 1.f - smooth_[5] * 0.0012f) crackle_ = noise() * 0.35f * smooth_[5];
            crackle_ *= 0.82f;
            ol += crackle_; orr += crackle_ * 0.8f;
        }
        float mix = smooth_[2];
        l += (ol - l) * mix; r += (orr - r) * mix;
    }

    // ---------- Drive: Drive, Tone, Level; Type, Low cut, Mix; Bias, Low, High ----------
    void drive(float& l, float& r) {
        const float dl = l, dr = r;
        float d = 1.f + smooth_[0] * smooth_[0] * 24.f;
        float tone = 0.08f + smooth_[1] * 0.9f;
        float level = smooth_[2] * 1.4f;
        const int type = choice(3);
        const float bias = smooth_[6] * 0.6f;
        float il = l, ir = r;
        if (smooth_[4] > 0.005f) { // low cut before the drive: tighter
            float a = coef(lc_, scaled(4));
            hp_[0] += (il - hp_[0]) * a; hp_[1] += (ir - hp_[1]) * a;
            il -= hp_[0]; ir -= hp_[1];
        }
        auto sat = [&](float x) {
            x = x * d + bias;
            switch (type) {
            case 1: return x / (1.f + std::fabs(x)) * 1.3f;                                  // tape: round
            case 2: return std::clamp(std::tanh(x * 2.5f) * 1.15f, -1.f, 1.f);               // fuzz: square-ish
            case 3: return float(std::sin(std::clamp(x, -12.f, 12.f) * 0.5f * float(M_PI)));   // fold
            default: return x > 0 ? std::tanh(x) : std::tanh(x * 0.8f) / 0.8f;                 // tube: a little uneven
            }
        };
        float yl = sat(il), yr = sat(ir);
        // The bias leaves a DC offset: a slow high-pass takes it out.
        const float dca = coef(dc_coef_, 12.f);
        dc_[0] += (yl - dc_[0]) * dca; dc_[1] += (yr - dc_[1]) * dca;
        yl -= dc_[0]; yr -= dc_[1];
        tone_[0] += (yl - tone_[0]) * tone; tone_[1] += (yr - tone_[1]) * tone;
        float comp = 1.f / std::sqrt(d) * 1.5f;
        float ol = tone_[0] * comp * level, orr = tone_[1] * comp * level;
        // Low and high shelves after.
        for (int b = 0; b < 2; ++b) {
            float k = smooth_[size_t(7 + b)];
            if (std::fabs(k - 0.5f) < 0.02f) continue;
            if (std::fabs(k - eq_at_[size_t(b)]) > 1e-4f) { eq_at_[size_t(b)] = k; eq_[size_t(b)].set(b == 0 ? 0 : 2, rate_, b == 0 ? 120 : 5000, (double(k) - 0.5) * 24.0); }
            ol = eq_[size_t(b)].tick(ol, 0); orr = eq_[size_t(b)].tick(orr, 1);
        }
        const float mix = smooth_[5];
        l = dl + (ol - dl) * mix; r = dr + (orr - dr) * mix;
    }

    // ---------- Compressor (Glue): Amount, Speed, Makeup; Ratio, Knee, Mix; SC low cut, Detect ----------
    void glue(float& l, float& r) {
        const float dl = l, dr = r;
        float thr_db = -smooth_[0] * 30.f;                 // 0 .. -30 dB
        float ratio = scaled(3);
        float knee = scaled(4);
        float atk = coef(atk_c_, 1.f / (2.f * float(M_PI) * float(0.030 - smooth_[1] * 0.027)));
        float rel = coef(rel_c_, 1.f / (2.f * float(M_PI) * float(0.6 - smooth_[1] * 0.5)));
        float sl = l, sr = r;
        if (smooth_[6] > 0.005f) { // the detector doesn't hear the lows: the kick no longer pumps everything
            float a = coef(lc_, scaled(6));
            sc_[0] += (sl - sc_[0]) * a; sc_[1] += (sr - sc_[1]) * a;
            sl -= sc_[0]; sr -= sc_[1];
        }
        float peak = std::max(std::fabs(sl), std::fabs(sr));
        rms_ += (0.5f * (sl * sl + sr * sr) - rms_) * coef(rms_c_, 30.f);
        float level = peak + (std::sqrt(std::max(0.f, rms_)) * 1.414f - peak) * smooth_[7];
        env_ += (level - env_) * (level > env_ ? atk : rel);
        float gain = 1.f;
        if (env_ > 1e-6f) {
            float in_db = 20.f * std::log10(env_), over = in_db - thr_db, red = 0;
            if (knee > 0.01f && std::fabs(over) <= knee * 0.5f) red = (1.f / ratio - 1.f) * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.f * knee);
            else if (over > 0) red = (1.f / ratio - 1.f) * over;
            gain = std::pow(10.f, red / 20.f);
        }
        float makeup = std::pow(10.f, scaled(2) / 20.f);
        float ol = l * gain * makeup, orr = r * gain * makeup;
        const float mix = smooth_[5];
        l = dl + (ol - dl) * mix; r = dr + (orr - dr) * mix;
    }

    // ---------- Duck: Depth, Release, Rate; Curve, Attack, Band ----------
    // Pumps: at each step (or each hit of the trigger pad) the level drops by the depth
    // and comes back up over the release, on a curve, like a compressor keyed off a kick.
    void duck(float& l, float& r) {
        size_t pick = size_t(choice(2));
        double period = duck_beats[pick] * beat_frames_;
        bool hit = false;
        if (period > 0) {
            int64_t pos = clock_ ? clock_->pos : int64_t(hold_count_++);
            int64_t step = int64_t(double(pos) / period);
            if (step != duck_step_) { hit = duck_step_ >= 0 || pos < 64; duck_step_ = step; }
        } else hit = clock_ && clock_->kick;
        if (hit) duck_t_ = 0;
        // Release: a share of the step (tempo), or 50-600 ms (Kick).
        double rel = period > 0 ? period * (0.15 + 0.8 * double(smooth_[1])) : rate_ * (0.05 + 0.55 * double(smooth_[1]));
        float x = float(duck_t_ / std::max(1.0, rel));
        float curve = 1.f + smooth_[3] * 3.f;
        float down = x < 1.f ? std::pow(1.f - x, curve) : 0.f;
        double att = scaled(4) * 1e-3 * rate_;
        float in = duck_t_ < att ? float(duck_t_ / std::max(1.0, att)) : 1.f;
        float g = 1.f - smooth_[0] * down * in;
        duck_t_ += 1;
        const int band = choice(5);
        if (band == 0) { l *= g; r *= g; return; }
        // Only the lows (or only the highs) duck: split at 250 Hz.
        float a = coef(lc_, 250.f);
        lp_[0] += (l - lp_[0]) * a; lp_[1] += (r - lp_[1]) * a;
        float hl = l - lp_[0], hr = r - lp_[1];
        if (band == 1) { l = lp_[0] * g + hl; r = lp_[1] * g + hr; }
        else { l = lp_[0] + hl * g; r = lp_[1] + hr * g; }
    }

    // ---------- Limit: Push, Release, Ceiling; Soft clip, Link ----------
    // A peak limiter for the whole mix: pushes the level up and never lets it past the ceiling.
    void limit(float& l, float& r) {
        float push = std::pow(10.f, scaled(0) / 20.f);
        float ceiling = std::pow(10.f, scaled(2) / 20.f);
        float rel = std::exp(-1.f / float(rate_ * double(scaled(1)) * 1e-3));
        l *= push; r *= push;
        if (smooth_[3] > 0.005f) { // soft clip first: rounds the peaks so the limiter works less
            float c = smooth_[3];
            l += (ceiling * std::tanh(l / ceiling) - l) * c; r += (ceiling * std::tanh(r / ceiling) - r) * c;
        }
        float pl = std::fabs(l), pr = std::fabs(r), both = std::max(pl, pr), link = smooth_[4];
        pl += (both - pl) * link; pr += (both - pr) * link;
        float* x[2] = {&l, &r}; float p[2] = {pl, pr};
        for (int c = 0; c < 2; ++c) {
            float want = p[c] > ceiling ? ceiling / p[c] : 1.f;
            float& gn = lim_gain_[size_t(c)];
            gn = want < gn ? want : rel * gn + (1 - rel) * want;
            *x[c] *= gn;
        }
        // Anything left over (the release catching up) is rounded off, not clipped.
        auto soft = [&](float v) { float a = std::fabs(v); return a <= ceiling ? v : std::copysign(ceiling * (1.f + std::tanh((a - ceiling) / ceiling) * 0.05f), v); };
        l = soft(l); r = soft(r);
    }

    // RBJ biquads: coefficients only when a knob moves.
    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<std::array<float, 2>, 2> z {}; // per channel
        float tick(float x, int c) {
            float y = b0 * x + z[size_t(c)][0];
            z[size_t(c)][0] = b1 * x - a1 * y + z[size_t(c)][1];
            z[size_t(c)][1] = b2 * x - a2 * y;
            return y;
        }
        // kind 0 low shelf, 1 peak, 2 high shelf, 3 high-pass, 4 low-pass
        void set(int kind, double rate, double hz, double db, double q = 0.7) {
            hz = std::clamp(hz, 10.0, rate * 0.45);
            double A = std::pow(10.0, db / 40.0), w = 2 * M_PI * hz / rate, cw = std::cos(w), sw = std::sin(w);
            double B0, B1, B2, A0, A1, A2;
            if (kind == 1) {
                double alpha = sw / (2 * q);
                B0 = 1 + alpha * A; B1 = -2 * cw; B2 = 1 - alpha * A; A0 = 1 + alpha / A; A1 = -2 * cw; A2 = 1 - alpha / A;
            } else if (kind >= 3) {
                double alpha = sw / (2 * 0.707);
                if (kind == 3) { B0 = (1 + cw) / 2; B1 = -(1 + cw); B2 = (1 + cw) / 2; }
                else { B0 = (1 - cw) / 2; B1 = 1 - cw; B2 = (1 - cw) / 2; }
                A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha;
            } else {
                double alpha = sw / 2 * std::sqrt(2.0), sA = 2 * std::sqrt(A) * alpha, sg = kind == 0 ? 1 : -1;
                B0 = A * ((A + 1) - sg * (A - 1) * cw + sA); B1 = sg * 2 * A * ((A - 1) - sg * (A + 1) * cw); B2 = A * ((A + 1) - sg * (A - 1) * cw - sA);
                A0 = (A + 1) + sg * (A - 1) * cw + sA; A1 = -sg * 2 * ((A - 1) + sg * (A + 1) * cw); A2 = (A + 1) + sg * (A - 1) * cw - sA;
            }
            b0 = float(B0 / A0); b1 = float(B1 / A0); b2 = float(B2 / A0); a1 = float(A1 / A0); a2 = float(A2 / A0);
        }
    };

    // ---------- EQ: Low, Mid, High; their frequencies; Mid Q, Low cut, High cut ----------
    void eq(float& l, float& r) {
        for (int b = 0; b < 3; ++b) {
            float k = smooth_[size_t(b)];
            if (std::fabs(k - 0.5f) < 0.02f) k = 0.5f; // the middle is flat
            float f = smooth_[size_t(3 + b)], q = b == 1 ? smooth_[6] : 0.f;
            float key = k + f * 7.f + q * 53.f;
            if (std::fabs(key - eq_at_[size_t(b)]) > 1e-4f) { eq_at_[size_t(b)] = key; eq_[size_t(b)].set(b, rate_, scaled(3 + b), (double(k) - 0.5) * 24.0, b == 1 ? scaled(6) : 0.7); }
            if (k == 0.5f) continue;
            l = eq_[size_t(b)].tick(l, 0); r = eq_[size_t(b)].tick(r, 1);
        }
        if (smooth_[7] > 0.003f) {
            if (std::fabs(smooth_[7] - eq_at_[3]) > 1e-4f) { eq_at_[3] = smooth_[7]; eq_[3].set(3, rate_, scaled(7), 0); }
            l = eq_[3].tick(l, 0); r = eq_[3].tick(r, 1);
        }
        if (smooth_[8] < 0.997f) {
            if (std::fabs(smooth_[8] - eq_at_[4]) > 1e-4f) { eq_at_[4] = smooth_[8]; eq_[4].set(4, rate_, scaled(8), 0); }
            l = eq_[4].tick(l, 0); r = eq_[4].tick(r, 1);
        }
    }
    // Kill EQ: three bands that add back to the sound; each knob takes its band from gone (left)
    // through as it is (middle) to +6 dB (right). Row 2 moves the two splits.
    void kill_eq(float& l, float& r) {
        const float a1 = coef(lc_, scaled(3)), a2 = coef(hc_, scaled(4));
        auto gain = [](float k) { return k < 0.5f ? (k / 0.5f) * (k / 0.5f) : 1.f + (k - 0.5f) * 2.f; };
        const float gl = gain(smooth_[0]), gm = gain(smooth_[1]), gh = gain(smooth_[2]);
        float* x[2] = {&l, &r};
        for (int c = 0; c < 2; ++c) {
            float in = *x[c];
            xo_[size_t(c)][0] += a1 * (in - xo_[size_t(c)][0]); xo_[size_t(c)][1] += a1 * (xo_[size_t(c)][0] - xo_[size_t(c)][1]); // low: two poles
            xo_[size_t(c)][2] += a2 * (in - xo_[size_t(c)][2]); xo_[size_t(c)][3] += a2 * (xo_[size_t(c)][2] - xo_[size_t(c)][3]);
            float low = xo_[size_t(c)][1], lowmid = xo_[size_t(c)][3];
            float mid = lowmid - low, high = in - lowmid;
            *x[c] = low * gl + mid * gm + high * gh;
        }
    }
    // Width: the sides from none (mono) to twice; the bass below a split can be made mono so it
    // stays solid; Spread delays one side a little (wider, from a mono sound).
    void width(float& l, float& r) {
        const float dl = l, dr = r;
        float il = l, ir = r;
        if (smooth_[4] > 0.002f) {
            write(il, ir);
            ir = tap(1, std::max(1.0, double(scaled(4)) * 1e-3 * rate_));
            advance();
        }
        float m = (il + ir) * 0.5f, sd = (il - ir) * 0.5f;
        sd *= smooth_[0] * 2.f;
        const float a = coef(lc_, scaled(3));
        xo_[0][0] += a * (sd - xo_[0][0]); xo_[0][1] += a * (xo_[0][0] - xo_[0][1]);
        sd -= xo_[0][1] * smooth_[1];
        float wl = m + sd, wr = m - sd;
        l = dl + (wl - dl) * smooth_[2]; r = dr + (wr - dr) * smooth_[2];
    }
    // Pitch: two read heads gliding through the delay at the new speed, each faded in and out
    // across the grain, half a grain apart (one is always in the middle of its fade); voice 2
    // is a second pair at its own interval.
    void pitch(float& l, float& r) {
        const int n = int(delay_.size() / 2);
        const double win = double(scaled(3)) * 1e-3 * rate_;
        delay_[size_t(ppos_) * 2] = l; delay_[size_t(ppos_) * 2 + 1] = r;
        auto voice = [&](double semis, double& phase, float& ol, float& orr) {
            const double ratio = std::pow(2.0, semis / 12.0);
            phase += (1.0 - ratio) / win; // how far behind the write head the reads are, as a part of the grain
            phase -= std::floor(phase);
            for (int h = 0; h < 2; ++h) {
                double ph = phase + 0.5 * h; ph -= std::floor(ph);
                double back = 2.0 + ph * win, at = double(ppos_) - back;
                while (at < 0) at += n;
                int i0 = int(at) % n, i1 = (i0 + 1) % n; float f = float(at - std::floor(at));
                float g = float(std::sin(M_PI * ph)); g *= g;
                ol += (delay_[size_t(i0) * 2] * (1 - f) + delay_[size_t(i1) * 2] * f) * g;
                orr += (delay_[size_t(i0) * 2 + 1] * (1 - f) + delay_[size_t(i1) * 2 + 1] * f) * g;
            }
        };
        const float semis = std::round(scaled(0)) + scaled(1) / 100.f;
        float ol = 0, orr = 0;
        voice(double(semis), pphase_[0], ol, orr);
        if (smooth_[5] > 0.002f) {
            float vl = 0, vr = 0;
            voice(double(std::round(scaled(4))) + double(scaled(1)) / 100.0, pphase_[1], vl, vr);
            ol += vl * smooth_[5]; orr += vr * smooth_[5];
        }
        if (++ppos_ >= n) ppos_ = 0;
        l += (ol - l) * smooth_[2]; r += (orr - r) * smooth_[2];
    }

    // ---------- Chorus: Rate, Depth, Mix; Voices, Delay, Width; Tone, Feedback ----------
    void chorus(float& l, float& r) {
        const int voices = choice(3) + 1;
        const double base = double(scaled(4)) * 1e-3 * rate_, swing = base * 0.8 * double(smooth_[1]);
        lfo_ph_ += double(scaled(0)) / rate_; if (lfo_ph_ > 1) lfo_ph_ -= 1;
        float wl = 0, wr = 0;
        for (int v = 0; v < voices; ++v) {
            double ph = lfo_ph_ + double(v) / voices;
            double off = 0.25 * double(smooth_[5]); // the right side a quarter turn on: width
            wl += tap(0, 2 + base + swing * (0.5 + 0.5 * std::sin(2 * M_PI * ph)));
            wr += tap(1, 2 + base + swing * (0.5 + 0.5 * std::sin(2 * M_PI * (ph + off))));
        }
        wl /= float(voices); wr /= float(voices);
        float a = coef(hc_, scaled(6));
        tone_[0] += (wl - tone_[0]) * a; tone_[1] += (wr - tone_[1]) * a;
        wl = tone_[0]; wr = tone_[1];
        float fb = scaled(7) / 100.f;
        write(l + wl * fb, r + wr * fb);
        advance();
        float mix = smooth_[2];
        l = l * (1 - mix * 0.5f) + wl * mix; r = r * (1 - mix * 0.5f) + wr * mix;
    }
    // ---------- Flanger: Rate, Depth, Feedback; Manual, Width, Mix ----------
    void flanger(float& l, float& r) {
        lfo_ph_ += double(scaled(0)) / rate_; if (lfo_ph_ > 1) lfo_ph_ -= 1;
        const double manual = double(scaled(3)) * 1e-3 * rate_;
        const double off = 0.25 * double(smooth_[4]);
        auto sweep = [&](double ph) { return manual * (1.0 + double(smooth_[1]) * 5.0 * (0.5 + 0.5 * std::sin(2 * M_PI * ph))); };
        float wl = tap(0, 1 + sweep(lfo_ph_)), wr = tap(1, 1 + sweep(lfo_ph_ + off));
        float fb = scaled(2) / 100.f;
        write(l + std::tanh(wl * fb), r + std::tanh(wr * fb));
        advance();
        float mix = smooth_[5];
        l = l * (1 - mix * 0.5f) + wl * mix; r = r * (1 - mix * 0.5f) + wr * mix;
    }
    // ---------- Phaser: Rate, Depth, Mix; Stages, Feedback, Centre; Width ----------
    void phaser(float& l, float& r) {
        static constexpr int stages_of[] = {4, 6, 8, 12};
        const int stages = stages_of[choice(3)];
        lfo_ph_ += double(scaled(0)) / rate_; if (lfo_ph_ > 1) lfo_ph_ -= 1;
        const float centre = scaled(5), depth = smooth_[1] * 2.f, fb = scaled(4) / 100.f;
        if ((tick_ & 3) == 0) { // the allpass corner, worked out every 4 samples
            for (int c = 0; c < 2; ++c) {
                double ph = lfo_ph_ + (c ? 0.5 * double(smooth_[6]) : 0.0);
                float hz = std::clamp(centre * std::pow(2.f, depth * float(std::sin(2 * M_PI * ph))), 40.f, float(rate_) * 0.42f);
                float t = std::tan(float(M_PI) * hz / float(rate_));
                ap_a_[size_t(c)] = (t - 1.f) / (t + 1.f);
            }
        }
        float* x[2] = {&l, &r};
        for (int c = 0; c < 2; ++c) {
            float in = *x[c] + fb_[size_t(c)] * fb, y = in;
            const float a = ap_a_[size_t(c)];
            for (int s = 0; s < stages; ++s) {
                float& z = ap_z_[size_t(c)][size_t(s)];
                float o = a * y + z;
                z = y - a * o;
                y = o;
            }
            fb_[size_t(c)] = std::tanh(y);
            float mix = smooth_[2];
            *x[c] = *x[c] * (1 - mix * 0.5f) + y * mix;
        }
    }
    // ---------- Tremolo: Rate (tempo), Depth, Shape; Pan, Smooth ----------
    void tremolo(float& l, float& r) {
        double ph = sync_phase(sync_beats[size_t(choice(0))]);
        const int shape = choice(2);
        float w = lfo_shape(shape, ph), w2 = lfo_shape(shape, std::fmod(ph + 0.5, 1.0));
        const float depth = smooth_[1], pan = smooth_[3];
        // Tremolo: both sides together; Pan: one side up while the other goes down.
        float tl = 1.f - depth * (1.f - w), tr = 1.f - depth * (1.f - (w + (w2 - w) * pan));
        float sm = coef(lc_, 400.f - smooth_[4] * 380.f);
        trem_g_[0] += (tl - trem_g_[0]) * sm; trem_g_[1] += (tr - trem_g_[1]) * sm;
        l *= trem_g_[0]; r *= trem_g_[1];
    }

    const FxClock* clock_ = nullptr;
    double duck_t_ = 1e9; int64_t duck_step_ = -1;
    std::array<float, 2> lim_gain_ {{1, 1}};
    std::array<Biquad, 5> eq_ {}; std::array<float, 5> eq_at_ {{-1, -1, -1, -1, -1}};
    std::array<std::array<float, 4>, 2> xo_ {}; // Kill EQ's and Width's filters
    int ppos_ = 0; std::array<double, 2> pphase_ {}; // Pitch: the write head, the read heads' place in the grain
    openbeat::fxpack::EnvelopeFilter envf_; openbeat::fxpack::DrumPunch punch_; openbeat::fxpack::Tape tape_;
    double rate_ = 44100, beat_frames_ = 22050;
    FxType type_ = FxType::None;
    int count_ = 0;
    std::array<float, FxKnobs> knob_ {}, smooth_ {};
    bool bypass_ = false, send_ = false;
    float wet_ = 0;
    int64_t idle_ = 0;
    uint64_t tick_ = 0;
    uint32_t rng_ = 22222u;
    Coef lc_, hc_, env_atk_, env_rel_, atk_c_, rel_c_, rms_c_, dc_coef_;
    // filter
    std::array<float, 2> ic1_ {}, ic2_ {}, ic3_ {}, ic4_ {};
    float coef_s_ = -1, coef_res_ = -1, coef_k_ = 1, coef_a1_ = 1, coef_a2_ = 0, coef_a3_ = 0, fenv_ = 0;
    // delay and the effects that share its line (chorus, flanger, pitch, width, lofi's wow)
    std::vector<float> delay_;
    int dpos_ = 0; double dtime_ = 0, wow_ph_ = 0, lfo_ph_ = 0;
    std::array<float, 2> dtone_ {}, dhp_ {};
    // reverb
    std::array<std::vector<float>, 4> verb_;
    std::array<int, 4> verb_len_ {}, verb_pos_ {};
    std::array<float, 4> damp_ {};
    std::array<std::vector<float>, 2> ap_;
    std::array<int, 2> ap_len_ {}, ap_pos_ {};
    std::vector<float> predelay_; int pre_pos_ = 0;
    // lofi, drive, compressor, duck, phaser, tremolo
    std::array<float, 2> hold_ {}, tone_ {}, hp_ {}, lp_ {}, dc_ {}, sc_ {}, fb_ {}, ap_a_ {}, trem_g_ {{1, 1}};
    std::array<std::array<float, 12>, 2> ap_z_ {};
    uint32_t hold_count_ = 0;
    float env_ = 0, rms_ = 0, crackle_ = 0;
};

// A group: its two effect slots, then the performance knobs every group has
// (Filter, Echo, Space), then its volume.
constexpr int FxSlots = 2;
constexpr int QuickKnobs = 3;
constexpr std::array<const char*, QuickKnobs> quick_names {{"Filter", "Echo", "Space"}};
constexpr std::array<float, QuickKnobs> quick_defaults {{0.5f, 0.f, 0.f}};
struct Bus {
    std::array<FxSlot, FxSlots> fx;
    FxSlot filter, echo, space;
    std::array<float, QuickKnobs> quick = quick_defaults;
    float volume = 0.8f;       // the fader; 0.8 = unity
    float pan = 0.5f;          // 0 left .. 1 right
    bool mute = false, solo = false;
    bool quiet = false;        // another group is soloed (set by the engine)
    float gain = 1.0f;         // smoothed
    float pan_l = 1.f, pan_r = 1.f; // smoothed
    float meter = 0;           // peak, decaying
    void prepare(double rate) {
        for (auto& f : fx) f.prepare(rate);
        filter.prepare(rate); echo.prepare(rate); space.prepare(rate);
        filter.set_type(FxType::Filter); filter.set_knob(0, 0.5f); filter.set_knob(1, 0.35f); filter.set_knob(2, 0.f);
        echo.set_type(FxType::Delay); echo.set_send(true); echo.set_knob(0, 0.5f); echo.set_knob(1, 0.5f); echo.set_knob(2, 0.f);  // dotted 1/8
        space.set_type(FxType::Reverb); space.set_send(true); space.set_knob(0, 0.75f); space.set_knob(1, 0.55f); space.set_knob(2, 0.f);
        filter.settle(); echo.settle(); space.settle();
    }
    // Performance knob k (0 Filter, 1 Echo, 2 Space), 0..1.
    void set_quick(int k, float v) {
        if (k < 0 || k >= QuickKnobs) return;
        v = std::clamp(v, 0.f, 1.f);
        quick[size_t(k)] = v;
        if (k == 0) filter.set_knob(0, v); else (k == 1 ? echo : space).set_knob(2, v);
    }
    void set_beat(double frames) { for (auto& f : fx) f.set_beat(frames); echo.set_beat(frames); }
    void set_clock(const FxClock* c) { for (auto& f : fx) f.set_clock(c); }
    // false: mute, solo and pan are left to monitor() (the input and the keys: they are
    // recorded and sampled as they are, only what you hear is muted or panned).
    bool mix_controls = true;
    float mon = 1.f;
    void monitor(float& l, float& r) {
        float t = mute || quiet ? 0.f : 1.f;
        mon += (t - mon) * 0.002f;
        // Pan: the middle leaves both sides as they are; turning takes the other side down.
        float tl = pan <= 0.5f ? 1.f : std::cos((pan - 0.5f) * float(M_PI)), tr = pan >= 0.5f ? 1.f : std::cos((0.5f - pan) * float(M_PI));
        pan_l += (tl - pan_l) * 0.002f; pan_r += (tr - pan_r) * 0.002f;
        l *= mon * pan_l; r *= mon * pan_r;
    }
    void process(float& l, float& r) {
        for (auto& f : fx) f.process(l, r);
        filter.process(l, r); echo.process(l, r); space.process(l, r);
        float target = (volume / 0.8f) * (volume / 0.8f);
        gain += (target - gain) * 0.002f;
        l *= gain; r *= gain;
        if (mix_controls) monitor(l, r);
        meter = std::max(meter * 0.9997f, std::max(std::fabs(l), std::fabs(r)));
    }
};

} // namespace obloops

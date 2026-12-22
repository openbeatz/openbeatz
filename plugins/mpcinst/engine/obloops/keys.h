// SPDX-License-Identifier: AGPL-3.0-only
// The instruments of OB Loops, played from a MIDI keyboard (an MPK Mini Plus
// first): every OpenBeatz instrument from the apps. Mono, Poly, FM, E-Piano
// (Tine, Reed and Grand models), Clav, Tonewheel organ, Piano, Penta, Duo and
// Reel (the tape-replay keyboard), Boom (808 bass), Mallets, Bass, Drums
// (a drum synth on notes 36-51), Strings (a string machine) and Talker (talk
// box and vocoder: your voice, from the Input, shapes the synth).
// One plays at a time. The MIDI thread sends events, the audio thread
// renders; no allocation after construction (the piano's sound file is read
// on a thread of its own the first time the piano is picked).
//
// Each instrument has up to twelve settings, chosen for shaping a sound live:
// the MPK's knobs 1-8 turn the first eight, the MPC's K1-K3 turn them three
// at a time (B2 steps through the rows).
#pragma once
#include "obloops/instruments/duo/DuoEngine.h"
#include "obloops/instruments/duo/DuoPresets.h"
#include "obloops/instruments/epiano/EPianoEngine.h"
#include "obloops/instruments/fm/FMPresets.h"
#include "obloops/instruments/mono/MonoEngine.h"
#include "obloops/instruments/mono/MonoPresets.h"
#include "obloops/instruments/organ/OrganEngine.h"
#include "obloops/instruments/organ/OrganPresets.h"
#include "obloops/instruments/penta/PentaEngine.h"
#include "obloops/instruments/penta/PentaPresets.h"
#include "obloops/instruments/piano/PianoEngine.h"
#include "obloops/instruments/poly/PolyEngine.h"
#include "obloops/instruments/poly/PolyPresets.h"
#include "obloops/instruments/reel/ReelEngine.h"
#include "obloops/instruments/reel/ReelPresets.h"
#include "obloops/instruments/boom/BoomEngine.h"
#include "obloops/instruments/boom/BoomPresets.h"
#include "obloops/instruments/mallets/MalletsEngine.h"
#include "obloops/instruments/bass/BassEngine.h"
#include "obloops/instruments/drums/DrumsEngine.h"
#include "obloops/instruments/strings/StringsEngine.h"
#include "obloops/instruments/talker/TalkerEngine.h"
#include "obloops/sequences.h"
#include <chrono>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace obloops {

// Saved in projects by number: new instruments only ever go at the end.
enum class Instrument : uint8_t { Mono, Poly, FM, EPiano, Clav, Organ, Piano, Penta, Duo, Reel, Boom, Mallets, Bass, Drums, Strings, Talker, Wurly, Count };
constexpr const char* instrument_names[] = {"Mono", "Poly", "FM", "E-Piano", "Clav", "Organ", "Piano", "Penta", "Duo", "Reel", "Boom", "Mallets", "Bass", "Drums", "Strings", "Talker", "Wurly"};
// The order B3 steps through: keys first, then the synths.
constexpr Instrument instrument_order[] = {Instrument::EPiano, Instrument::Clav, Instrument::Piano, Instrument::Organ, Instrument::Reel,
                                           Instrument::Mallets, Instrument::Strings, Instrument::Bass, Instrument::Boom,
                                           Instrument::Mono, Instrument::Duo, Instrument::Poly, Instrument::Penta, Instrument::FM,
                                           Instrument::Talker, Instrument::Drums};
inline Instrument instrument_step(Instrument i, int by) {
    constexpr int n = int(Instrument::Count);
    int at = 0;
    for (int k = 0; k < n; ++k) if (instrument_order[k] == i) at = k;
    return instrument_order[((at + by) % n + n) % n];
}
constexpr int Macros = 8;    // the MPK's eight knobs: the first eight settings
constexpr int KeySettings = 15; // every instrument's settings (up to five rows of three on K1-K3)

struct KeyEvent {
    enum class Kind : uint8_t { NoteOn, NoteOff, Bend, Mod, Pressure, Sustain, Select, Preset, Macro, AllOff } kind = Kind::NoteOn;
    int a = 0, b = 0;   // note / velocity, value, instrument / preset, setting / -
    float value = 0;    // Macro: 0..1
    int inst = -1;      // NoteOn / NoteOff: the instrument (-1 the selected one, KeyAll every one)
};

// One setting on a knob. steps 0: a knob (0..1); steps n: n positions (a
// drawbar 0-8, a switch), the knob's travel split evenly between them.
struct Setting {
    const char* name = "";
    int param = -1;
    int steps = 0;
    const char* choices = nullptr; // "Off|On": what the positions are called
    int param2 = -1;               // a second parameter that moves with it (the organ's horn and drum)
};

class Keys {
public:
    // only: the one instrument this Keys will play (the MPC plugins); the others are made but not
    // prepared where that takes long (the tape and e-piano tables). -1: all of them.
    explicit Keys(double rate, int only = -1) : rate_(rate) {
        auto need = [only](Instrument i) { return only < 0 || only == int(i) || (i == Instrument::EPiano && (only == int(Instrument::Clav) || only == int(Instrument::Wurly))); };
        mono_ = std::make_unique<openbeat::mono::Engine>(); mono_->prepare(rate);
        duo_ = std::make_unique<openbeat::duo::Engine>(); duo_->prepare(rate);
        reel_ = std::make_unique<openbeat::reel::Engine>(); if (need(Instrument::Reel)) reel_->prepare(rate); // builds its tape tables (about 7 MB) here, not on the audio thread
        reel_->setMaxVoices(12); // the MPC: twelve notes at once
        boom_ = std::make_unique<openbeat::boom::Engine>(); boom_->prepare(rate);
        mallets_ = std::make_unique<openbeat::mallets::Engine>(); mallets_->prepare(rate);
        bass_ = std::make_unique<openbeat::bass::Engine>(); bass_->prepare(rate);
        drums_ = std::make_unique<openbeat::drums::Engine>(); drums_->prepare(rate);
        strings_ = std::make_unique<openbeat::strings::Engine>(); strings_->prepare(rate);
        talker_ = std::make_unique<openbeat::talker::Engine>(); talker_->prepare(rate);
        poly_ = std::make_unique<openbeat::poly::Engine>(); poly_->prepare(rate);
        fm_ = std::make_unique<openbeat::fm::Engine>(); fm_->prepare(rate);
        ep_ = std::make_unique<openbeat::epiano::Engine>(); if (need(Instrument::EPiano)) ep_->prepare(rate);
        clav_ = std::make_unique<openbeat::epiano::Engine>(); if (need(Instrument::Clav)) clav_->prepare(rate);
        organ_ = std::make_unique<openbeat::organ::Engine>(); organ_->prepare(rate);
        piano_ = std::make_unique<obz::piano::Engine>(); piano_->prepare(rate);
        penta_ = std::make_unique<openbeat::penta::Engine>(); penta_->prepare(rate);
        // The preset lists are built here, not on the audio thread.
        for (int i = 0; i < int(Instrument::Count); ++i) count_[size_t(i)] = presets(Instrument(i));
        for (auto& m : macro_) m.store(0.5f);
        for (int i = 0; i < int(Instrument::Count); ++i) apply_preset(Instrument(i), 0);
        select(Instrument::EPiano);
    }
    ~Keys() { if (piano_loader_.joinable()) piano_loader_.join(); }

    // ---------- what there is (any thread) ----------
    // The reed piano on its own (the MPC plugin OB Wurly): the recorded reed piano played as it is
    // (Reed Pure, bank 3), else Reed Model 2. Model value 0.78125 = Reed Pure.
    //                                  model     filt  bark  decay bell  trDep trRat vel   rel   sprd  level drive chorus bass  mid   treble voic  tine  damp  warm  room
    static const std::vector<openbeat::epiano::Preset>& wurly_presets() {
        static const std::vector<openbeat::epiano::Preset> p = {
            {"Pure Wurly",   {0.78125f, 0.50f, 0.35f, 0.60f, 0.00f, 0.00f, 0.45f, 0.70f, 0.40f, 0.35f, 0.78f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.00f}},
            {"Soul Trem",    {0.78125f, 0.50f, 0.40f, 0.60f, 0.00f, 0.45f, 0.50f, 0.70f, 0.40f, 0.40f, 0.78f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.25f}},
            {"Gritty Reed",  {0.78125f, 0.60f, 0.75f, 0.55f, 0.00f, 0.00f, 0.45f, 0.85f, 0.35f, 0.35f, 0.74f, 0.35f, 0.00f, 0.50f, 0.55f, 0.50f, 0.50f, 0.50f, 0.50f, 0.55f, 0.15f}},
            {"Mellow Reed",  {0.78125f, 0.36f, 0.20f, 0.65f, 0.00f, 0.00f, 0.45f, 0.60f, 0.45f, 0.40f, 0.80f, 0.00f, 0.00f, 0.55f, 0.50f, 0.45f, 0.50f, 0.50f, 0.50f, 0.50f, 0.15f}},
            {"Bright Keys",  {0.78125f, 0.66f, 0.45f, 0.55f, 0.00f, 0.00f, 0.45f, 0.75f, 0.35f, 0.35f, 0.76f, 0.05f, 0.00f, 0.50f, 0.50f, 0.58f, 0.50f, 0.50f, 0.50f, 0.50f, 0.10f}},
            {"Chorus Reed",  {0.78125f, 0.50f, 0.35f, 0.60f, 0.00f, 0.00f, 0.45f, 0.70f, 0.40f, 0.50f, 0.78f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.20f}},
            {"Lofi Reed",    {0.78125f, 0.30f, 0.30f, 0.50f, 0.00f, 0.20f, 0.35f, 0.55f, 0.45f, 0.30f, 0.76f, 0.15f, 0.30f, 0.55f, 0.50f, 0.40f, 0.50f, 0.50f, 0.50f, 0.60f, 0.30f}},
            {"Room Vibes",   {0.78125f, 0.48f, 0.35f, 0.65f, 0.00f, 0.30f, 0.40f, 0.70f, 0.45f, 0.45f, 0.78f, 0.00f, 0.10f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.45f}},
        };
        return p;
    }
    // The e-piano's presets split in two: the Clav Model ones are the Clav's.
    static const std::vector<int>& ep_presets(bool clav) {
        static const std::vector<int> ep = split(false), cl = split(true);
        return clav ? cl : ep;
    }
    static int presets(Instrument i) {
        switch (i) {
        case Instrument::Mono: return int(openbeat::mono::factoryPresets().size());
        case Instrument::Duo: return int(openbeat::duo::factoryPresets().size());
        case Instrument::Reel: return int(openbeat::reel::factoryPresets().size());
        case Instrument::Boom: return int(openbeat::boom::factoryPresets().size());
        case Instrument::Mallets: return int(openbeat::mallets::factoryPresets().size());
        case Instrument::Bass: return int(openbeat::bass::factoryPresets().size());
        case Instrument::Drums: return int(openbeat::drums::factoryPresets().size());
        case Instrument::Strings: return int(openbeat::strings::factoryPresets().size());
        case Instrument::Talker: return int(openbeat::talker::factoryPresets().size());
        case Instrument::Poly: return int(openbeat::poly::factoryPresets().size());
        case Instrument::FM: return int(openbeat::fm::factoryPresets().size());
        case Instrument::EPiano: return int(ep_presets(false).size());
        case Instrument::Clav: return int(ep_presets(true).size());
        case Instrument::Wurly: return int(wurly_presets().size());
        case Instrument::Organ: return int(openbeat::organ::factoryPresets().size());
        case Instrument::Piano: return int(obz::piano::presets().size());
        case Instrument::Penta: return int(openbeat::penta::factoryPresets().size());
        default: return 1;
        }
    }
    static std::string preset_name(Instrument i, int p) {
        p = std::clamp(p, 0, presets(i) - 1);
        switch (i) {
        case Instrument::Mono: return openbeat::mono::factoryPresets()[size_t(p)].name;
        case Instrument::Duo: return openbeat::duo::factoryPresets()[size_t(p)].name;
        case Instrument::Reel: return openbeat::reel::factoryPresets()[size_t(p)].name;
        case Instrument::Boom: return openbeat::boom::factoryPresets()[size_t(p)].name;
        case Instrument::Mallets: return openbeat::mallets::factoryPresets()[size_t(p)].name;
        case Instrument::Bass: return openbeat::bass::factoryPresets()[size_t(p)].name;
        case Instrument::Drums: return openbeat::drums::factoryPresets()[size_t(p)].name;
        case Instrument::Strings: return openbeat::strings::factoryPresets()[size_t(p)].name;
        case Instrument::Talker: return openbeat::talker::factoryPresets()[size_t(p)].name;
        case Instrument::Poly: return openbeat::poly::factoryPresets()[size_t(p)].name;
        case Instrument::FM: return openbeat::fm::factoryPresets()[size_t(p)].name;
        case Instrument::EPiano: return openbeat::epiano::factoryPresets()[size_t(ep_presets(false)[size_t(p)])].name;
        case Instrument::Clav: return openbeat::epiano::factoryPresets()[size_t(ep_presets(true)[size_t(p)])].name;
        case Instrument::Wurly: return wurly_presets()[size_t(p)].name;
        case Instrument::Organ: return openbeat::organ::factoryPresets()[size_t(p)].name;
        case Instrument::Piano: return obz::piano::presets()[size_t(p)].name;
        case Instrument::Penta: return openbeat::penta::factoryPresets()[size_t(p)].name;
        default: return "";
        }
    }
    // The settings of each instrument, in knob order. The MPK's knobs 1-8 are
    // the first eight; the MPC's K1-K3 go through all of them, three at a time.
    static const std::array<Setting, KeySettings>& settings(Instrument i) {
        namespace mo = openbeat::mono; namespace po = openbeat::poly; namespace ep = openbeat::epiano;
        namespace og = openbeat::organ; namespace pe = openbeat::penta; namespace pn = obz::piano;
        static const std::array<Setting, KeySettings> mono {{
            {"Cutoff", mo::Cutoff}, {"Emphasis", mo::Resonance}, {"Contour", mo::EnvAmount}, {"Drive", mo::Drive},
            {"F Decay", mo::FDecay}, {"LFO Rate", mo::LfoRate}, {"Attack", mo::AAttack}, {"Release", mo::ARelease},
            {"Glide", mo::Glide}, {"Mod Depth", mo::ModDepth}, {"Punch", mo::Punch}, {"Volume", mo::Volume}}};
        namespace du = openbeat::duo;
        // Duo: the first eight are its own default MPK knobs (CC 70-77).
        static const std::array<Setting, KeySettings> duo {{
            {"Cutoff", du::Cutoff}, {"Resonance", du::Resonance}, {"Contour", du::EnvAmount}, {"Mod Speed", du::LfoRate},
            {"Wave 1", du::Osc1Wave}, {"Wave 2", du::Osc2Wave}, {"Tune 2", du::Osc2Tune}, {"Mix", du::Mix},
            {"Fold", du::Fold}, {"Glide", du::Glide}, {"Drive", du::Drive}, {"Volume", du::Volume}}};
        namespace re = openbeat::reel;
        // Reel: the MPK's knobs as the plugin's (Blend .. Release), then room, speed, mechanics,
        // volume, and which tapes are on the strips.
        static const std::array<Setting, KeySettings> reel {{
            {"Blend", re::Blend}, {"Tone", re::Tone}, {"Wow", re::Wow}, {"Flutter", re::Flutter},
            {"Age", re::Age}, {"Length", re::Length}, {"Attack", re::Attack}, {"Release", re::Release},
            {"Room", re::Room}, {"Speed", re::Speed}, {"Mechanics", re::Mechanics}, {"Volume", re::Volume},
            {"Tape A", re::TapeA, re::NumTapes, OBZ_REEL_TAPES}, {"Tape B", re::TapeB, re::NumTapes + 1, OBZ_REEL_TAPES "|None"}, {"Velocity", re::Velocity}}};
        // The five from 3.0's last batch: the MPK's eight first (as each plugin has them), then the rest.
        namespace bo = openbeat::boom; namespace ma = openbeat::mallets; namespace ba = openbeat::bass;
        namespace dr = openbeat::drums; namespace st = openbeat::strings;
        static const std::array<Setting, KeySettings> boom {{
            {"Decay", bo::Decay}, {"Punch", bo::Punch}, {"Drive", bo::Drive}, {"Tone", bo::Tone},
            {"Slide", bo::Glide}, {"Click", bo::Click}, {"Mod Speed", bo::LfoRate}, {"Tune", bo::Tune},
            {"Punch Time", bo::PunchTime}, {"Release", bo::Release}, {"Length", bo::Length, 2, "Gate|Ring"},
            {"Grit", bo::Shape, 3, "Warm|Hard|Fuzz"}, {"Mod Depth", bo::ModDepth}, {"Velocity", bo::Velocity}, {"Volume", bo::Volume}}};
        static const std::array<Setting, KeySettings> mallets {{
            {"Mallet", ma::Mallet}, {"Decay", ma::Decay}, {"Motor Speed", ma::MotorSpeed}, {"Motor", ma::MotorDepth},
            {"Resonator", ma::Resonator}, {"Room", ma::Room}, {"Spread", ma::Spread}, {"Volume", ma::Volume},
            {"Type", ma::Model, 4, "Vibes|Marimba|Kalimba|Bells"}, {"Key Up", ma::Ringing, 2, "Damp|Ring"},
            {"Velocity", ma::Velocity}, {"Octave", ma::Transpose, 5, "-2|-1|0|+1|+2"}}};
        static const std::array<Setting, KeySettings> bass {{
            {"Tone", ba::Tone}, {"Growl", ba::Growl}, {"Squash", ba::Squash}, {"Sustain", ba::Sustain},
            {"Key Up", ba::Mute}, {"Slide", ba::Slide}, {"Mod Speed", ba::LfoRate}, {"Volume", ba::Volume},
            {"Style", ba::Style, 4, "Finger|Pick|Muted|Slap"}, {"Pickup", ba::Pickup, 3, "Neck|Both|Bridge"}, {"Velocity", ba::Velocity}}};
        static const std::array<Setting, KeySettings> drums {{
            {"Kick Note", dr::KickTune}, {"Kick Decay", dr::KickDecay}, {"Snappy", dr::SnareSnap}, {"Hat Decay", dr::HatDecay},
            {"Open", dr::OpenDecay}, {"Drive", dr::Drive}, {"Width", dr::Width}, {"Volume", dr::Volume},
            {"Punch", dr::KickPunch}, {"Click", dr::KickClick}, {"Snare Tune", dr::SnareTune}, {"Clap Decay", dr::ClapDecay},
            {"Tom Tune", dr::TomTune}, {"Character", dr::Character, 3, "Clean|Warm|Crunch"}, {"Velocity", dr::Velocity}}};
        static const std::array<Setting, KeySettings> strings {{
            {"Attack", st::Attack}, {"Release", st::Release}, {"Tone", st::Tone}, {"Ensemble", st::Ensemble},
            {"Phaser", st::Phaser}, {"Phase Speed", st::PhaserSpeed}, {"Bright", st::Bright}, {"Volume", st::Volume},
            {"Low", st::Low}, {"Body", st::Body}, {"Mod Speed", st::LfoRate}, {"Velocity", st::Velocity}}};
        namespace ta = openbeat::talker;
        static const std::array<Setting, KeySettings> talker {{
            {"Buzz", ta::Buzz}, {"Formant", ta::Formant}, {"Reaction", ta::Reaction}, {"Sibilance", ta::Sibilance},
            {"Mic Gate", ta::Gate}, {"Glide", ta::Glide}, {"Dry Voice", ta::DryVoice}, {"Volume", ta::Volume},
            {"Mode", ta::Mode, 2, "Talk Box|Vocoder"}, {"Tone", ta::Tone}, {"Mod Speed", ta::LfoRate}, {"Velocity", ta::Velocity}}};
        static const std::array<Setting, KeySettings> poly {{
            {"Cutoff", po::Cutoff}, {"Reso", po::Resonance}, {"Env", po::EnvAmount}, {"Attack", po::Attack},
            {"Decay", po::Decay}, {"Release", po::Release}, {"Chorus", po::ChorusDepth}, {"Space", po::SpaceMix},
            {"Detune", po::Detune}, {"Glide", po::Glide}, {"Space Size", po::SpaceSize}, {"Volume", po::Volume}}};
        // FM: its eight sound macros (param = macro number).
        static const std::array<Setting, KeySettings> fm {{
            {"Tone", 0}, {"Attack", 1}, {"Decay", 2}, {"Release", 3}, {"Warmth", 4}, {"Chorus", 5}, {"Vintage", 6}, {"Wobble", 7}}};
        static const std::array<Setting, KeySettings> epiano {{
            {"Tone", ep::Tone}, {"Bark", ep::Bark}, {"Decay", ep::Decay}, {"Bell", ep::Bell},
            {"Trem", ep::TremDepth}, {"Trem Rate", ep::TremRate}, {"Drive", ep::Drive}, {"Chorus", ep::Chorus},
            {"Voicing", ep::Voicing}, {"Warmth", ep::Warmth}, {"Room", ep::Room}, {"Volume", ep::Level}}};
        // The Clav Model reads the character knobs as its own: Voicing = which
        // pickup, Tine = how hard the rubber tip is, Damper = the mute.
        static const std::array<Setting, KeySettings> clav {{
            {"Pickup", ep::Voicing}, {"Tip", ep::Ping}, {"Mute", ep::Damper}, {"Bright", ep::Tone},
            {"Bark", ep::Bark}, {"Warmth", ep::Warmth}, {"Drive", ep::Drive}, {"Decay", ep::Decay},
            {"Chorus", ep::Chorus}, {"Trem", ep::TremDepth}, {"Room", ep::Room}, {"Volume", ep::Level}}};
        static const char* onoff = "Off|On";
        // Organ: the MPK's knobs are the first eight drawbars, like a drawbar
        // controller; the ninth, percussion, drive and vibrato on the MPC.
        static const std::array<Setting, KeySettings> organ {{
            {"16'", og::U16, 9}, {"5 1/3'", og::U513, 9}, {"8'", og::U8, 9}, {"4'", og::U4, 9},
            {"2 2/3'", og::U223, 9}, {"2'", og::U2, 9}, {"1 3/5'", og::U135, 9}, {"1 1/3'", og::U113, 9},
            {"1'", og::U1, 9}, {"Perc", og::PercOn, 2, onoff}, {"Drive", og::Drive}, {"Vibrato", og::VibUpper, 2, onoff},
            // The rotary speaker: its slow and fast speeds (horn and drum together) and how
            // long it takes to speed up and slow down between them.
            {"Slow rpm", og::HornSlow, 0, nullptr, og::DrumSlow}, {"Fast rpm", og::HornFast, 0, nullptr, og::DrumFast}, {"Ramp", og::Ramp}}};
        static const std::array<Setting, KeySettings> piano {{
            {"Tone", pn::Tone}, {"Felt", pn::Felt}, {"Touch", pn::Touch}, {"Room", pn::Room}, {"Lofi", pn::Lofi}, {"Volume", pn::Volume}}};
        static const std::array<Setting, KeySettings> penta {{
            {"Cutoff", pe::Cutoff}, {"Reso", pe::Resonance}, {"Filter Env", pe::FEnvAmount}, {"Drive", pe::Drive},
            {"Attack", pe::AAttack}, {"Decay", pe::ADecay}, {"Sustain", pe::ASustain}, {"Release", pe::ARelease},
            {"Poly-Mod", pe::PmEnv}, {"Vintage", pe::Vintage}, {"Space", pe::SpaceMix}, {"Volume", pe::Volume}}};
        switch (i) {
        case Instrument::Mono: return mono;
        case Instrument::Duo: return duo;
        case Instrument::Reel: return reel;
        case Instrument::Boom: return boom;
        case Instrument::Mallets: return mallets;
        case Instrument::Bass: return bass;
        case Instrument::Drums: return drums;
        case Instrument::Strings: return strings;
        case Instrument::Talker: return talker;
        case Instrument::Poly: return poly;
        case Instrument::FM: return fm;
        case Instrument::Clav: return clav;
        case Instrument::Organ: return organ;
        case Instrument::Piano: return piano;
        case Instrument::Penta: return penta;
        default: return epiano;
        }
    }
    static int setting_count(Instrument i) {
        int n = 0;
        for (const auto& s : settings(i)) n += s.param >= 0 ? 1 : 0;
        return n;
    }
    static const char* macro_name(Instrument i, int k) {
        if (k < 0 || k >= KeySettings) return "";
        const auto& s = settings(i)[size_t(k)];
        return s.param >= 0 ? s.name : "-";
    }
    // What a setting shows: 0-100, a drawbar's 0-8, or a switch's name.
    static std::string setting_text(Instrument i, int k, float v) {
        if (k < 0 || k >= KeySettings) return "";
        const auto& s = settings(i)[size_t(k)];
        if (s.param < 0) return "";
        if (i == Instrument::Organ && (s.param == openbeat::organ::HornSlow || s.param == openbeat::organ::HornFast)) { // the horn's speed
            double hz = s.param == openbeat::organ::HornSlow ? openbeat::organ::hornSlowHz(v) : openbeat::organ::hornFastHz(v);
            return std::to_string(int(std::lround(hz * 60)));
        }
        if (i == Instrument::Organ && s.param == openbeat::organ::Ramp) return openbeat::organ::valueText(s.param, v); // x0.4 .. x2.5
        if (s.steps <= 1 && (i == Instrument::Boom || i == Instrument::Mallets || i == Instrument::Bass || i == Instrument::Drums || i == Instrument::Strings || i == Instrument::Talker)) {
            std::string t;
            switch (i) {
            case Instrument::Boom: t = openbeat::boom::valueText(s.param, v); break;
            case Instrument::Mallets: t = openbeat::mallets::valueText(s.param, v); break;
            case Instrument::Bass: t = openbeat::bass::valueText(s.param, v); break;
            case Instrument::Drums: t = openbeat::drums::valueText(s.param, v); break;
            case Instrument::Talker: t = openbeat::talker::valueText(s.param, v); break;
            default: t = openbeat::strings::valueText(s.param, v); break;
            }
            if (!t.empty() && t.size() <= 6) return t; // else 0-100, as the others
            return std::to_string(int(std::lround(v * 100)));
        }
        if (i == Instrument::Reel && s.steps <= 1) { // its own units, short enough for the screen: 8.0 s, +50 ct ...
            std::string t = openbeat::reel::valueText(s.param, v);
            return t == "as played" ? "0 ms" : t == "normal" ? "0 ct" : t == "Endless" ? "Hold" : t;
        }
        if (s.steps <= 1) return std::to_string(int(std::lround(v * 100)));
        int at = position(s, v);
        if (!s.choices) return std::to_string(at);
        std::string all = s.choices; size_t from = 0;
        for (int c = 0; c < at && from != std::string::npos; ++c) { from = all.find('|', from); if (from != std::string::npos) ++from; }
        if (from == std::string::npos) return std::to_string(at);
        return all.substr(from, all.find('|', from) - from);
    }

    // ---------- the piano's sound file (the app's own threads) ----------
    // Read once, on its own thread, the first time the piano is picked: the
    // file is big (about 80 MB), so nothing else waits for it.
    void load_piano(const std::string& path) {
        if (piano_state_.load() != PianoNone) return;
        piano_state_.store(PianoLoading);
        piano_loader_ = std::thread([this, path] {
            std::ifstream in(path, std::ios::binary);
            std::vector<char> bytes;
            if (in) bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            auto bank = bytes.empty() ? nullptr : obz::piano::sharedBank(bytes.data(), bytes.size());
            if (!bank) { piano_state_.store(PianoMissing); return; }
            piano_bank_ = std::move(bank);
            piano_state_.store(PianoReady, std::memory_order_release);
        });
    }
    // A recorded e-piano bank (.obzbank) for the e-piano engine: slot 2 tine (Tine Pure), 3 reed (Reed Pure).
    // Before audio starts (the MPC plugins build their Keys off the audio thread).
    bool load_ep_bank(const std::string& path, int slot) {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        if (!in) return false;
        const auto size = in.tellg();
        if (size <= 0) return false;
        std::vector<char> bytes(static_cast<size_t>(size));
        in.seekg(0);
        if (!in.read(bytes.data(), size)) return false;
        return ep_->loadBank(bytes.data(), bytes.size(), slot);
    }
    enum PianoState { PianoNone, PianoLoading, PianoReady, PianoMissing };
    PianoState piano_state() const { return PianoState(piano_state_.load()); }

    // ---------- the audio thread ----------
    void handle(const KeyEvent& e) {
        if (e.kind == KeyEvent::Kind::Select || e.kind == KeyEvent::Kind::Preset) wake(current_);
        switch (e.kind) {
        case KeyEvent::Kind::NoteOn: if (e.b > 0) note_on(e.a, e.b, e.inst); else note_off(e.a, e.inst); break;
        case KeyEvent::Kind::NoteOff: note_off(e.a, e.inst); break;
        case KeyEvent::Kind::Bend: bend(e.a); break;
        case KeyEvent::Kind::Mod: wheel(e.a); break;
        case KeyEvent::Kind::Pressure: pressure(e.a); break;
        case KeyEvent::Kind::Sustain: sustain(e.a >= 64); break;
        case KeyEvent::Kind::Select: select(Instrument(std::clamp(e.a, 0, int(Instrument::Count) - 1))); break;
        case KeyEvent::Kind::Preset: apply_preset(current_, e.a); break;
        case KeyEvent::Kind::Macro: set_macro(e.a, e.value); break;
        case KeyEvent::Kind::AllOff: all_off(); break;
        }
    }
    // Adds the instrument into l / r (n frames, n <= 256).
    // After a second of silence it sleeps (no CPU) until the next note: the
    // engines' amps and effects cost as much idle as playing.
    // each (optional): every instrument on its own, n frames of Count stereo pairs, added to.
    void render(float* l, float* r, int n, float* each = nullptr) {
        n = std::min(n, 256);
        if (!piano_given_ && piano_state_.load(std::memory_order_acquire) == PianoReady) { piano_->setBank(piano_bank_); piano_given_ = true; }
        asleep_ = true;
        for (auto a : awake_) asleep_ = asleep_ && !a;
        if (asleep_) { meter_.store(meter_.load(std::memory_order_relaxed) * 0.9f, std::memory_order_relaxed); return; }
        // Every instrument that is sounding: the one you play and the ones the
        // sequences' notes play (each recorded note keeps its instrument).
        float peak = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < int(Instrument::Count); ++k) {
            if (!awake_[size_t(k)]) continue;
            std::fill(bl_.begin(), bl_.begin() + n, 0.f); std::fill(br_.begin(), br_.begin() + n, 0.f);
            switch (Instrument(k)) {
            case Instrument::Mono: mono_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Duo: duo_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Reel: reel_->render(bl_.data(), br_.data(), n); break; // writes, the buffers are cleared anyway
            case Instrument::Boom: boom_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Mallets: mallets_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Bass: bass_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Drums: drums_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Strings: strings_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Talker: talker_->process(voice_, bl_.data(), br_.data(), n); break; // the voice: the Input (set_voice)
            case Instrument::Poly: poly_->render(bl_.data(), br_.data(), n); break;
            case Instrument::FM: fm_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Clav: clav_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Organ: organ_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Piano: piano_->render(bl_.data(), br_.data(), n); break;
            case Instrument::Penta: penta_->render(bl_.data(), br_.data(), n); break;
            default: ep_->render(bl_.data(), br_.data(), n); break;
            }
            float p = 0;
            for (int i = 0; i < n; ++i) { l[i] += bl_[size_t(i)] * level_; r[i] += br_[size_t(i)] * level_; p = std::max({p, std::fabs(bl_[size_t(i)]), std::fabs(br_[size_t(i)])}); }
            if (each) for (int i = 0; i < n; ++i) { float* e = each + (i * int(Instrument::Count) + k) * 2; e[0] += bl_[size_t(i)] * level_; e[1] += br_[size_t(i)] * level_; }
            peak = std::max(peak, p);
            int& q = quiet_of_[size_t(k)];
            if (p > 1e-5f) q = 0;
            else if ((q += n) > int(rate_) && !(Instrument(k) == Instrument::Talker && current_ == Instrument::Talker)) awake_[size_t(k)] = false; // a second of silence: it sleeps (no CPU); Talker listens while it is picked
        }
        meter_.store(std::max(peak, meter_.load(std::memory_order_relaxed) * 0.9f), std::memory_order_relaxed);
        guard(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * rate_ / double(n));
    }

    // CPU guard: the instruments may use about half of each audio block. Past that (fast playing
    // with the pedal down, on the MPC's small processor) the e-piano and clav let their quietest
    // notes go, a few at a time, instead of the sound breaking up; when there is time again the
    // limit comes back up slowly. load: the time this render took over the block's length.
    void guard(double load) {
        if (!std::isfinite(load)) return;
        if (load > 0.5) {
            int busy = std::max({ep_->activeVoices(), clav_->activeVoices(), poly_->activeVoices(), penta_->activeVoices()});
            int to = std::max(4, std::min(cap_, busy) - (load > 0.8 ? 4 : 2));
            if (to < cap_) set_cap(to);
            calm_ = 0;
        } else if (load < 0.3 && cap_ < 16 && ++calm_ > int(rate_ / 128.0 / 2.0)) { // half a second with room
            set_cap(cap_ + 1); calm_ = 0;
        }
    }
    void set_cap(int n) { cap_ = n; ep_->setVoiceLimit(n); clav_->setVoiceLimit(n); poly_->setCpuCap(n); penta_->setCpuCap(n); }
    int voice_limit() const { return cap_; }

    // Talker's voice for the next render (audio thread): n mono frames, the Input; null: none.
    void set_voice(const float* mono) { voice_ = mono; }

    // ---------- for the screen (any thread) ----------
    Instrument current() const { return Instrument(shown_.load(std::memory_order_relaxed)); }
    int preset(Instrument i) const { return preset_[size_t(i)].load(std::memory_order_relaxed); }
    float macro(int k) const { return macro_[size_t(std::clamp(k, 0, KeySettings - 1))].load(std::memory_order_relaxed); }
    float meter() const { return meter_.load(std::memory_order_relaxed); }
    bool rotary_fast() const { return rotary_fast_.load(std::memory_order_relaxed); }
    bool asleep() const { return asleep_; } // audio thread

private:
    static std::vector<int> split(bool clav) {
        std::vector<int> l;
        const auto& all = openbeat::epiano::factoryPresets();
        for (int i = 0; i < int(all.size()); ++i)
            if ((std::string(all[size_t(i)].name).rfind("Clav", 0) == 0) == clav) l.push_back(i);
        if (l.empty()) l.push_back(0);
        return l;
    }
    static int position(const Setting& s, float v) { return std::clamp(int(std::lround(v * float(s.steps - 1))), 0, s.steps - 1); }

    void wake(Instrument i) { if (i == Instrument::Wurly) i = Instrument::EPiano; /* the same engine: rendered once */ awake_[size_t(i)] = true; quiet_of_[size_t(i)] = 0; asleep_ = false; }
    // inst < 0: the keys you play (the selected instrument; its release goes to
    // the instrument the key started). Otherwise a sequence's note.
    void note_on(int note, int vel, int inst) {
        Instrument i = current_;
        if (inst >= 0 && inst < int(Instrument::Count)) i = Instrument(inst);
        else live_[size_t(note & 127)] = uint8_t(current_);
        wake(i);
        switch (i) {
        case Instrument::Mono: mono_->noteOn(note, vel); break;
        case Instrument::Duo: duo_->noteOn(note, vel); break;
        case Instrument::Reel: reel_->noteOn(note, vel); break;
        case Instrument::Boom: boom_->noteOn(note, vel); break;
        case Instrument::Mallets: mallets_->noteOn(note, vel); break;
        case Instrument::Bass: bass_->noteOn(note, vel); break;
        case Instrument::Drums: drums_->noteOn(note, vel); break;
        case Instrument::Strings: strings_->noteOn(note, vel); break;
        case Instrument::Talker: talker_->noteOn(note, vel); break;
        case Instrument::Poly: poly_->noteOn(note, vel); break;
        case Instrument::FM: fm_->noteOn(note, vel); break;
        case Instrument::Clav: clav_->noteOn(note, vel); break;
        case Instrument::Organ: organ_->noteOn(note, vel); break;
        case Instrument::Piano: piano_->noteOn(note, vel); break;
        case Instrument::Penta: penta_->noteOn(note, vel); break;
        default: ep_->noteOn(note, vel); break;
        }
    }
    void note_off(int note, int inst) {
        if (inst == KeyAll) { for (int k = 0; k < int(Instrument::Count); ++k) note_off(note, k); return; }
        Instrument i = inst >= 0 && inst < int(Instrument::Count) ? Instrument(inst) : Instrument(live_[size_t(note & 127)]);
        switch (i) {
        case Instrument::Mono: mono_->noteOff(note); break;
        case Instrument::Duo: duo_->noteOff(note); break;
        case Instrument::Reel: reel_->noteOff(note); break;
        case Instrument::Boom: boom_->noteOff(note); break;
        case Instrument::Mallets: mallets_->noteOff(note); break;
        case Instrument::Bass: bass_->noteOff(note); break;
        case Instrument::Drums: drums_->noteOff(note); break;
        case Instrument::Strings: strings_->noteOff(note); break;
        case Instrument::Talker: talker_->noteOff(note); break;
        case Instrument::Poly: poly_->noteOff(note); break;
        case Instrument::FM: fm_->noteOff(note); break;
        case Instrument::Clav: clav_->noteOff(note); break;
        case Instrument::Organ: organ_->noteOff(note); break;
        case Instrument::Piano: piano_->noteOff(note); break;
        case Instrument::Penta: penta_->noteOff(note); break;
        default: ep_->noteOff(note); break;
        }
    }
    void all_off() {
        mono_->allNotesOff(); duo_->allNotesOff(); reel_->allNotesOff(); boom_->allNotesOff(); mallets_->allNotesOff(); bass_->allNotesOff(); drums_->allNotesOff(); strings_->allNotesOff(); talker_->allNotesOff(); poly_->allNotesOff(); fm_->allNotesOff(); ep_->allNotesOff(); clav_->allNotesOff();
        organ_->allNotesOff(); piano_->allNotesOff(); penta_->allNotesOff();
    }
    // Pitch bend on every instrument except the e-piano and the clav (the
    // real ones can't bend). The piano bends two semitones.
    void bend(int v14) {
        switch (current_) {
        case Instrument::Mono: mono_->setPitchBend(v14); break;
        case Instrument::Duo: duo_->setPitchBend(v14); break;
        case Instrument::Reel: reel_->setPitchBend(v14); break;
        case Instrument::Boom: boom_->setPitchBend(v14); break;
        case Instrument::Mallets: mallets_->setPitchBend(v14); break;
        case Instrument::Bass: bass_->setPitchBend(v14); break;
        case Instrument::Drums: drums_->setPitchBend(v14); break;
        case Instrument::Strings: strings_->setPitchBend(v14); break;
        case Instrument::Talker: talker_->setPitchBend(v14); break;
        case Instrument::Poly: poly_->setPitchBend(v14); break;
        case Instrument::FM: fm_->setPitchBend(v14); break;
        case Instrument::Organ: organ_->setPitchBend(v14); break;
        case Instrument::Piano: piano_->setPitchBend(float(v14 - 8192) / 8192.f * 2.f); break;
        case Instrument::Penta: penta_->setPitchBend(v14); break;
        default: break;
        }
    }
    // The mod wheel: each instrument's own use. The organ's turns the rotary
    // speaker fast when pushed past the middle and slow when pulled back (it
    // speeds up and slows down as a real one does); the e-piano's and clav's
    // add tremolo; the piano's is tape wobble; the synths' their Mod Wheel setting.
    void wheel(int v) {
        switch (current_) {
        case Instrument::Mono: mono_->setModWheel(v); break;
        case Instrument::Duo: duo_->setModWheel(v); break;
        case Instrument::Reel: reel_->setModWheel(v); break;
        case Instrument::Boom: boom_->setModWheel(v); break;
        case Instrument::Mallets: mallets_->setModWheel(v); break;
        case Instrument::Bass: bass_->setModWheel(v); break;
        case Instrument::Drums: drums_->setModWheel(v); break;
        case Instrument::Strings: strings_->setModWheel(v); break;
        case Instrument::Talker: talker_->setModWheel(v); break;
        case Instrument::Poly: poly_->setModWheel(v); break;
        case Instrument::FM: fm_->setModWheel(v); break;
        case Instrument::Clav: clav_->setModWheel(v); break;
        case Instrument::Organ: {
            bool fast = v >= 64;
            if (last_wheel_ < 0 ? fast : fast != (last_wheel_ >= 64)) rotary(fast);
            last_wheel_ = v;
            break;
        }
        case Instrument::Piano: piano_->setModWheel(float(v) / 127.f); break;
        case Instrument::Penta: penta_->setModWheel(v); break;
        default: ep_->setModWheel(v); break;
        }
    }
    void rotary(bool fast) {
        organ_->setParam(openbeat::organ::Speed, float(fast ? openbeat::organ::SpeedFast : openbeat::organ::SpeedSlow));
        rotary_fast_.store(fast, std::memory_order_relaxed);
    }
    // The sustain pedal; on the organ it switches the rotary speed, as on most organ setups.
    void sustain(bool down) {
        switch (current_) {
        case Instrument::Mono: mono_->setSustain(down); break;
        case Instrument::Duo: duo_->setSustain(down); break;
        case Instrument::Reel: reel_->setSustain(down); break;
        case Instrument::Boom: boom_->setSustain(down); break;
        case Instrument::Mallets: mallets_->setSustain(down); break;
        case Instrument::Bass: bass_->setSustain(down); break;
        case Instrument::Drums: drums_->setSustain(down); break;
        case Instrument::Strings: strings_->setSustain(down); break;
        case Instrument::Talker: talker_->setSustain(down); break;
        case Instrument::Poly: poly_->setSustain(down); break;
        case Instrument::FM: fm_->setSustain(down); break;
        case Instrument::Clav: clav_->setSustain(down); break;
        case Instrument::Organ: if (down && !pedal_) rotary(!rotary_fast_.load(std::memory_order_relaxed)); break;
        case Instrument::Piano: piano_->setSustain(down); break;
        case Instrument::Penta: penta_->setSustain(down); break;
        default: ep_->setSustain(down); break;
        }
        pedal_ = down;
    }
    void pressure(int v) {
        switch (current_) {
        case Instrument::Mono: mono_->setAftertouch(v); break;
        case Instrument::Duo: duo_->setAftertouch(v); break;
        case Instrument::Reel: reel_->setAftertouch(v); break;
        case Instrument::Boom: boom_->setAftertouch(v); break;
        case Instrument::Mallets: mallets_->setAftertouch(v); break;
        case Instrument::Bass: bass_->setAftertouch(v); break;
        case Instrument::Drums: drums_->setAftertouch(v); break;
        case Instrument::Strings: strings_->setAftertouch(v); break;
        case Instrument::Talker: talker_->setAftertouch(v); break;
        case Instrument::Poly: poly_->setAftertouch(v); break;
        case Instrument::FM: fm_->setAftertouch(v); break;
        case Instrument::Penta: penta_->setAftertouch(v); break;
        default: break;
        }
    }
    void select(Instrument i) {
        if (i == current_ && selected_once_) return;
        // The one you leave keeps playing the sequences' notes (and any key still
        // held, until you let go); its pedal comes up.
        if (pedal_) { sustain(false); pedal_ = true; }
        current_ = i; selected_once_ = true;
        wake(i);
        shown_.store(uint8_t(i), std::memory_order_relaxed);
        load_macros();
    }
    void apply_preset(Instrument i, int p) {
        p = std::clamp(p, 0, count_[size_t(i)] - 1);
        switch (i) {
        case Instrument::Mono: mono_->setValues(openbeat::mono::factoryPresets()[size_t(p)].values); break;
        case Instrument::Duo: duo_->setValues(openbeat::duo::factoryPresets()[size_t(p)].values); break;
        case Instrument::Reel: reel_->setValues(openbeat::reel::factoryPresets()[size_t(p)].values); break;
        case Instrument::Boom: boom_->setValues(openbeat::boom::factoryPresets()[size_t(p)].values); break;
        case Instrument::Mallets: mallets_->setValues(openbeat::mallets::factoryPresets()[size_t(p)].values); break;
        case Instrument::Bass: bass_->setValues(openbeat::bass::factoryPresets()[size_t(p)].values); break;
        case Instrument::Drums: drums_->setValues(openbeat::drums::factoryPresets()[size_t(p)].values); break;
        case Instrument::Strings: strings_->setValues(openbeat::strings::factoryPresets()[size_t(p)].values); break;
        case Instrument::Talker: talker_->setValues(openbeat::talker::factoryPresets()[size_t(p)].values); break;
        case Instrument::Poly: {
            poly_->setValues(openbeat::poly::factoryPresets()[size_t(p)].values);
            poly_->setParam(openbeat::poly::Voices, std::min(poly_->getParam(openbeat::poly::Voices), 1.f)); // 6 or 8 voices on the MPC
            break;
        }
        case Instrument::FM: {
            const auto& pr = openbeat::fm::factoryPresets()[size_t(p)];
            fm_->allNotesOff(); fm_->setPatch(pr.patch); fm_->setVoiceMode(pr.voiceMode);
            for (int m = 0; m < openbeat::fm::NumMacros; ++m) fm_->setMacro(m, pr.macros[size_t(m)]);
            break;
        }
        case Instrument::EPiano: {
            // The recorded tine and reed pianos aren't on the card, and without them those presets
            // fell back to the oldest, most "digital" tine. Here they play our newest models instead:
            // Tine MK1 (fitted to a real Mark I) and Reed Model 2. Lighter on the CPU too.
            namespace ep = openbeat::epiano;
            ep_->loadPreset(ep_presets(false)[size_t(p)]);
            const int m = ep::paramToModel(ep_->getParam(ep::Model));
            if (m == ep::ModelStudio || m == ep::ModelTine || m == ep::ModelTine2) ep_->setParam(ep::Model, ep::modelToParam(ep::ModelTineMK1));
            else if (m == ep::ModelTinePure && !ep_->hasBank(2)) ep_->setParam(ep::Model, ep::modelToParam(ep::ModelTineMK1));
            else if (m == ep::ModelStudioReed || m == ep::ModelReed || m == ep::ModelReed2) ep_->setParam(ep::Model, ep::modelToParam(ep::ModelReedModel2));
            break;
        }
        case Instrument::Clav: clav_->loadPreset(ep_presets(true)[size_t(p)]); break;
        case Instrument::Wurly: {
            namespace ep = openbeat::epiano;
            const auto& v = wurly_presets()[size_t(p)].values;
            for (int k = 0; k < ep::NumParams; ++k) ep_->setParam(k, v[size_t(k)]);
            if (!ep_->hasBank(3)) ep_->setParam(ep::Model, ep::modelToParam(ep::ModelReedModel2));
            break;
        }
        case Instrument::Organ: {
            // A sound leaves the player's own settings (split, wheel, pedal) and the rotary speed alone.
            const auto& v = openbeat::organ::factoryPresets()[size_t(p)].values;
            for (int k = 0; k < openbeat::organ::NumParams; ++k)
                if (!openbeat::organ::isPlayerSetting(k) && k != openbeat::organ::Speed) organ_->setParam(k, v[size_t(k)]);
            break;
        }
        case Instrument::Piano: {
            const auto& v = obz::piano::presets()[size_t(p)].v;
            for (int k = 0; k < obz::piano::NumParams; ++k) piano_->setParam(k, v[size_t(k)]);
            break;
        }
        case Instrument::Penta: {
            penta_->setValues(openbeat::penta::factoryPresets()[size_t(p)].values);
            penta_->setParam(openbeat::penta::Voices, std::min(penta_->getParam(openbeat::penta::Voices), 1.f)); // 5 or 8 voices on the MPC
            break;
        }
        default: break;
        }
        preset_[size_t(i)].store(p, std::memory_order_relaxed);
        if (i == current_) load_macros();
    }
    // The knobs show where the preset left each setting.
    void load_macros() { for (int k = 0; k < KeySettings; ++k) macro_[size_t(k)].store(get_macro(k), std::memory_order_relaxed); }
    float get_macro(int k) const {
        const Setting& s = settings(current_)[size_t(k)];
        if (s.param < 0) return 0.f;
        float raw = 0;
        switch (current_) {
        case Instrument::Mono: raw = mono_->getParam(s.param); break;
        case Instrument::Duo: raw = duo_->getParam(s.param); break;
        case Instrument::Reel: raw = reel_->getParam(s.param); break;
        case Instrument::Boom: raw = boom_->getParam(s.param); break;
        case Instrument::Mallets: raw = mallets_->getParam(s.param); break;
        case Instrument::Bass: raw = bass_->getParam(s.param); break;
        case Instrument::Drums: raw = drums_->getParam(s.param); break;
        case Instrument::Strings: raw = strings_->getParam(s.param); break;
        case Instrument::Talker: raw = talker_->getParam(s.param); break;
        case Instrument::Poly: raw = poly_->getParam(s.param); break;
        case Instrument::FM: raw = fm_->getMacro(s.param); break;
        case Instrument::Clav: raw = clav_->getParam(s.param); break;
        case Instrument::Organ: raw = organ_->getParam(s.param); break;
        case Instrument::Piano: raw = piano_->getParam(s.param); break;
        case Instrument::Penta: raw = penta_->getParam(s.param); break;
        default: raw = ep_->getParam(s.param); break;
        }
        return s.steps > 1 ? std::clamp(raw / float(s.steps - 1), 0.f, 1.f) : raw;
    }
    void set_macro(int k, float v) {
        if (k < 0 || k >= KeySettings) return;
        const Setting& s = settings(current_)[size_t(k)];
        if (s.param < 0) return;
        v = std::clamp(v, 0.f, 1.f);
        float raw = s.steps > 1 ? float(position(s, v)) : v;
        switch (current_) {
        case Instrument::Mono: mono_->setParam(s.param, raw); break;
        case Instrument::Duo: duo_->setParam(s.param, raw); break;
        case Instrument::Reel: reel_->setParam(s.param, raw); break;
        case Instrument::Boom: boom_->setParam(s.param, raw); break;
        case Instrument::Mallets: mallets_->setParam(s.param, raw); break;
        case Instrument::Bass: bass_->setParam(s.param, raw); break;
        case Instrument::Drums: drums_->setParam(s.param, raw); break;
        case Instrument::Strings: strings_->setParam(s.param, raw); break;
        case Instrument::Talker: talker_->setParam(s.param, raw); break;
        case Instrument::Poly: poly_->setParam(s.param, raw); break;
        case Instrument::FM: fm_->setMacro(s.param, raw); break;
        case Instrument::Clav: clav_->setParam(s.param, raw); break;
        case Instrument::Organ: organ_->setParam(s.param, raw); if (s.param2 >= 0) organ_->setParam(s.param2, raw); break;
        case Instrument::Piano: piano_->setParam(s.param, raw); break;
        case Instrument::Penta: penta_->setParam(s.param, raw); break;
        default: ep_->setParam(s.param, raw); break;
        }
        macro_[size_t(k)].store(v, std::memory_order_relaxed);
    }

    std::unique_ptr<openbeat::mono::Engine> mono_;
    std::unique_ptr<openbeat::duo::Engine> duo_;
    std::unique_ptr<openbeat::reel::Engine> reel_;
    std::unique_ptr<openbeat::boom::Engine> boom_;
    std::unique_ptr<openbeat::mallets::Engine> mallets_;
    std::unique_ptr<openbeat::bass::Engine> bass_;
    std::unique_ptr<openbeat::drums::Engine> drums_;
    std::unique_ptr<openbeat::strings::Engine> strings_;
    std::unique_ptr<openbeat::talker::Engine> talker_;
    const float* voice_ = nullptr; // Talker: the voice for the next render (mono), null: silence
    std::unique_ptr<openbeat::poly::Engine> poly_;
    std::unique_ptr<openbeat::fm::Engine> fm_;
    std::unique_ptr<openbeat::epiano::Engine> ep_, clav_;
    std::unique_ptr<openbeat::organ::Engine> organ_;
    std::unique_ptr<obz::piano::Engine> piano_;
    std::unique_ptr<openbeat::penta::Engine> penta_;
    std::shared_ptr<const obz::piano::Bank> piano_bank_;
    std::thread piano_loader_;
    std::atomic<int> piano_state_ {PianoNone};
    bool piano_given_ = false; // audio thread
    Instrument current_ = Instrument::EPiano; bool selected_once_ = false;
    std::array<int, size_t(Instrument::Count)> count_ {};
    std::array<std::atomic<int>, size_t(Instrument::Count)> preset_ {};
    std::array<std::atomic<float>, KeySettings> macro_ {};
    std::atomic<uint8_t> shown_ {uint8_t(Instrument::EPiano)};
    std::atomic<float> meter_ {0};
    std::atomic<bool> rotary_fast_ {false};
    std::array<float, 256> bl_ {}, br_ {};
    float level_ = 0.7f;
    int calm_ = 0, cap_ = 16; // audio blocks in a row with time to spare (the CPU guard)
    int last_wheel_ = -1; bool pedal_ = false; // audio thread
    double rate_; bool asleep_ = false; // audio thread
    std::array<bool, size_t(Instrument::Count)> awake_ {};
    std::array<int, size_t(Instrument::Count)> quiet_of_ {};
    std::array<uint8_t, 128> live_ {}; // the instrument each key you play started on
};

} // namespace obloops

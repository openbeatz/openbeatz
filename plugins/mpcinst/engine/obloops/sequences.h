// SPDX-License-Identifier: AGPL-3.0-only
// Sequences for OB Loops: pad hits on a grid of 960 ticks per beat, a length
// in bars, and the recording pass each hit came from (so undo takes back one
// pass). Audio thread only; fixed size.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include "obloops/kit.h"

namespace obloops {

constexpr int Sequences = 16;
constexpr int Ppq = 960;
constexpr int KeyAll = 0xfe; // key_out: a release for every instrument
constexpr uint16_t KeyPad = 0xffff; // an event of the instrument (MPK keys): SeqEvent.note, velocity 0 = note off
constexpr uint16_t AutoPad = 0xfffe; // a knob move: SeqEvent.note = what it moves (auto_id), velocity << 8 | inst = its value (0..32767)

struct SeqEvent {
    uint32_t tick = 0;     // 0 .. bars * 4 * Ppq
    uint16_t pad = 0; // the drum pad (track * 128 + bank * 16 + pad), or KeyPad / AutoPad
    uint8_t velocity = 0;
    bool hidden = false;   // undone, kept for redo
    uint8_t note = 0;      // pad == KeyPad: the MIDI note
    uint8_t inst = 0xff;   // pad == KeyPad: the instrument it was played on (0xff: whichever is selected)
    uint16_t pass = 0;
    int32_t born = -1;     // the player's cycle it was recorded in: not replayed in that cycle (Sequence::born_*)
    uint16_t shows = 0;    // an edit (drum roll) replaced it: undoing that pass shows it again
    uint16_t length = 0;   // drum pads (Step Edit): ticks a Note On pad holds (0: one step of 1/16)
    bool muted = false;    // drum pads: kept, but not played (Step Edit's MUTE)
    int8_t tune = 0;       // drum pads: semitones on the pad's tuning (Step Edit's SHIFT + K3)
};

// OB Sampler's Step Edit: one edit of a sequence. The visible drum hits of `pads` from tick `from`
// up to `to` go (undo brings them back), and `add` comes in, as one undo step.
struct SeqEdit {
    int seq = 0;
    uint32_t from = 0, to = 0;
    PadBits pads;
    uint16_t auto_lo = 0, auto_hi = 0; // and the knob moves (AutoPad) of ids auto_lo .. auto_hi - 1 there
    int count = 0;
    std::array<SeqEvent, 4096> add {};
};

inline int auto_value(const SeqEvent& e) { return int(e.velocity) << 8 | int(e.inst); }

struct Sequence {
    static constexpr int Capacity = 4096;
    std::array<SeqEvent, Capacity> events {};
    int count = 0;
    int bars = 2;
    uint16_t next_pass = 1;
    // Which run of the transport, and which player start, the born cycles count from: a later
    // start (stop and play again, the sequence moved to the grid) counts its cycles afresh and
    // must not skip what was recorded in its own cycle N.
    uint32_t born_run = 0;
    // The LOOP grid with this section: per column, the slot it plays (0-3), -1 none, -2 leave as it is.
    // Saved with SEQ RECORD + pad in LOOP mode; applied when the section starts.
    static constexpr int8_t GridFree = -2;
    std::array<int8_t, 4> grid {{GridFree, GridFree, GridFree, GridFree}};
    // Mutes this section brings with it (MUTE + pad, MUTE + key in SEQ mode): pads and instruments.
    bool mutes_set = false;
    std::array<uint64_t, DrumPads / 64> pad_mutes {};
    uint16_t inst_mutes = 0;
    uint16_t track_mutes = 0; // drum tracks muted in this section (OB Sampler)
    // The tempo this section brings when it starts (0: as it is) and its beats per bar (0: four). Sequences only
    // follow a tempo change while no audio loops hold the tempo.
    float bpm = 0; int meter = 0;
    bool pad_muted(int p) const { return p >= 0 && p < DrumPads && (pad_mutes[size_t(p / 64)] >> (p % 64) & 1); }
    void set_pad_muted(int p, bool m) { if (p < 0 || p >= DrumPads) return; uint64_t b = 1ull << (p % 64); if (m) pad_mutes[size_t(p / 64)] |= b; else pad_mutes[size_t(p / 64)] &= ~b; }
    bool has_grid() const { for (auto g : grid) if (g != GridFree) return true; return false; }
    int64_t born_start = -1;

    int visible() const { int n = 0; for (int i = 0; i < count; ++i) n += !events[size_t(i)].hidden; return n; }
    // Inserts in tick order; returns its index, or -1 when full.
    int insert(const SeqEvent& e) {
        if (count == Capacity) return -1;
        int at = int(std::upper_bound(events.begin(), events.begin() + count, e.tick,
                                      [](uint32_t t, const SeqEvent& x) { return t < x.tick; }) - events.begin());
        std::move_backward(events.begin() + at, events.begin() + count, events.begin() + count + 1);
        events[size_t(at)] = e; ++count;
        return at;
    }
    template <class Pred> void remove_if(Pred&& pred) {
        int w = 0;
        for (int i = 0; i < count; ++i) if (!pred(events[size_t(i)])) events[size_t(w++)] = events[size_t(i)];
        count = w;
    }
    // Undo (hidden) or redo a pass: its hits go or come back, and the hits it replaced the other way.
    void set_hidden(uint16_t pass, bool hidden) {
        for (int i = 0; i < count; ++i) {
            auto& e = events[size_t(i)];
            if (e.pass == pass) e.hidden = hidden;
            else if (e.shows == pass) e.hidden = !hidden;
        }
    }
    // The visible hit of `pad` nearest `tick`, within `window` ticks; -1 if none.
    int nearest(int pad, int64_t tick, int64_t window) const {
        int best = -1; int64_t d = window + 1;
        for (int i = 0; i < count; ++i) {
            const auto& e = events[size_t(i)];
            if (e.hidden || e.pad != pad) continue;
            int64_t x = std::llabs(int64_t(e.tick) - tick);
            if (x < d) { d = x; best = i; }
        }
        return best;
    }
    void clear() { count = 0; next_pass = 1; grid.fill(GridFree); mutes_set = false; pad_mutes = {}; inst_mutes = 0; track_mutes = 0; bpm = 0; meter = 0; }
};

// The note off that ends the note on at index i (events in tick order, hidden ones skipped): the
// next event of the same note and instrument, going round the end; -1 when another note on comes first.
inline int note_end(const SeqEvent* ev, int count, int i) {
    const SeqEvent& on = ev[i];
    for (int k = 1; k < count; ++k) {
        int j = (i + k) % count;
        const SeqEvent& e = ev[j];
        if (e.hidden || e.pad != KeyPad || e.note != on.note || e.inst != on.inst) continue;
        return e.velocity == 0 ? j : -1;
    }
    return -1;
}

// Plays one sequence from a start frame, looping its length.
struct SeqPlayer {
    int seq = -1;
    int64_t start = 0;
    int64_t cycle = -1;     // which time round
    int next = 0;           // next event index to check
    int64_t stop_at = -1;   // queued stop
    int pending_seq = -1;   // queued switch
    int64_t switch_at = 0;
    bool active() const { return seq >= 0; }
    void play(int s, int64_t at) { seq = s; start = at; cycle = -1; next = 0; stop_at = -1; pending_seq = -1; }
    void stop() { seq = -1; stop_at = -1; pending_seq = -1; }
};

// Knob moves across the whole song (recorded while recording through the song):
// song frame, what it moves (auto_id), value 0..32767. In order of frame.
struct SongMove { int64_t pos = 0; uint16_t value = 0; uint8_t id = 0; uint8_t pass = 0; };
struct SongMoves {
    static constexpr int Capacity = 16384;
    std::array<SongMove, Capacity> moves {};
    int count = 0;
    // The first move at or after pos.
    int lower(int64_t pos) const {
        int lo = 0, hi = count;
        while (lo < hi) { int mid = (lo + hi) / 2; if (moves[size_t(mid)].pos < pos) lo = mid + 1; else hi = mid; }
        return lo;
    }
    // Index it went in at, -1 full. After any others at the same frame.
    int insert(const SongMove& m) {
        if (count >= Capacity) return -1;
        int at = lower(m.pos + 1);
        for (int i = count; i > at; --i) moves[size_t(i)] = moves[size_t(i - 1)];
        moves[size_t(at)] = m; ++count;
        return at;
    }
    template <class F> int remove_if(F f) {
        int w = 0;
        for (int i = 0; i < count; ++i) if (!f(moves[size_t(i)])) moves[size_t(w++)] = moves[size_t(i)];
        int gone = count - w; count = w; return gone;
    }
};

} // namespace obloops

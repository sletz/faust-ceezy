// The note sequences every benchmark engine plays (bench/bench.cpp, the JITs of
// bench/run.py, bench/wasm-bench.mjs). Events land on 512-frame block
// boundaries, the same frames for every engine, as a host delivers them with a
// block-granular MIDI buffer. The tones are those of bench/generated/tones.h.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct MidiEvent
{
    int64_t frame;
    uint8_t status, data1, data2;
};

struct Workload
{
    std::string name;
    std::string description;
    int tone;                    // index in tones.h: 0 FLUTE, 1 STRING SECTION, 2 RESO BASS
    std::vector<MidiEvent> events;
};

inline std::vector<Workload> makeWorkloads (int64_t frames, int rate)
{
    std::vector<Workload> list;

    // 8 notes held for the whole run on a one-line tone that sustains: every
    // voice computes on every sample, the pure per-voice cost.
    Workload full { "8-voices", "8 notes held, FLUTE (one line, sustains)", 0, {} };
    for (int k = 0; k < 8; ++k)
        full.events.push_back ({ 0, 0x90, uint8_t (48 + 3 * k), 100 });
    list.push_back (full);

    // 4 notes held on a two-line tone: the four voices of 1+1', 8 lines.
    Workload lines { "4-voices-2-lines", "4 notes held, STRING SECTION (1+1', sustains)", 1, {} };
    for (int k = 0; k < 4; ++k)
        lines.events.push_back ({ 0, 0x90, uint8_t (48 + 4 * k), 100 });
    list.push_back (lines);

    // A bass line: one note every 250 ms, held 200 ms. Mostly 1-2 voices sound.
    // 0.25 s and 0.2 s at 48 kHz are 12000 and 9600 frames; the events go to
    // the start of their block.
    Workload phrase { "bass-line", "bass line, 4 notes/s, RESO BASS", 2, {} };
    const int pattern[] = { 36, 36, 48, 43, 36, 46, 48, 41 };
    const int64_t step = rate / 4, hold = rate / 5;
    auto block = [] (int64_t f) { return f / 512 * 512; };
    for (int64_t t = 0, i = 0; t + hold < frames; t += step, ++i)
    {
        auto note = uint8_t (pattern[i % 8]);
        phrase.events.push_back ({ block (t), 0x90, note, 100 });
        phrase.events.push_back ({ block (t + hold), 0x80, note, 0 });
    }
    list.push_back (phrase);

    // Nothing played: the cost of an idle instrument.
    list.push_back ({ "idle", "no notes", 0, {} });
    return list;
}

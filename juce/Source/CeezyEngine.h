// The Ceezy polyphonic host for the plugin: 8 Faust voices (CeezyVoice,
// dsp/ceezy.dsp) and the output stage (CeezyEffect, dsp/effect.dsp), compiled
// to C++ by faust-rs into generated/juce. A line-by-line port of
// web/ceezy-engine.js, so that the plugin and the web page play alike; both do
// what the Cmajor processor does around its voices
// (reference/ceezy/patch/Ceezy.cmajor):
// - handle(): the MIDI channel, note on and off, the pitch wheel, all notes off;
// - noteOn(): eight voices, four with two lines; a free voice, else the one
//   that started first; in solo (Solo or Tone Mix) one voice and the keys
//   held, the last one sounding;
// - start(): a voice that still sounds is damped first (`damp`), and starts
//   its note on the frame after its volume is done (`damped` output), or
//   glides to it in solo with the portamento (a new `key`, gate held);
// - begin(): `glides` says whether the note glides from the voice's previous
//   one; the gate moves to another positive value, a new note for the voice
//   even when its gate was held.
// No JUCE here: juce/tools/EngineRender.cpp renders with it alone.
#pragma once

#include "CeezyData.h"
#include "CeezyVoice.h"
#include "CeezyEffect.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ceezy
{
// The zones of a Faust DSP by label. The labels are the names of the Cmajor
// endpoints (ParamInfo::name), plus the voice controls key, gate, damp,
// glides and Pitch Wheel.
struct ZoneMap : public UI
{
    std::map<std::string, FAUSTFLOAT*> zones;

    FAUSTFLOAT* find (const std::string& label) const
    {
        const auto it = zones.find (label);
        return it == zones.end() ? nullptr : it->second;
    }

    void openTabBox (const char*) override {}
    void openHorizontalBox (const char*) override {}
    void openVerticalBox (const char*) override {}
    void closeBox() override {}
    void addButton (const char* label, FAUSTFLOAT* zone) override { zones[label] = zone; }
    void addCheckButton (const char* label, FAUSTFLOAT* zone) override { zones[label] = zone; }
    void addVerticalSlider (const char* label, FAUSTFLOAT* zone, FAUSTFLOAT, FAUSTFLOAT, FAUSTFLOAT, FAUSTFLOAT) override { zones[label] = zone; }
    void addHorizontalSlider (const char* label, FAUSTFLOAT* zone, FAUSTFLOAT, FAUSTFLOAT, FAUSTFLOAT, FAUSTFLOAT) override { zones[label] = zone; }
    void addNumEntry (const char* label, FAUSTFLOAT* zone, FAUSTFLOAT, FAUSTFLOAT, FAUSTFLOAT, FAUSTFLOAT) override { zones[label] = zone; }
    void addHorizontalBargraph (const char*, FAUSTFLOAT*, FAUSTFLOAT, FAUSTFLOAT) override {}
    void addVerticalBargraph (const char*, FAUSTFLOAT*, FAUSTFLOAT, FAUSTFLOAT) override {}
    void addSoundfile (const char*, const char*, Soundfile**) override {}
    void declare (FAUSTFLOAT*, const char*, const char*) override {}
};

class Engine
{
public:
    static constexpr int blockSize = 128;
    static constexpr int numVoices = 8, maxHeld = 8;

    struct Stats
    {
        int active = 0;
        float peak = 0.0f;
    };

    Engine()
    {
        effect = std::make_unique<CeezyEffect>();
        effect->buildUserInterface (&effectZones);
        for (auto& v : voices)
        {
            v.dsp = std::make_unique<CeezyVoice>();
            v.dsp->buildUserInterface (&v.zones);
            v.key = v.zones.find ("key");
            v.gate = v.zones.find ("gate");
            v.damp = v.zones.find ("damp");
            v.glides = v.zones.find ("glides");
            v.wheel = v.zones.find ("Pitch Wheel");
        }
        for (int i = 0; i < numParams; ++i)
        {
            values[size_t (i)] = params[i].init;
            for (const auto& v : voices)
                if (auto* z = v.zones.find (params[i].name))
                    zones[size_t (i)].push_back (z);
            if (auto* z = effectZones.find (params[i].name))
                zones[size_t (i)].push_back (z);
        }
        solo = paramIndex ("solo");
        toneMix = paramIndex ("toneMix");
        lineSelect = paramIndex ("lineSelect");
        power = paramIndex ("power");
        portamentoOn = paramIndex ("portamentoOn");
        midiChannel = paramIndex ("midiChannel");
        prepare (48000);
    }

    // True when every parameter and voice control reaches a zone of the DSPs.
    bool complete() const
    {
        for (const auto& z : zones)
            if (z.empty())
                return false;
        for (const auto& v : voices)
            if (! v.key || ! v.gate || ! v.damp || ! v.glides || ! v.wheel)
                return false;
        return true;
    }

    // Initializes the DSPs at a sample rate, silent; the controls keep their values.
    void prepare (int sampleRate)
    {
        effect->init (sampleRate);
        for (auto& v : voices)
        {
            v.dsp->init (sampleRate);
            v.reset();
            *v.glides = 1;
            *v.wheel = wheel;
        }
        for (int i = 0; i < numParams; ++i)
            set (i, values[size_t (i)]);
        heldNotes.clear();
        clock = 0;
    }

    // Sets a parameter (an index of params[]) in every DSP that reads it.
    void set (int index, float value)
    {
        values[size_t (index)] = value;
        for (auto* z : zones[size_t (index)])
            *z = value;
    }

    void set (const char* id, float value)
    {
        if (const int i = paramIndex (id); i >= 0)
            set (i, value);
    }

    float get (int index) const { return values[size_t (index)]; }

    bool isMono() const { return get (solo) > 0.5f || get (toneMix) > 0.5f; }
    bool hasTwoLines() const { return get (lineSelect) > 1.5f; }
    bool powered() const { return get (power) > 0.5f; }

    // handle(): a MIDI message (1 to 3 bytes).
    void midi (const uint8_t* data, int size)
    {
        if (size < 1 || data[0] >= 0xf0)
            return;
        const int status = data[0];
        const int d1 = size > 1 ? data[1] & 0x7f : 0, d2 = size > 2 ? data[2] & 0x7f : 0;
        const int channel = (status & 0x0f) + 1, kind = status & 0xf0;
        if (channel != int (std::lround (get (midiChannel))))
            return;
        if (kind == 0x90 && d2 > 0)
            noteOn (d1);
        else if (kind == 0x80 || kind == 0x90)
            noteOff (d1);
        else if (kind == 0xe0)
        {
            wheel = float (((d2 << 7) | d1) - 8192) / 8192.0f;
            for (auto& v : voices)
                *v.wheel = wheel;
        }
        else if (kind == 0xb0 && (d1 == 123 || d1 == 120))
            allNotesOff();
    }

    void midi (int status, int d1, int d2)
    {
        const uint8_t data[3] = { uint8_t (status), uint8_t (d1), uint8_t (d2) };
        midi (data, 3);
    }

    void allNotesOff()
    {
        heldNotes.clear();
        for (auto& v : voices)
            if (v.held || v.waits)
                stop (v);
    }

    // All notes off and silence at once (the Stop button): not a MIDI message of the patch.
    void panic()
    {
        heldNotes.clear();
        for (auto& v : voices)
        {
            v.dsp->instanceClear();
            v.active = v.held = v.waits = false;
            v.gateValue = v.seen = 0;
            *v.gate = 0;
            *v.damp = 0;
        }
        effect->instanceClear();
    }

    // Renders frames (<= blockSize) into left/right.
    Stats compute (int frames, float* left, float* right)
    {
        auto* mix = effectIn[0].data();
        std::fill (mix, mix + frames, 0.0f);
        Stats stats;
        if (! powered())
        {
            // main(): with the power off, no voice plays and no key is held
            heldNotes.clear();
            for (auto& v : voices)
            {
                if (v.held || v.waits || v.gateValue != 0)
                {
                    v.gateValue = 0;
                    *v.gate = 0;
                    *v.damp = 0;
                }
                v.active = v.held = v.waits = false;
            }
        }
        else
        {
            for (auto& v : voices)
            {
                // An inactive voice is not rendered, as in Cmajor: its state does not move
                if (! v.active && ! v.waits)
                    continue;
                int done = 0;
                // A damped voice renders frame by frame until it can start its note
                while (v.waits && done < frames)
                {
                    v.run (1);
                    v.seen = v.gateValue;
                    mix[done] += v.out[0][0];
                    v.active = v.out[1][0] > 0;
                    done += 1;
                    if (v.out[2][0] > 0 || ! v.active)
                        begin (v, v.nextNote, v.nextGlides);
                }
                if (done < frames)
                {
                    const int n = frames - done;
                    v.run (n);
                    v.seen = v.gateValue;
                    for (int i = 0; i < n; ++i)
                        mix[done + i] += v.out[0][size_t (i)];
                    v.active = v.out[1][size_t (n - 1)] > 0;
                }
                if (v.active)
                    stats.active += 1;
            }
        }
        FAUSTFLOAT* ins[3] = { effectIn[0].data(), effectIn[1].data(), effectIn[2].data() };
        FAUSTFLOAT* outs[2] = { left, right };
        effect->compute (frames, ins, outs);
        for (int i = 0; i < frames; ++i)
            stats.peak = std::max (stats.peak, std::abs (left[i]));
        return stats;
    }

private:
    struct Voice
    {
        std::unique_ptr<CeezyVoice> dsp;
        ZoneMap zones;
        FAUSTFLOAT *key = nullptr, *gate = nullptr, *damp = nullptr, *glides = nullptr, *wheel = nullptr;
        bool active = false, held = false, waits = false;
        int note = 0, nextNote = 0;
        bool nextGlides = false;
        uint64_t age = 0;
        float gateValue = 0; // the gate written to the voice
        float seen = 0;      // the gate the voice last rendered with
        std::array<std::array<FAUSTFLOAT, blockSize>, 3> out {};

        void run (int frames)
        {
            FAUSTFLOAT* outs[3] = { out[0].data(), out[1].data(), out[2].data() };
            dsp->compute (frames, nullptr, outs);
        }

        void reset()
        {
            active = held = waits = false;
            note = nextNote = 0;
            nextGlides = false;
            age = 0;
            gateValue = seen = 0;
            *gate = 0;
            *damp = 0;
        }
    };

    std::array<Voice, numVoices> voices;
    std::unique_ptr<CeezyEffect> effect;
    ZoneMap effectZones;
    std::array<std::array<FAUSTFLOAT, blockSize>, 3> effectIn {}; // mix, and two host flags left at 0
    std::array<std::vector<FAUSTFLOAT*>, numParams> zones;
    std::array<float, numParams> values {};
    int solo = -1, toneMix = -1, lineSelect = -1, power = -1, portamentoOn = -1, midiChannel = -1;
    std::vector<int> heldNotes;
    uint64_t clock = 0;
    float wheel = 0;

    void noteOn (int note)
    {
        if (isMono())
        {
            if (int (heldNotes.size()) < maxHeld)
                heldNotes.push_back (note);
            start (voices[0], note, heldNotes.size() > 1);
            return;
        }
        // Eight lines to play with: a free voice, or else the one that started first
        const int limit = hasTwoLines() ? numVoices / 2 : numVoices;
        int chosen = 0;
        for (int i = 0; i < limit; ++i)
        {
            if (! voices[size_t (i)].active)
            {
                chosen = i;
                break;
            }
            if (voices[size_t (i)].age < voices[size_t (chosen)].age)
                chosen = i;
        }
        start (voices[size_t (chosen)], note, true);
    }

    void noteOff (int note)
    {
        if (isMono())
        {
            heldNotes.erase (std::remove (heldNotes.begin(), heldNotes.end(), note), heldNotes.end());
            auto& v = voices[0];
            if ((v.waits ? v.nextNote : v.note) != note || ! (v.held || v.waits))
                return;
            // The key held before sounds again
            if (! heldNotes.empty())
                start (v, heldNotes.back(), true);
            else
                stop (v);
            return;
        }
        for (auto& v : voices)
            if (v.waits ? v.nextNote == note : (v.held && v.note == note))
                stop (v);
    }

    void start (Voice& v, int note, bool glides)
    {
        if (v.waits)
        {
            v.nextNote = note;
            v.nextGlides = glides;
        }
        else if (! v.active)
        {
            begin (v, note, glides);
        }
        else if (isMono() && glides && get (portamentoOn) > 0.5f && v.held)
        {
            // glideTo(): the voice sees its key change with the gate held
            v.note = note;
            *v.key = FAUSTFLOAT (note);
        }
        else if (v.gateValue != v.seen && v.gateValue > 0)
        {
            // A note begun on this frame and damped on the same frame: Cmajor damps
            // it at once (its volume is still 0) and begins the new one after the
            // frame; the voice cannot see both edges in one frame, so it begins
            // the new note instead.
            begin (v, note, glides);
        }
        else
        {
            v.waits = true;
            v.held = false;
            v.nextNote = note;
            v.nextGlides = glides;
            v.gateValue = 0;
            *v.gate = 0;
            *v.damp = 1;
        }
    }

    void begin (Voice& v, int note, bool glides)
    {
        v.note = note;
        v.active = true;
        v.held = true;
        v.waits = false;
        v.age = ++clock;
        *v.key = FAUSTFLOAT (note);
        *v.glides = glides ? 1 : 0;
        *v.damp = 0;
        v.gateValue = v.seen == 1 ? 2 : 1;
        *v.gate = v.gateValue;
    }

    static void stop (Voice& v)
    {
        v.held = false;
        // The note it was damped for never starts
        if (v.waits)
        {
            v.waits = false;
            return;
        }
        v.gateValue = 0;
        *v.gate = 0;
    }
};
} // namespace ceezy

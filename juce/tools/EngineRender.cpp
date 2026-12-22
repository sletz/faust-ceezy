// The plugin's engine without JUCE (juce/Source/CeezyEngine.h), for the tests.
//
//   engine-render CASE.txt OUT.f32
//       Renders a case of tests/web_parity.py --engine juce, as
//       tests/render-web.mjs renders it with the web engine. CASE.txt, one
//       item a line: "rate 48000", "frames 96000", "value <endpoint id> <value>",
//       "event <frame> <status> <data1> <data2>", "set <frame> <endpoint id>
//       <value>" (a parameter of the panel changed during the render). Events
//       apply at the start of their frame; OUT.f32 is interleaved stereo float32.
//   engine-render --tones OUTDIR
//       The 32 tones of the preset and internal memories as the plugin
//       recalls them (CeezyPanel::recall()), note 60 at velocity 100 for 1 s
//       of 1.5 s, 48 kHz, into OUTDIR/<index>.f32: juce/tools/Snapshot.cpp
//       renders the same through the plugin (scripts/juce_compare.py).
// Subnormals are flushed to zero, as juce::ScopedNoDenormals does in the plugin.
#include "CeezyEngine.h"

#if defined(__SSE__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
struct Event
{
    int frame, status, d1, d2;
    int param = -1; // a parameter set to `value` instead of a MIDI message
    float value = 0;
};

std::vector<float> render (ceezy::Engine& engine, std::vector<Event> events, int frames)
{
    std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.frame < b.frame; });
    std::vector<float> out (size_t (frames) * 2);
    float left[ceezy::Engine::blockSize], right[ceezy::Engine::blockSize];
    size_t next = 0;
    for (int t = 0; t < frames;)
    {
        while (next < events.size() && events[next].frame <= t)
        {
            const auto& e = events[next++];
            if (e.param >= 0)
                engine.set (e.param, e.value);
            else
                engine.midi (e.status, e.d1, e.d2);
        }
        const int until = next < events.size() ? events[next].frame : frames;
        const int n = std::min ({ ceezy::Engine::blockSize, frames - t, until - t });
        engine.compute (n, left, right);
        for (int i = 0; i < n; ++i)
        {
            out[size_t (2 * (t + i))] = left[i];
            out[size_t (2 * (t + i) + 1)] = right[i];
        }
        t += n;
    }
    return out;
}

bool write (const std::string& path, const std::vector<float>& data)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (f == nullptr)
        return false;
    std::fwrite (data.data(), sizeof (float), data.size(), f);
    std::fclose (f);
    return true;
}

int renderCase (const char* casePath, const char* outPath)
{
    std::ifstream in (casePath);
    if (! in)
    {
        std::fprintf (stderr, "cannot read %s\n", casePath);
        return 2;
    }
    int rate = 48000, frames = 0;
    std::vector<std::pair<std::string, float>> values;
    std::vector<Event> events;
    std::string line;
    while (std::getline (in, line))
    {
        std::istringstream s (line);
        std::string what;
        s >> what;
        if (what == "rate")
            s >> rate;
        else if (what == "frames")
            s >> frames;
        else if (what == "value")
        {
            std::string id;
            float v = 0;
            s >> id >> v;
            if (ceezy::paramIndex (id.c_str()) < 0)
            {
                std::fprintf (stderr, "unknown parameter %s\n", id.c_str());
                return 2;
            }
            values.emplace_back (id, v);
        }
        else if (what == "event")
        {
            Event e {};
            s >> e.frame >> e.status >> e.d1 >> e.d2;
            events.push_back (e);
        }
        else if (what == "set")
        {
            Event e {};
            std::string id;
            s >> e.frame >> id >> e.value;
            e.param = ceezy::paramIndex (id.c_str());
            if (e.param < 0)
            {
                std::fprintf (stderr, "unknown parameter %s\n", id.c_str());
                return 2;
            }
            events.push_back (e);
        }
    }
    ceezy::Engine engine;
    if (! engine.complete())
    {
        std::fprintf (stderr, "a parameter has no control in the DSPs\n");
        return 2;
    }
    for (const auto& [id, v] : values)
        engine.set (id.c_str(), v);
    engine.prepare (rate);
    return write (outPath, render (engine, events, frames)) ? 0 : 2;
}

int renderTones (const std::string& folder)
{
    std::filesystem::create_directories (folder);
    const int rate = 48000;
    for (int index = 0; index < 32; ++index)
    {
        const auto& tone = index < 16 ? ceezy::presetTones[index] : ceezy::internalTones[index - 16];
        ceezy::Engine engine;
        for (int k = 0; k < ceezy::numToneParams; ++k)
            engine.set (ceezy::toneParams[k], tone.values[k]);
        engine.set ("vibratoOn", engine.get (ceezy::paramIndex ("vibratoDepth")) > 0 ? 1.0f : 0.0f);
        engine.prepare (rate);
        const auto data = render (engine, { { 0, 0x90, 60, 100 }, { rate, 0x80, 60, 0 } }, rate * 3 / 2);
        double peak = 0;
        for (const float x : data)
            peak = std::max (peak, double (std::abs (x)));
        if (! write (folder + "/" + std::to_string (index) + ".f32", data))
            return 2;
        std::printf ("%2d %-16s peak %.4f\n", index, tone.name, peak);
    }
    return 0;
}
} // namespace

// juce::ScopedNoDenormals, for the whole run.
void flushDenormals()
{
#if defined(__aarch64__)
    uint64_t fpcr;
    asm volatile ("mrs %0, fpcr" : "=r"(fpcr));
    asm volatile ("msr fpcr, %0" : : "r"(fpcr | (uint64_t (1) << 24)));
#elif defined(__SSE__) || defined(_M_X64)
    _mm_setcsr (_mm_getcsr() | 0x8040);
#endif
}

int main (int argc, char** argv)
{
    flushDenormals();
    if (argc == 3 && std::string (argv[1]) == "--tones")
        return renderTones (argv[2]);
    if (argc == 3)
        return renderCase (argv[1], argv[2]);
    std::fprintf (stderr, "usage: engine-render CASE.txt OUT.f32 | engine-render --tones OUTDIR\n");
    return 2;
}

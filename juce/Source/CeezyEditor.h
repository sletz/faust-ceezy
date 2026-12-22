// The editor of the plugin, after the web page (web/app.js): a flat PERFORM
// view of ceezy (power, volume, pitch bend; the display and the tone memories;
// line, octave, detune, vibrato, portamento; the two lines with their DCW and
// DCA sliders), the editor of every envelope step, and a playable keyboard.
// It talks to the DSP only through the host parameters, the processor's panel
// and its keyboard state.
#pragma once

#include "CeezyProcessor.h"

#include <memory>

namespace ceezy
{
class LookAndFeel;
class Content;
} // namespace ceezy

class CeezyEditor : public juce::AudioProcessorEditor
{
public:
    explicit CeezyEditor (CeezyProcessor&);
    ~CeezyEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // For the offscreen check (tools/Snapshot.cpp): the envelope the EDIT area
    // shows, 0 to 5 (DCO 1, DCW 1, DCA 1, DCO 2, DCW 2, DCA 2).
    void showEnvelope (int index);
    // Brings every control up to date at once (the editor does it on a timer).
    void refresh();

    static constexpr int width = 1040, height = 686;

private:
    std::unique_ptr<ceezy::LookAndFeel> lookAndFeel;
    std::unique_ptr<ceezy::Content> content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CeezyEditor)
};

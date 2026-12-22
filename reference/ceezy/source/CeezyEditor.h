/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2026 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

#pragma once

#include <yup_audio_gui/yup_audio_gui.h>
#include <yup_gui_markup/yup_gui_markup.h>

#include "CeezyPlugin.h"

#include <array>

//==============================================================================
/** The editor of the CZ-101: the instrument of `ui/ceezy.yui`, a 3D scene.

    The interface reads two models: `params`, the parameters of the plugin, which its
    switches, its knobs and its sliders change by themselves, and `info`, what the panel
    shows. Its buttons and its keys raise two actions, `key` and `note`, which go to the
    panel and to the processor.

    The keys of the computer play the keyboard whenever the window of the editor gets them,
    whatever was clicked last: the two rows from A and from W are an octave and a half, Z
    and X move them an octave down and up. They are taken before the window gives them to
    the component that has the keyboard focus, which a click in the scene moves.

    A debug build shows the file of the source tree and follows it as it is saved.
*/
class CeezyEditor final
    : public yup::AudioProcessorEditor
    , private yup::DesktopInputFilter
{
public:
    explicit CeezyEditor (CeezyPlugin& processorToEdit);
    ~CeezyEditor() override;

    //==============================================================================
    bool isResizable() const override { return true; }

    yup::Size<int> getPreferredSize() const override { return { 1400, 520 }; }

    bool shouldPreserveAspectRatio() const override { return true; }

    //==============================================================================
    void resized() override;
    void paint (yup::Graphics& g) override;

private:
    void loadInterface();
    void loadTitleFont();
    bool keyTyped (yup::Component& rootComponent, const yup::KeyPress& keys, bool isDown);

    bool keyDownFiltered (yup::Component& rootComponent, const yup::KeyPress& keys, const yup::Point<float>& position) override;
    bool keyUpFiltered (yup::Component& rootComponent, const yup::KeyPress& keys, const yup::Point<float>& position) override;

    CeezyPlugin& processor;

    // The models outlive the view reading them
    yup::DataTreeBindingProvider info;
    yup::AudioParameterBindingProvider parameters;
    yup::YuiView view;

    // The note each key of the computer plays while it is held, and the octave they are in
    std::array<int, 16> typedNotes {};
    int typedOctave = 0;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CeezyEditor)
};

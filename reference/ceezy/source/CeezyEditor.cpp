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

#include "CeezyEditor.h"

#include <ceezy_ui.h>

//==============================================================================

CeezyEditor::CeezyEditor (CeezyPlugin& processorToEdit)
    : processor (processorToEdit)
    , info (processorToEdit.getPanel().getInfo())
    , parameters (*this, processorToEdit.getParameters())
{
    startParameterListening (processorToEdit);

    auto& document = view.getDocument();

    document.setModel ("info", info);
    document.setModel ("params", parameters);

    document.setAction ("key", [this] (const yup::Array<yup::var>& arguments)
    {
        if (arguments.size() == 2)
            processor.getPanel().keyChanged (arguments[0].toString(), static_cast<int> (arguments[1]) != 0);
    });

    document.setAction ("note", [this] (const yup::Array<yup::var>& arguments)
    {
        if (arguments.size() == 2)
            processor.playNote (static_cast<int> (arguments[0]), static_cast<int> (arguments[1]) != 0);
    });

    loadInterface();

    yup::Desktop::getInstance()->addInputFilter (this);

    addAndMakeVisible (view);
    setSize (getInitialSize().to<float>());
}

CeezyEditor::~CeezyEditor()
{
    yup::Desktop::getInstance()->removeInputFilter (this);

    for (const auto note : typedNotes)
        if (note != 0)
            processor.playNote (note, false);

    stopParameterListening();
}

void CeezyEditor::loadInterface()
{
    auto& loader = view.getLoader();

    loader.onLoad = [this] (const yup::Result&)
    {
        resized();
    };

#if YUP_DEBUG
    const auto sourceFile = yup::File (Ceezy_UiSourceDir).getChildFile ("ceezy.yui");

    if (sourceFile.existsAsFile() && loader.loadFile (sourceFile).wasOk())
    {
        loader.setWatching (true);
        return;
    }
#endif

    loader.loadResource ("ceezy.yui", yup::ceezy_ui_find);
    loadTitleFont();
}

void CeezyEditor::loadTitleFont()
{
    // An interface read from the resources has no folder to find the file of its font in
    auto* frame = view.getDocument().findById ("frame");

    std::size_t size = 0;
    const auto* data = yup::ceezy_ui_find ("title.ttf", size);

    if (frame == nullptr || data == nullptr)
        return;

    if (const auto font = yup::Font::loadFontFromData (yup::Span<const yup::uint8> (data, size)); font.wasOk())
        frame->setProperty ("titleFont", yup::VariantConverter<yup::Font>::toVar (font.getValue()));
}

bool CeezyEditor::keyDownFiltered (yup::Component& rootComponent, const yup::KeyPress& keys, const yup::Point<float>&)
{
    return keyTyped (rootComponent, keys, true);
}

bool CeezyEditor::keyUpFiltered (yup::Component& rootComponent, const yup::KeyPress& keys, const yup::Point<float>&)
{
    return keyTyped (rootComponent, keys, false);
}

bool CeezyEditor::keyTyped (yup::Component& rootComponent, const yup::KeyPress& keys, bool isDown)
{
    static const yup::String noteKeys ("awsedftgyhujkolp");

    const auto key = keys.getKeyName();
    const auto index = key.length() == 1 ? noteKeys.indexOf (key) : -1;
    const auto movesOctave = key == "z" || key == "x";
    const auto* native = getNativeComponent();

    // The keys of the window the editor is in
    if ((index < 0 && ! movesOctave) || native == nullptr || rootComponent.getNativeComponent() != native || ! isShowing())
        return false;

    // A shortcut and the text typed in a field are not notes. A key that is let go is, so no note hangs
    const auto modifiers = keys.getModifiers();

    if (isDown && (modifiers.isCommandDown() || modifiers.isControlDown() || modifiers.isAltDown() || dynamic_cast<yup::TextInputTarget*> (native->getFocusedComponent()) != nullptr))
        return false;

    if (movesOctave)
    {
        if (isDown)
            typedOctave = yup::jlimit (-1, 2, typedOctave + (key == "x" ? 1 : -1));

        return true;
    }

    auto& note = typedNotes[static_cast<size_t> (index)];

    // A key that is held is typed again and again: it plays once
    if (isDown == (note != 0))
        return true;

    if (isDown)
        note = 48 + 12 * typedOctave + index;

    processor.playNote (note, isDown);

    if (! isDown)
        note = 0;

    return true;
}

//==============================================================================

void CeezyEditor::resized()
{
    // A scene is drawn at the size of its component: the instrument is laid out as large as
    // the editor shows it, keeping its shape
    const auto designSize = getPreferredSize().to<float>();
    const auto bounds = getLocalBounds();
    const auto scale = yup::jmin (bounds.getWidth() / designSize.getWidth(), bounds.getHeight() / designSize.getHeight());

    view.setBounds ({ 0.0f, 0.0f, designSize.getWidth() * scale, designSize.getHeight() * scale });
}

void CeezyEditor::paint (yup::Graphics& g)
{
    g.setFillColor (yup::Color (0xff08090b));
    g.fillAll();
}

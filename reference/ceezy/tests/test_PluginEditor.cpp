/*
  ==============================================================================

   YUP Template - TEST application.

   This application runs the test suite for the YUP Template using
   Google Test. Run this application with `just test` (or build the `*_tests`
   target with -DBUILD_TESTS=ON and execute it directly).

  ==============================================================================
*/

#include <gtest/gtest.h>

#include "helpers/Helpers.h"

#include <memory>

TEST (PluginEditor, ConstructsWithPreferredSizeAndResizes)
{
    test::EditorContext context;
    auto& editor = context.editor;

    EXPECT_TRUE (editor.isResizable());
    EXPECT_TRUE (editor.shouldPreserveAspectRatio());

    const auto preferred = editor.getPreferredSize();
    EXPECT_EQ (preferred.getWidth(), 1400);
    EXPECT_EQ (preferred.getHeight(), 520);

    editor.setBounds (0.0f,
                      0.0f,
                      static_cast<float> (preferred.getWidth()),
                      static_cast<float> (preferred.getHeight()));

    editor.setBounds (0.0f,
                      0.0f,
                      static_cast<float> (preferred.getWidth()) * 2.0f,
                      static_cast<float> (preferred.getHeight()) * 2.0f);
}

TEST (PluginEditor, ProcessorCreatesEditor)
{
    auto processor = test::makePreparedProcessor();

    std::unique_ptr<yup::AudioProcessorEditor> editor (processor->createEditor());
    ASSERT_NE (editor, nullptr);
    auto* view = dynamic_cast<yup::YuiView*> (editor->getChildComponent (0));
    ASSERT_NE (view, nullptr);
    EXPECT_NE (view->getDocument().findById ("frame"), nullptr);
}

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins the undo and redo steps (model/NazgUndoStack.h).
//
// Registered with CTest:  ctest --test-dir build_VS2022 -C Debug --output-on-failure

#include "model/NazgUndoStack.h"

#include "TestSupport.h"

#include <string>
#include <vector>

using nazg::UndoStack;

namespace
{
    void TestSteps()
    {
        std::printf("steps back and forth\n");

        // A state of one value; each step sets it.
        UndoStack<int> history;
        int            value = 0;
        const auto     step  = [&](int to) { history.Remember(value); value = to; };

        Check(!history.CanUndo() && !history.CanRedo(), "nothing to undo or redo to begin with");
        Check(!history.Undo(value).has_value() && !history.Redo(value).has_value(), "and asking gives nothing");

        step(1);
        step(2);
        step(3);
        Check(history.UndoSteps() == 3 && history.CanUndo(), "three steps taken");

        value = history.Undo(value).value();
        Check(value == 2 && history.CanRedo(), "undo: back to 2, redo is open");
        value = history.Undo(value).value();
        value = history.Undo(value).value();
        Check(value == 0 && !history.CanUndo(), "undo twice more: back at the start, nothing left to undo");
        Check(history.RedoSteps() == 3, "three steps to redo");

        value = history.Redo(value).value();
        Check(value == 1, "redo: forward to 1");
        value = history.Redo(value).value();
        value = history.Redo(value).value();
        Check(value == 3 && !history.CanRedo() && history.UndoSteps() == 3, "and to 3, the last step, which can be undone again");
    }

    void TestNewStepEndsRedo()
    {
        std::printf("a new step ends the redoing\n");

        UndoStack<std::string> history;
        std::string            text = "a";
        history.Remember(text);
        text = "b";
        history.Remember(text);
        text = "c";

        text = history.Undo(text).value();
        Check(text == "b" && history.CanRedo(), "undone to b");

        history.Remember(text);
        text = "d";
        Check(!history.CanRedo(), "a different step after it: c cannot be redone");
        text = history.Undo(text).value();
        text = history.Undo(text).value();
        Check(text == "a", "the way back is d, b, a");
    }

    void TestLimit()
    {
        std::printf("the oldest steps go first\n");

        UndoStack<int> history(3);
        for (int i = 0; i < 10; ++i)
            history.Remember(i);
        Check(history.UndoSteps() == 3, "three kept of ten");

        int value = 10;
        value     = history.Undo(value).value();
        value     = history.Undo(value).value();
        value     = history.Undo(value).value();
        Check(value == 7 && !history.CanUndo(), "the last three: back to 7, the earlier ones gone");

        history.Clear();
        Check(!history.CanUndo() && !history.CanRedo(), "cleared");
    }
}

int main()
{
    ConfigureCrtReporting();

    TestSteps();
    TestNewStepEndsRedo();
    TestLimit();

    return TestResult();
}

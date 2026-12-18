// SPDX-License-Identifier: GPL-3.0-or-later
//
// UndoStack - steps back and forth through states of anything copyable, one step for each thing a user did:
// the layer colours' painting, fills and copies. A step is remembered as the state it left; undoing hands that
// state back and keeps the one it replaced for redoing. A new step ends the redoing, as everywhere.
//
// Pure: no device, no window.

#pragma once

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace nazg
{
    template <typename State>
    class UndoStack
    {
    public:
        // At most `limit` steps are kept; the oldest go first.
        explicit UndoStack(size_t limit = 100) : m_Limit(limit) {}

        // A step was taken, and `before` is how things stood: it can be undone, and nothing is left to redo.
        void Remember(State before)
        {
            m_Undo.push_back(std::move(before));
            if (m_Undo.size() > m_Limit)
                m_Undo.erase(m_Undo.begin());
            m_Redo.clear();
        }

        [[nodiscard]] bool   CanUndo() const noexcept { return !m_Undo.empty(); }
        [[nodiscard]] bool   CanRedo() const noexcept { return !m_Redo.empty(); }
        [[nodiscard]] size_t UndoSteps() const noexcept { return m_Undo.size(); }
        [[nodiscard]] size_t RedoSteps() const noexcept { return m_Redo.size(); }

        // The state before the last step, or nothing; `current` is kept for Redo().
        [[nodiscard]] std::optional<State> Undo(State current)
        {
            if (m_Undo.empty())
                return std::nullopt;
            State previous = std::move(m_Undo.back());
            m_Undo.pop_back();
            m_Redo.push_back(std::move(current));
            return previous;
        }

        // The state the last undone step led to, or nothing; `current` is kept for Undo().
        [[nodiscard]] std::optional<State> Redo(State current)
        {
            if (m_Redo.empty())
                return std::nullopt;
            State next = std::move(m_Redo.back());
            m_Redo.pop_back();
            m_Undo.push_back(std::move(current));
            return next;
        }

        void Clear() noexcept
        {
            m_Undo.clear();
            m_Redo.clear();
        }

    private:
        size_t             m_Limit;
        std::vector<State> m_Undo;
        std::vector<State> m_Redo;
    };
}

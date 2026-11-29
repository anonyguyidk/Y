// SPDX-FileCopyrightText: Copyright 2026 Jadyx Project
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cassert>
#include "jadyx/storage/folder_browser.h"

int main() {
    using namespace Jadyx;
    using Input = FolderBrowserInput;
    using Effect = FolderBrowserEffect;
    FolderBrowserView view;
    view.open = view.roots = true;
    view.entries = {{L"One", {}}, {L"Two", {}}, {L"Three", {}}, {L"Four", {}},
                    {L"Five", {}}, {L"Six", {}}, {L"Seven", {}}};

    // A root cannot be selected as game/content input, but a new grant remains reachable.
    assert(FolderBrowser::Handle(view, Input::Choose) == Effect::None);
    assert(FolderBrowser::Activate(view, FolderBrowser::ButtonRow(view, FolderBrowser::SelectButton)) == Effect::None);
    assert(FolderBrowser::Activate(view, FolderBrowser::ButtonRow(view, FolderBrowser::AuthorizeButton)) == Effect::Authorize);
    assert(FolderBrowser::Activate(view, 0) == Effect::Refresh);

    // Focus wraps across the complete model and its viewport always contains the focus.
    for (std::size_t i = 0; i < 100; ++i) {
        FolderBrowser::Handle(view, i % 2 ? Input::Up : Input::Down);
        const auto count = FolderBrowser::RowCount(view);
        const auto first = FolderBrowser::FirstRow(view);
        assert(view.selected < count && first <= view.selected);
        assert(view.selected - first < FolderBrowser::VisibleRows);
        assert(first <= (count > FolderBrowser::VisibleRows ? count - FolderBrowser::VisibleRows : 0));
    }
    view.selected = 0;
    FolderBrowser::Handle(view, Input::Up);
    assert(view.selected == FolderBrowser::RowCount(view) - 1);
    assert(FolderBrowser::Handle(view, Input::Confirm) == Effect::Close);

    // Leaving the roots removes authorization but retains parent/select/cancel.
    view.roots = false;
    view.can_choose = true;
    view.selected = 1;
    assert(FolderBrowser::Activate(view, 0) == Effect::Parent);
    assert(FolderBrowser::Activate(view, 1) == Effect::Open);
    assert(FolderBrowser::Activate(view, FolderBrowser::ButtonRow(view, FolderBrowser::SelectButton)) == Effect::Choose);
    assert(FolderBrowser::Handle(view, Input::Choose) == Effect::Choose);
    assert(FolderBrowser::Handle(view, Input::Back) == Effect::Parent);

    // Only cancel is accepted while storage is busy; an old result is rejected by generation.
    view.loading = true;
    const auto selected = view.selected;
    assert(FolderBrowser::Handle(view, Input::Down) == Effect::None && view.selected == selected);
    assert(FolderBrowser::Handle(view, Input::Confirm) == Effect::None);
    assert(FolderBrowser::Handle(view, Input::Back) == Effect::Close);
    assert(FolderBrowser::Activate(view, FolderBrowser::ButtonRow(view, FolderBrowser::CancelButton)) == Effect::Close);
    assert(FolderBrowser::Activate(view, 1000) == Effect::None);
    view.loading = false;
    view.open = false;
    assert(FolderBrowser::Handle(view, Input::Confirm) == Effect::None);
}

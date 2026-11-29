// SPDX-FileCopyrightText: Copyright 2026 Jadyx Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The in-app folder picker's platform-independent focus model. StorageFolder objects and all
// blocking enumeration live in uwp_folder_browser.cpp; this small state is also what the
// portable frontend gate exercises. Row zero is Parent (or Refresh locations at the roots),
// followed by the folders, authorization at the roots, and the Select/Cancel buttons.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Jadyx {

enum class FolderBrowserPurpose : std::uint8_t { Games, Keys, Firmware, Content, Mods };
enum class FolderBrowserInput : std::uint8_t { Up, Down, Confirm, Back, Refresh, Choose };
enum class FolderBrowserEffect : std::uint8_t { None, Open, Parent, Roots, Choose, Close, Refresh, Authorize };

struct FolderBrowserEntry {
    std::wstring name;
    std::wstring detail;
};

struct FolderBrowserView {
    bool open{};
    bool loading{};
    bool roots{true};
    bool can_choose{};
    std::uint64_t generation{};
    std::size_t selected{};
    FolderBrowserPurpose purpose{};
    std::wstring location;
    std::wstring notice;
    std::vector<FolderBrowserEntry> entries;
};

namespace FolderBrowser {
inline constexpr std::size_t VisibleRows = 6;
inline constexpr std::size_t AuthorizeButton = 1;
inline constexpr std::size_t SelectButton = 2;
inline constexpr std::size_t CancelButton = 3;

inline std::size_t ButtonRow(const FolderBrowserView& view, std::size_t button) {
    return view.entries.size() + (view.roots ? button : button - 1);
}

inline std::size_t RowCount(const FolderBrowserView& view) {
    return view.entries.size() + (view.roots ? 4 : 3);
}

inline std::size_t FirstRow(const FolderBrowserView& view) {
    // Keep both bottom buttons reachable, including when the selected folder is the last row.
    const auto count = RowCount(view);
    const auto last = view.selected >= count ? 0 : view.selected;
    return last < VisibleRows ? 0 : std::min(last - VisibleRows + 1, count - VisibleRows);
}

inline FolderBrowserEffect Activate(FolderBrowserView& view, std::size_t row) {
    if (row >= RowCount(view)) return FolderBrowserEffect::None;
    // Pointer users get the same escape as B while a removable device is slow.
    if (row == ButtonRow(view, CancelButton)) return FolderBrowserEffect::Close;
    if (view.loading) return FolderBrowserEffect::None;
    view.selected = row;
    if (row == 0) return view.roots ? FolderBrowserEffect::Refresh : FolderBrowserEffect::Parent;
    if (row <= view.entries.size()) return FolderBrowserEffect::Open;
    if (view.roots && row == ButtonRow(view, AuthorizeButton)) return FolderBrowserEffect::Authorize;
    if (row == ButtonRow(view, SelectButton))
        return view.can_choose ? FolderBrowserEffect::Choose : FolderBrowserEffect::None;
    return FolderBrowserEffect::Close;
}

inline FolderBrowserEffect Handle(FolderBrowserView& view, FolderBrowserInput input) {
    if (!view.open) return FolderBrowserEffect::None;
    // B remains a safe escape while a WinRT request is running. It invalidates its result;
    // uwp_folder_browser.cpp finishes the request on its worker, never by blocking the UI.
    if (input == FolderBrowserInput::Back) {
        if (view.loading || view.roots) return FolderBrowserEffect::Close;
        return FolderBrowserEffect::Parent;
    }
    if (view.loading) return FolderBrowserEffect::None;
    const auto count = RowCount(view);
    if (input == FolderBrowserInput::Up || input == FolderBrowserInput::Down) {
        view.selected = (view.selected + (input == FolderBrowserInput::Up ? count - 1 : 1)) % count;
        return FolderBrowserEffect::None;
    }
    if (input == FolderBrowserInput::Refresh) return FolderBrowserEffect::Refresh;
    if (input == FolderBrowserInput::Choose)
        return view.can_choose ? FolderBrowserEffect::Choose : FolderBrowserEffect::None;
    if (input == FolderBrowserInput::Confirm) return Activate(view, view.selected);
    return FolderBrowserEffect::None;
}
} // namespace FolderBrowser
} // namespace Jadyx

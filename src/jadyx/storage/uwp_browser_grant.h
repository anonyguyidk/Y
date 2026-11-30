// SPDX-FileCopyrightText: Copyright 2026 Jadyx Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stop_token>
#include <string>
#include <winrt/Windows.Storage.h>

namespace Jadyx {

struct BrowserFolderRestore {
    winrt::Windows::Storage::StorageFolder folder{nullptr};
    // True when this candidate came from the dedicated browser token (including migration).
    bool dedicated{};
    // The saved path remains meaningful even while its device is disconnected.
    std::wstring path;
    // Restore/listing errors and a best-effort persistence warning, respectively.
    std::wstring error;
    std::wstring notice;
};

// WinRT calls and legacy-source resolution run on the caller's storage MTA worker.
BrowserFolderRestore RestoreBrowserFolder(std::stop_token stop);
void RememberBrowserFolder(const winrt::Windows::Storage::StorageFolder& folder);
void RemoveBrowserFolder() noexcept;
} // namespace Jadyx

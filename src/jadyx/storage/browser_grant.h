// SPDX-FileCopyrightText: Copyright 2026 Jadyx Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Platform-independent policy for the in-app browser's one saved folder. This token is not a
// library source: game/content identities continue to use storage_path.h and are never removed
// when browser authorization is stale. Keep the failure policy here testable without WinRT.

#include <cstdint>

namespace Jadyx::BrowserGrant {
inline constexpr wchar_t Token[] = L"jadyx-browser-development-files";
inline constexpr wchar_t InitialLocation[] = L"D:\\DevelopmentFiles";

// These errors show that the saved item or its authorization is no longer usable. In particular,
// do not turn path, drive, device, readiness, or generic I/O failures into grant removal: all of
// those can describe a disconnected/remountable USB device. Unknown errors are preserved too.
constexpr bool InvalidGrantError(std::uint32_t error) {
    switch (error) {
    case 0x80070005: // HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)
    case 0x80070002: // HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND): selected folder was deleted.
    case 0x80070057: // E_INVALIDARG: Future Access List token/item is invalid.
    case 0x8007007b: // HRESULT_FROM_WIN32(ERROR_INVALID_NAME)
    case 0x8007010b: // HRESULT_FROM_WIN32(ERROR_DIRECTORY): the saved item is not a folder.
        return true;
    default:
        return false;
    }
}

struct RestoreDecision {
    bool remove_grant;
    bool try_direct_path;
};

// Restore is always attempted before a direct-path fallback. A temporarily unavailable saved
// location stays saved and suppresses the direct probe, which could otherwise open a different
// volume now assigned the old drive letter. A stale grant is discarded before trying fallbacks.
constexpr RestoreDecision DecideRestore(bool contains_grant, std::uint32_t restore_error = 0) {
    if (!contains_grant) return {.remove_grant = false, .try_direct_path = true};
    if (!restore_error) return {.remove_grant = false, .try_direct_path = false};
    if (InvalidGrantError(restore_error))
        return {.remove_grant = true, .try_direct_path = true};
    return {.remove_grant = false, .try_direct_path = false};
}
} // namespace Jadyx::BrowserGrant

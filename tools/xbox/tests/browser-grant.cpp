// SPDX-FileCopyrightText: Copyright 2026 Jadyx Project
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cassert>
#include <string_view>
#include "jadyx/storage/browser_grant.h"
#include "jadyx/storage/storage_path.h"

int main() {
    using namespace Jadyx;
    constexpr std::uint32_t AccessDenied = 0x80070005;
    constexpr std::uint32_t FileNotFound = 0x80070002;
    constexpr std::uint32_t PathNotFound = 0x80070003;
    constexpr std::uint32_t InvalidDrive = 0x8007000f;
    constexpr std::uint32_t NotReady = 0x80070015;
    constexpr std::uint32_t BadUnit = 0x80070014;
    constexpr std::uint32_t InvalidName = 0x8007007b;
    constexpr std::uint32_t InvalidArgument = 0x80070057;
    constexpr std::uint32_t DeviceNotConnected = 0x8007048f;
    constexpr std::uint32_t DeviceIo = 0x8007045d;
    constexpr std::uint32_t NotAFolder = 0x8007010b;

    // Browser persistence never becomes a library identity or consumes a source slot.
    assert(!IsGameToken("jadyx-browser-development-files"));
    assert(!IsSourceToken("jadyx-browser-development-files"));
    static_assert(std::wstring_view{BrowserGrant::Token} == L"jadyx-browser-development-files");

    // First run: no saved grant, so the direct path is a best-effort fallback.
    auto decision = BrowserGrant::DecideRestore(false);
    assert(!decision.remove_grant && decision.try_direct_path);

    // Subsequent launch: restore success opens the saved item, never the direct path.
    decision = BrowserGrant::DecideRestore(true);
    assert(!decision.remove_grant && !decision.try_direct_path);

    // Invalid/revoked/deleted saved items are removed and fall back to migration/direct access.
    for (const auto error : {AccessDenied, FileNotFound, InvalidArgument, InvalidName, NotAFolder}) {
        assert(BrowserGrant::InvalidGrantError(error));
        decision = BrowserGrant::DecideRestore(true, error);
        assert(decision.remove_grant && decision.try_direct_path);
    }

    // A disconnected or not-ready device retains its grant and does not probe a reused drive letter.
    for (const auto error : {PathNotFound, InvalidDrive, NotReady, BadUnit,
                             DeviceNotConnected, DeviceIo, 0x8007001fu, 0x80004005u}) {
        assert(!BrowserGrant::InvalidGrantError(error));
        decision = BrowserGrant::DecideRestore(true, error);
        assert(!decision.remove_grant && !decision.try_direct_path);
    }
}

// SPDX-FileCopyrightText: Copyright 2026 Jadyx Project
// SPDX-License-Identifier: GPL-3.0-or-later
#include "jadyx/storage/uwp_browser_grant.h"

#include <algorithm>
#include <cwctype>
#include <utility>
#include <winerror.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.AccessCache.h>
#include "jadyx/i18n/localization.h"
#include "jadyx/storage/browser_grant.h"
#include "jadyx/storage/storage_path.h"
#include "jadyx/storage/uwp_rom_storage.h"

namespace Jadyx {
namespace {
using winrt::Windows::Storage::StorageFolder;
using winrt::Windows::Storage::AccessCache::StorageApplicationPermissions;

std::wstring FolderPath(const StorageFolder& folder) {
    const auto path = folder.Path();
    return path.empty() ? std::wstring{folder.Name()} : std::wstring{path};
}

std::wstring Lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return value;
}

StorageFolder ResolveSource(std::string_view identity) {
    const auto source = ParseStoragePath(identity);
    if (!source) return nullptr;
    auto list = StorageApplicationPermissions::FutureAccessList();
    auto folder = list.GetFolderAsync(winrt::to_hstring(source->token)).get();
    auto relative = std::string_view{source->relative};
    while (!relative.empty()) {
        const auto slash = relative.find('/');
        folder = folder.GetFolderAsync(winrt::to_hstring(relative.substr(0, slash))).get();
        if (slash == std::string_view::npos) break;
        relative.remove_prefix(slash + 1);
    }
    return folder;
}

std::wstring SavedPath(const winrt::Windows::Storage::AccessCache::StorageItemAccessList& list) {
    for (const auto& entry : list.Entries()) {
        if (entry.Token == BrowserGrant::Token && !entry.Metadata.empty())
            return std::wstring{entry.Metadata};
    }
    // No saved grant: default to the app's LocalState\\Eden folder
    const auto localFolderPath = winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path();
    return std::wstring{localFolderPath} + L"\\" + BrowserGrant::InitialLocation;
}

std::wstring ErrorMessage(const winrt::hresult_error& error) {
    return std::wstring{error.message()};
}

std::wstring PersistenceWarning(const winrt::hresult_error& error) {
    return I18n::Format(I18n::Text::FolderAuthFailed, {error.message()});
}
} // namespace

void RememberBrowserFolder(const StorageFolder& folder) {
    if (!folder) winrt::throw_hresult(E_INVALIDARG);
    // AddOrReplace intentionally reuses one identity; it never consumes a game/content source slot.
    StorageApplicationPermissions::FutureAccessList().AddOrReplace(
        BrowserGrant::Token, folder, FolderPath(folder));
}

void RemoveBrowserFolder() noexcept {
    try {
        auto list = StorageApplicationPermissions::FutureAccessList();
        if (list.ContainsItem(BrowserGrant::Token)) list.Remove(BrowserGrant::Token);
    } catch (...) {
        // Failure to remove must not turn a storage fallback into an application failure.
    }
}

BrowserFolderRestore RestoreBrowserFolder(std::stop_token stop) {
    BrowserFolderRestore result{.path = BrowserGrant::InitialLocation};
    auto list = StorageApplicationPermissions::FutureAccessList();
    const bool contains = list.ContainsItem(BrowserGrant::Token);
    if (contains) {
        result.path = SavedPath(list);
        try {
            result.folder = list.GetFolderAsync(BrowserGrant::Token).get();
            result.dedicated = true;
            return result;
        } catch (const winrt::hresult_error& error) {
            const auto decision = BrowserGrant::DecideRestore(
                true, static_cast<std::uint32_t>(error.code().value));
            if (!decision.try_direct_path) {
                result.dedicated = true;
                result.error = ErrorMessage(error);
                return result;
            }
            if (decision.remove_grant) RemoveBrowserFolder();
        }
    }

    // One-time migration for builds that saved D:\DevelopmentFiles only as a library source.
    // Source tokens remain untouched, including temporarily disconnected sources.
    for (const auto& source : ContentFolderSources()) {
        if (stop.stop_requested()) return result;
        try {
            auto granted = ResolveSource(source.path);
            if (!granted || Lower(FolderPath(granted)) != Lower(BrowserGrant::InitialLocation)) continue;
            result.folder = std::move(granted);
            result.path = FolderPath(result.folder);
            try {
                RememberBrowserFolder(result.folder);
                result.dedicated = true;
            } catch (const winrt::hresult_error& error) {
                result.notice = PersistenceWarning(error);
            }
            return result;
        } catch (...) {
            // An unavailable library source must not hide another matching source or the fallback.
        }
    }
    if (stop.stop_requested()) return result;

    // Best effort only. A picker/Future Access List grant, not broad filesystem access, is the
    // supported Xbox path. removableStorage additionally covers declared types on USB devices.
    try {
        result.folder = StorageFolder::GetFolderFromPathAsync(BrowserGrant::InitialLocation).get();
        result.path = FolderPath(result.folder);
    } catch (const winrt::hresult_error& error) {
        result.error = ErrorMessage(error);
    } catch (const std::exception&) {
        result.error = I18n::Tr(I18n::Text::FolderBrowserAccessDenied);
    }
    return result;
}
} // namespace Jadyx

// SPDX-FileCopyrightText: Copyright 2026 Jadyx Project
// SPDX-License-Identifier: GPL-3.0-or-later
#include "jadyx/storage/uwp_folder_browser.h"

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <utility>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.AccessCache.h>
#include <winrt/Windows.Storage.Search.h>
#include "jadyx/i18n/localization.h"
#include "jadyx/storage/browser_grant.h"
#include "jadyx/storage/storage_path.h"
#include "jadyx/storage/uwp_browser_grant.h"
#include "jadyx/storage/uwp_rom_storage.h"

namespace Jadyx {
using winrt::Windows::Storage::StorageFolder;

namespace {
using namespace std::chrono_literals;
using I18n::Tr;
using T = I18n::Text;
constexpr unsigned PageSize = 64;
constexpr unsigned MaxEntries = 10000;

struct Apartment {
    Apartment() { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
    ~Apartment() { winrt::uninit_apartment(); }
};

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
    auto list = winrt::Windows::Storage::AccessCache::StorageApplicationPermissions::FutureAccessList();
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

void AddRoot(std::vector<UwpFolderBrowser::Entry>& roots, std::vector<std::wstring>& identities,
             const StorageFolder& folder, std::wstring name = {}) {
    if (!folder) return;
    const auto path = FolderPath(folder);
    const auto key = Lower(path);
    if (std::find(identities.begin(), identities.end(), key) != identities.end()) return;
    identities.push_back(key);
    roots.push_back({name.empty() ? std::wstring{folder.Name()} : std::move(name), path, folder});
}

std::vector<UwpFolderBrowser::Entry> Roots(std::stop_token stop) {
    std::vector<UwpFolderBrowser::Entry> result;
    std::vector<std::wstring> identities;
    // The app container's own storage is always a valid fallback; no broad filesystem claim.
    try {
        AddRoot(result, identities, winrt::Windows::Storage::ApplicationData::Current().LocalFolder(),
                std::wstring{Tr(T::FolderBrowserInternal)});
    } catch (...) {}
    try {
        auto removable = winrt::Windows::Storage::KnownFolders::RemovableDevices();
        for (unsigned start = 0; start < 64 && !stop.stop_requested(); start += PageSize) {
            const auto folders = removable.GetFoldersAsync(winrt::Windows::Storage::Search::CommonFolderQuery::DefaultQuery,
                                                           start, PageSize).get();
            for (const auto& folder : folders) AddRoot(result, identities, folder);
            if (folders.Size() < PageSize) break;
        }
    } catch (...) {
        // An unavailable USB class must not hide local storage or already authorized folders.
    }
    // Previously granted identities remain useful even while their drive is disconnected.
    for (const auto& source : ContentFolderSources()) {
        if (stop.stop_requested()) break;
        try {
            auto folder = ResolveSource(source.path);
            AddRoot(result, identities, folder, source.name);
        } catch (...) {
            // Keep disconnected grants visible instead of silently forgetting their identity.
            result.push_back({source.name, std::wstring{Tr(T::FolderBrowserUnavailable)}, nullptr});
        }
    }
    return result;
}

std::vector<UwpFolderBrowser::Entry> List(StorageFolder folder, std::stop_token stop) {
    std::vector<UwpFolderBrowser::Entry> result;
    for (unsigned start = 0; start < MaxEntries && !stop.stop_requested(); start += PageSize) {
        const auto folders = folder.GetFoldersAsync(winrt::Windows::Storage::Search::CommonFolderQuery::DefaultQuery,
                                                    start, PageSize).get();
        for (const auto& child : folders) {
            if (stop.stop_requested()) break;
            // The same separator/traversal restrictions as persisted source paths. A name that
            // cannot become a logical child is never offered to the game/content scanners.
            if (!ValidStorageRelative(winrt::to_string(child.Name()))) continue;
            result.push_back({std::wstring{child.Name()}, FolderPath(child), child});
            if (result.size() == MaxEntries) break;
        }
        if (folders.Size() < PageSize || result.size() == MaxEntries) break;
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return Lower(a.name) < Lower(b.name);
    });
    return result;
}

std::wstring ErrorMessage(const winrt::hresult_error& error) {
    return std::wstring{error.message()};
}
} // namespace

UwpFolderBrowser::~UwpFolderBrowser() {
    worker.request_stop();
    if (worker.joinable()) worker.join();
}

void UwpFolderBrowser::Open(FolderBrowserPurpose purpose) {
    ++generation;
    deferred.reset();
    selected_folder.reset();
    selection_notice.clear();
    current = nullptr;
    entries.clear();
    view = {.open = true, .loading = true, .roots = true, .can_choose = false,
            .generation = generation, .purpose = purpose,
            .location = std::wstring{Tr(T::FolderBrowserLocations)}};
    if (Busy()) worker.request_stop(); // Poll starts the new initial request once this one ends.
    else Start(Operation::Initial);
}

void UwpFolderBrowser::Resume(FolderBrowserPurpose purpose, StorageFolder folder, std::wstring notice) {
    ++generation;
    selected_folder.reset();
    selection_notice.clear();
    current = nullptr;
    entries.clear();
    view = {.open = true, .loading = true, .roots = !folder, .can_choose = false,
            .generation = generation, .purpose = purpose,
            .location = std::wstring{Tr(T::FolderBrowserLocations)}};
    if (Busy()) {
        deferred = Deferred{std::move(folder), std::move(notice)};
        worker.request_stop();
    } else {
        const auto operation = folder ? Operation::List : Operation::Roots;
        Start(operation, std::move(folder), std::move(notice));
    }
}

void UwpFolderBrowser::Close() {
    ++generation;
    deferred.reset();
    selection_notice.clear();
    view.open = false;
    view.loading = false;
    current = nullptr;
    entries.clear();
    selected_folder.reset();
    if (Busy()) worker.request_stop();
}

void UwpFolderBrowser::Start(Operation operation, StorageFolder folder, std::wstring notice) {
    if (Busy() || !view.open) return;
    ++generation;
    view.generation = generation;
    view.loading = true;
    view.notice = notice;
    const auto ticket = generation;
    std::packaged_task<Result(std::stop_token)> task{
        [operation, folder = std::move(folder), ticket, notice = std::move(notice)](std::stop_token stop) mutable {
            Apartment apartment;
            Result result{.generation = ticket, .notice = std::move(notice)};
            try {
                if (operation == Operation::Choose) {
                    if (!stop.stop_requested()) {
                        try {
                            RememberBrowserFolder(folder);
                        } catch (const winrt::hresult_error& error) {
                            result.notice = I18n::Format(T::FolderGrantSaveFailed, {error.message()});
                        } catch (const std::exception&) {
                            result.notice = I18n::Format(T::FolderGrantSaveFailed,
                                                         {Tr(T::FolderBrowserAccessDenied)});
                        }
                        result.selection = std::move(folder);
                    }
                    return result;
                }
                if (operation == Operation::Initial) {
                    auto restored = RestoreBrowserFolder(stop);
                    if (restored.folder && !stop.stop_requested()) {
                        try {
                            result.entries = List(restored.folder, stop);
                            result.location = FolderPath(restored.folder);
                            result.current = std::move(restored.folder);
                            result.notice = std::move(restored.notice);
                            return result;
                        } catch (const winrt::hresult_error& error) {
                            if (restored.dedicated &&
                                BrowserGrant::InvalidGrantError(static_cast<std::uint32_t>(error.code().value)))
                                RemoveBrowserFolder();
                            restored.error = ErrorMessage(error);
                        } catch (const std::exception&) {
                            restored.error = Tr(T::FolderBrowserAccessDenied);
                        }
                    }
                    result.roots = true;
                    result.location = Tr(T::FolderBrowserLocations);
                    result.notice = I18n::Format(
                        T::FolderBrowserStartUnavailable,
                        {restored.path, restored.error.empty() ? Tr(T::FolderBrowserAccessDenied) : restored.error});
                    if (!restored.notice.empty()) {
                        result.notice += L" ";
                        result.notice += restored.notice;
                    }
                    result.entries = Roots(stop);
                    return result;
                }
                if (operation == Operation::Roots || (operation == Operation::Refresh && !folder)) {
                    result.roots = true;
                    result.location = Tr(T::FolderBrowserLocations);
                    result.entries = Roots(stop);
                    return result;
                }
                if (operation == Operation::Parent) {
                    auto parent = folder.GetParentAsync().get();
                    if (!parent) {
                        result.roots = true;
                        result.location = Tr(T::FolderBrowserLocations);
                        result.entries = Roots(stop);
                        return result;
                    }
                    folder = parent;
                }
                result.entries = List(folder, stop);
                result.current = folder;
                result.location = FolderPath(folder);
            } catch (const winrt::hresult_error& error) {
                result.notice = ErrorMessage(error);
            } catch (const std::exception&) {
                result.notice = Tr(T::FolderBrowserAccessDenied);
            }
            return result;
        }};
    pending = task.get_future();
    worker = std::jthread(std::move(task));
}

bool UwpFolderBrowser::Poll() {
    if (!Busy() || pending.wait_for(0s) != std::future_status::ready) return false;
    Result result;
    try { result = pending.get(); }
    catch (...) { result.generation = generation; result.notice = Tr(T::FolderBrowserAccessDenied); }
    if (worker.joinable()) worker.join(); // Ready only: no storage wait on the UI thread.
    pending = {};
    if (result.generation != generation) {
        // Close/reopen while a device was slow: the stale result cannot close the new browser.
        if (view.open && view.loading) {
            if (deferred) {
                auto resume = std::exchange(deferred, std::nullopt);
                const auto operation = resume->folder ? Operation::List : Operation::Roots;
                Start(operation, std::move(resume->folder), std::move(resume->notice));
            } else {
                Start(Operation::Initial);
            }
        }
        return true;
    }
    if (result.selection) {
        selected_folder = std::move(result.selection);
        selection_notice = std::move(result.notice);
        view.open = view.loading = false;
        current = nullptr;
        entries.clear();
        return true;
    }
    if (!view.open) return true;
    view.loading = false;
    if (!result.notice.empty() && result.entries.empty() && !result.current && !result.roots) {
        // A failed child/parent/refresh retains the last usable listing and displays the fault.
        view.notice = std::move(result.notice);
        return true;
    }
    entries = std::move(result.entries);
    current = std::move(result.current);
    view.roots = result.roots;
    view.can_choose = current != nullptr;
    view.location = std::move(result.location);
    view.notice = std::move(result.notice);
    view.entries.clear();
    view.entries.reserve(entries.size());
    for (const auto& entry : entries) view.entries.push_back({entry.name, entry.detail});
    view.selected = 0;
    return true;
}

void UwpFolderBrowser::Apply(FolderBrowserEffect effect) {
    switch (effect) {
    case FolderBrowserEffect::Open:
        if (view.selected > 0 && view.selected <= entries.size()) {
            const auto& entry = entries[view.selected - 1];
            if (entry.folder) Start(Operation::List, entry.folder);
            else view.notice = Tr(T::FolderBrowserUnavailable);
        }
        break;
    case FolderBrowserEffect::Parent:
        if (current) Start(Operation::Parent, current);
        else Start(Operation::Roots);
        break;
    case FolderBrowserEffect::Roots: Start(Operation::Roots); break;
    case FolderBrowserEffect::Refresh: Start(Operation::Refresh, current); break;
    case FolderBrowserEffect::Choose:
        if (current) Start(Operation::Choose, current);
        break;
    case FolderBrowserEffect::Close: Close(); break;
    case FolderBrowserEffect::Authorize:
        authorization_requested = true;
        Close();
        break;
    case FolderBrowserEffect::None: break;
    }
}

void UwpFolderBrowser::Handle(FolderBrowserInput input) { Apply(FolderBrowser::Handle(view, input)); }
void UwpFolderBrowser::Pointer(std::size_t row) { Apply(FolderBrowser::Activate(view, row)); }

std::optional<StorageFolder> UwpFolderBrowser::TakeSelection() {
    auto result = std::exchange(selected_folder, std::nullopt);
    if (result) view.open = false;
    return result;
}

std::wstring UwpFolderBrowser::TakeSelectionNotice() { return std::exchange(selection_notice, std::wstring{}); }

bool UwpFolderBrowser::TakeAuthorizationRequest() { return std::exchange(authorization_requested, false); }
} // namespace Jadyx

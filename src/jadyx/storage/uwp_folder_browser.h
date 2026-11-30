// SPDX-FileCopyrightText: Copyright 2026 Jadyx Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include <winrt/Windows.Storage.h>
#include "jadyx/storage/folder_browser.h"

namespace Jadyx {

// One cancellable storage job at a time. Results are tagged with a generation: closing and
// reopening while a removable drive is slow cannot install an old listing or choose an old
// folder. The public methods and View() are UI-thread only; workers never touch the view.
class UwpFolderBrowser {
public:
    struct Entry {
        std::wstring name;
        std::wstring detail;
        winrt::Windows::Storage::StorageFolder folder{nullptr};
    };

    UwpFolderBrowser() = default;
    ~UwpFolderBrowser();
    UwpFolderBrowser(const UwpFolderBrowser&) = delete;
    UwpFolderBrowser& operator=(const UwpFolderBrowser&) = delete;

    void Open(FolderBrowserPurpose purpose);
    // Return from the system picker without starting the import/scan until the user confirms.
    // A null folder opens locations; a notice remains visible in the resumed browser.
    void Resume(FolderBrowserPurpose purpose,
                winrt::Windows::Storage::StorageFolder folder = nullptr,
                std::wstring notice = {});
    void Close();
    bool Poll();
    void Handle(FolderBrowserInput input);
    void Pointer(std::size_t row);

    [[nodiscard]] bool Visible() const { return view.open; }
    [[nodiscard]] bool Busy() const { return pending.valid(); }
    [[nodiscard]] bool Active() const { return Visible() || Busy(); }
    [[nodiscard]] const FolderBrowserView& View() const { return view; }
    std::optional<winrt::Windows::Storage::StorageFolder> TakeSelection();
    std::wstring TakeSelectionNotice();
    bool TakeAuthorizationRequest();

private:
    struct Result {
        std::uint64_t generation{};
        bool roots{};
        std::wstring location;
        std::wstring notice;
        std::vector<Entry> entries;
        winrt::Windows::Storage::StorageFolder current{nullptr};
        std::optional<winrt::Windows::Storage::StorageFolder> selection;
    };
    enum class Operation { Initial, Roots, List, Parent, Refresh, Choose };

    void Start(Operation operation, winrt::Windows::Storage::StorageFolder folder = nullptr,
               std::wstring notice = {});
    void Apply(FolderBrowserEffect effect);

    struct Deferred {
        winrt::Windows::Storage::StorageFolder folder{nullptr};
        std::wstring notice;
    };

    FolderBrowserView view;
    std::vector<Entry> entries;
    winrt::Windows::Storage::StorageFolder current{nullptr};
    std::optional<winrt::Windows::Storage::StorageFolder> selected_folder;
    std::wstring selection_notice;
    std::optional<Deferred> deferred;
    std::future<Result> pending;
    std::jthread worker;
    std::uint64_t generation{};
    bool authorization_requested{};
};
} // namespace Jadyx

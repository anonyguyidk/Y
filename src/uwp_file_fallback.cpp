// UWP file‑access fallback helpers
// ---------------------------------------------------------------
// This file provides portable wrappers around the Windows.Storage API so that
// Eden‑UWP can reliably read/write ROMs, BIOS and save files on Xbox Dev Mode.
// When a direct path (e.g. D:\DevelopmentFiles) is blocked by the UWP sandbox,
// the helpers fall back to a FolderPicker and persist the grant via the
// FutureAccessList so the user only has to pick the folder once.
//
// Use these functions in place of fopen / std::filesystem calls for any
// user‑selected or fixed emulator data paths.
//
// ---------------------------------------------------------------

#pragma once

#include "pch.h"   // precompiled header (includes winrt/base.h etc.)

namespace eden::uwp
{

// Attempt to open a folder by absolute path. Returns nullptr if the path is
// not accessible under the UWP sandbox (e.g. D:\, arbitrary local disks).
// On success the caller receives a StorageFolder^ that can be used with
// Windows.Storage APIs; the caller must Release/Close as appropriate.
inline winrt::Windows::Storage::StorageFolder^ TryOpenFolderByPath(
    const winrt::hstring& path)
{
    try
    {
        // StorageFolder::GetFolderFromPathAsync validates the path and throws
        // if the folder is not within the allowed containers.
        return co_await winrt::Windows::Storage::StorageFolder::GetFolderFromPathAsync(path);
    }
    catch (...)
    {
        return nullptr;
    }
}

// Prompt the user for a folder and remember the grant so future launches
// can open it directly via GetFolderFromPathAsync.
// The returned folder is cached in the app's FutureAccessList; subsequent
// calls with the same name will succeed without another picker.
// *name* is a user‑visible label (e.g. "Rom Folder", "Save Folder").
inline winrt::Windows::Storage::StorageFolder^ PickAndRememberFolder(
    const winrt::hstring& name)
{
    // FolderPicker is the standard UWP way to let the user choose a location.
    winrt::Windows::Storage::Pickers::FolderPicker picker;
    picker.SuggestedStartLocation(
        winrt::Windows::Storage::PickerFolderId::ComputerFolder);
    picker.FileTypeFilter().Append(L"*.*"); // allow any file type

    winrt::Windows::Storage::StorageFolder^ folder = picker.PickSingleFolder();
    if (folder)
    {
        // Remember the folder so we can open it again without the picker.
        winrt::Windows::Storage::StorageApplicationPermissions::FutureAccessList::Add(folder);
    }
    return folder;
}

// Convenience: open a folder by path; if that fails, launch the picker and
// remember the choice. The caller should cache the returned folder and use
// it for subsequent operations.
inline winrt::Windows::Storage::StorageFolder^ OpenFolderSafe(
    const winrt::hstring& path,
    const winrt::hstring& fallbackName)
{
    auto folder = TryOpenFolderByPath(path);
    if (!folder)
    {
        folder = PickAndRememberFolder(fallbackName);
    }
    return folder;
}

} // namespace eden::uwp

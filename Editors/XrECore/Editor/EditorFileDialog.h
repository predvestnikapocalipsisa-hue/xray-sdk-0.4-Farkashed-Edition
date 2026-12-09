#pragma once
#include "../../XrEUI/SDKFileDialog.h"
#include <commdlg.h>

// The file dialog of the SDK for the editors: the folders of the FS as places, the paths in the
// code page of the engine.
namespace EditorFiles
{
    // Makes EFS.GetOpenName / GetSaveName use the dialog of the SDK
    ECORE_API void Install();
    ECORE_API void Uninstall();
    // gamedata, levels, objects, textures... which exist; valid until the next call
    ECORE_API const SDKFiles::Place* Places(int& count);
    // The places are added when the options have none. Paths the engine cannot read
    // (characters outside its code page) are refused with a message.
    ECORE_API bool Pick(SDKFiles::Options options, xr_vector<xr_string>& paths);
    ECORE_API bool PickOne(const SDKFiles::Options& options, xr_string& path);
    // A folder; the answer in UTF-16, empty when cancelled
    ECORE_API std::wstring PickFolder(const wchar_t* title, const wchar_t* start = nullptr, HWND owner = nullptr);
    // Drop-in replacements of GetOpenFileName / GetSaveFileName: the filter, the folder, the title, the
    // name and OFN_ALLOWMULTISELECT are taken from the structure, the answer is written back to it.
    ECORE_API bool Open(OPENFILENAMEA& ofn, bool save = false);
    ECORE_API bool Open(OPENFILENAMEW& ofn, bool save = false);
}

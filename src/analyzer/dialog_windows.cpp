#include "dialog.hpp"
#include <iostream>
#include <string>

namespace fs = std::filesystem;

#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>

fs::path openFileDialog() {
    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool shouldUninit = SUCCEEDED(hrInit);
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE) {
        return {};
    }

    fs::path result;
    IFileOpenDialog* pFileOpen = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));
    if (SUCCEEDED(hr) && pFileOpen) {
        COMDLG_FILTERSPEC fileTypes[] = {
            { L"X4 Save Files (*.xml.gz; *.xml)", L"*.xml.gz;*.xml" },
            { L"All Files (*.*)", L"*.*" }
        };
        pFileOpen->SetFileTypes(2, fileTypes);
        pFileOpen->SetTitle(L"Select X4 Save Game");

        if (SUCCEEDED(pFileOpen->Show(nullptr))) {
            IShellItem* pItem = nullptr;
            if (SUCCEEDED(pFileOpen->GetResult(&pItem)) && pItem) {
                PWSTR pszFilePath = nullptr;
                if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath)) && pszFilePath) {
                    result = fs::path(pszFilePath);
                    CoTaskMemFree(pszFilePath);
                }
                pItem->Release();
            }
        }
        pFileOpen->Release();
    }

    if (shouldUninit) {
        CoUninitialize();
    }
    return result;
}

fs::path openFolderDialog() {
    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool shouldUninit = SUCCEEDED(hrInit);
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE) {
        return {};
    }

    fs::path result;
    IFileOpenDialog* pFolderOpen = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFolderOpen));
    if (SUCCEEDED(hr) && pFolderOpen) {
        DWORD dwOptions = 0;
        if (SUCCEEDED(pFolderOpen->GetOptions(&dwOptions))) {
            pFolderOpen->SetOptions(dwOptions | FOS_PICKFOLDERS);
        }
        pFolderOpen->SetTitle(L"Select X4 Foundations Root Directory");

        if (SUCCEEDED(pFolderOpen->Show(nullptr))) {
            IShellItem* pItem = nullptr;
            if (SUCCEEDED(pFolderOpen->GetResult(&pItem)) && pItem) {
                PWSTR pszFolderPath = nullptr;
                if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFolderPath)) && pszFolderPath) {
                    result = fs::path(pszFolderPath);
                    CoTaskMemFree(pszFolderPath);
                }
                pItem->Release();
            }
        }
        pFolderOpen->Release();
    }

    if (shouldUninit) {
        CoUninitialize();
    }
    return result;
}
#else
fs::path openFileDialog() {
    std::cout << "Enter path to X4 save game file (.xml or .xml.gz): ";
    std::string line;
    if (!std::getline(std::cin, line)) return {};
    return fs::path(line);
}

fs::path openFolderDialog() {
    std::cout << "Enter path to X4 Foundations root directory: ";
    std::string line;
    if (!std::getline(std::cin, line)) return {};
    return fs::path(line);
}
#endif

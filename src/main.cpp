// AEGIS Browser -- entry point.
//
// Profile setup, window creation, and the
// message loop. All browsing state lives in the profile directory under
// %LOCALAPPDATA%\AEGIS\Profile (see storage/Profile.cpp).

#include <winsock2.h>
#include <windows.h>
#include <commctrl.h>

#include <shellapi.h>

#include "browser/BrowserWindow.h"
#include "storage/Profile.h"
#include "storage/Settings.h"


int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    // DPI awareness must be set before any window exists.
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    using SetProcessDpiAwarenessContextFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    auto setDpi = reinterpret_cast<SetProcessDpiAwarenessContextFn>(
        GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
    if (setDpi) {
        setDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    } else {
        HMODULE shcore = LoadLibraryW(L"shcore.dll");
        if (shcore) {
            using SetProcessDpiAwarenessFn = HRESULT(WINAPI*)(int);
            auto setDpi2 = reinterpret_cast<SetProcessDpiAwarenessFn>(
                GetProcAddress(shcore, "SetProcessDpiAwareness"));
            if (setDpi2) setDpi2(2); // PROCESS_PER_MONITOR_DPI_AWARE
        }
    }

    HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(comResult)) {
        MessageBoxW(nullptr, L"Could not initialize COM.", L"AEGIS", MB_ICONERROR);
        return 1;
    }
    struct ComGuard { ~ComGuard() { CoUninitialize(); } } comGuard;
    WSADATA winsockData{};
    if (WSAStartup(MAKEWORD(2, 2), &winsockData) != 0) {
        MessageBoxW(nullptr, L"Could not initialize Winsock.", L"AEGIS", MB_ICONERROR);
        return 1;
    }
    struct WinsockGuard { ~WinsockGuard() { WSACleanup(); } } winsockGuard;
    // Register only the common-control classes used by AEGIS. Standard
    // Win32 BUTTON, EDIT and STATIC controls do not require ICC_STANDARD_CLASSES;
    // that flag can fail without a version 6 common-controls activation manifest.
    INITCOMMONCONTROLSEX controls{sizeof(INITCOMMONCONTROLSEX),
                                 ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&controls)) {
        MessageBoxW(nullptr,
                    L"Could not initialize the list-view and toolbar/tooltip controls. "
                    L"Please report this message and your Windows version.",
                    L"AEGIS", MB_OK | MB_ICONERROR);
        return 1;
    }

    // The shell currently has no safe cross-process URL forwarding protocol.
    // Do not attempt to pass pointers across process boundaries.
    aegis::Profile profile;
    if (!profile.init()) {
        MessageBoxW(nullptr, L"Could not create the AEGIS profile directory.", L"AEGIS", MB_ICONERROR);
        return 1;
    }
    aegis::Settings settings;
    settings.load(profile.settingsPath());
    aegis::BrowserWindow browser(hInst, profile, settings);
    if (!browser.create()) {
        MessageBoxW(nullptr, L"Could not create the browser window.", L"AEGIS", MB_ICONERROR);
        return 1;
    }
    ShowWindow(browser.hwnd(), nCmdShow);
    browser.run();
    browser.shutdown();
    return 0;
}

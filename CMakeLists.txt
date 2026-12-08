# AEGIS Browser -- CMake build (MSVC, Windows 10/11 x64)
#
# The only third-party dependency is the Microsoft.Web.WebView2 SDK
# (headers + import library for the OS-provided Chromium runtime).
# It is fetched automatically via FetchContent if not already present.
#
# Usage:
#   cmake -S . -B build -A x64
#   cmake --build build --config Release
# Or simply run build.bat.

cmake_minimum_required(VERSION 3.24)
project(AEGIS VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "AEGIS targets Windows x64 only.")
endif()

include(FetchContent)

# ---- WebView2 SDK ----------------------------------------------------------
# Pinned stable version. The SDK is headers + a small import library; the
# actual browser engine is a separately serviced WebView2 Runtime and
# is not bundled; install it if missing on the target Windows machine.
FetchContent_Declare(
    WebView2
    URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.4314.35
    URL_HASH SHA256=90778deb1b77e36292828b4b5833c9255c27533f40e0ddd55891ae718944edc4
)
FetchContent_MakeAvailable(WebView2)

set(WEBVIEW2_DIR ${webview2_SOURCE_DIR})
set(WEBVIEW2_INCLUDE ${WEBVIEW2_DIR}/build/native/include)
set(WEBVIEW2_LIBDIR ${WEBVIEW2_DIR}/build/native/x64)

# ---- Sources ---------------------------------------------------------------
set(AEGIS_SOURCES
    src/main.cpp
    src/util/Json.cpp
    src/util/UrlParser.cpp
    src/util/IpUtil.cpp
    src/util/Sha256.cpp
    src/util/WinUtil.cpp
    src/network/DnsClient.cpp
    src/network/NetTools.cpp
    src/network/SystemNet.cpp
    src/network/NetworkPanel.cpp
    src/network/InspectorPanel.cpp
    src/storage/Profile.cpp
    src/storage/Settings.cpp
    src/storage/Stores.cpp
    src/ui/Icons.cpp
    src/ui/IconButton.cpp
    src/ui/SidePanel.cpp
    src/ui/Pages.cpp
    src/browser/Tab.cpp
    src/browser/TabStrip.cpp
    src/browser/AddressBar.cpp
    src/browser/Navigation.cpp
    src/browser/BrowserWindow.cpp
    src/browser/InternalPages.cpp
    src/browser/DownloadManager.cpp
    src/security/TlsInspector.cpp
    src/security/SecurityPanel.cpp
)

add_executable(AEGIS WIN32 ${AEGIS_SOURCES})
target_include_directories(AEGIS PRIVATE
    src
    ${WEBVIEW2_INCLUDE}
)
target_link_libraries(AEGIS PRIVATE
    ${WEBVIEW2_LIBDIR}/WebView2LoaderStatic.lib
    windowscodecs.lib
    ws2_32.lib
    winhttp.lib
    wininet.lib
    iphlpapi.lib
    crypt32.lib
    secur32.lib
    psapi.lib
    version.lib
    shell32.lib
    shlwapi.lib
    ole32.lib
    comctl32.lib
    comdlg32.lib
    dwmapi.lib
    uiautomationcore.lib
    imm32.lib
    gdi32.lib
    gdiplus.lib
    user32.lib
    advapi32.lib
    wintrust.lib
    bcrypt.lib
    ncrypt.lib
    dnsapi.lib
    netapi32.lib
    pdh.lib
    wbemuuid.lib
    oleaut32.lib
)

target_compile_definitions(AEGIS PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
    UNICODE
    _UNICODE
)

if(MSVC)
    target_compile_options(AEGIS PRIVATE
        /W4
        /permissive-
        /utf-8
        /EHsc
        /Zc:__cplusplus
        /MP
    )
    # Release: optimize for size, no debug symbols in the shipped binary.
    target_compile_options(AEGIS PRIVATE
        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Release>:/Gy>
        $<$<CONFIG:Release>:/Gw>
    )
    target_link_options(AEGIS PRIVATE
        $<$<CONFIG:Release>:/OPT:REF>
        $<$<CONFIG:Release>:/OPT:ICF>
        $<$<CONFIG:Release>:/INCREMENTAL:NO>
    )
endif()

# Embed the application icon and version resource.
target_sources(AEGIS PRIVATE resources/aegis.rc)

# ---- Tests -----------------------------------------------------------------
enable_testing()
add_executable(aegis_tests tests/test_main.cpp
    src/util/Json.cpp
    src/util/UrlParser.cpp
    src/util/IpUtil.cpp
    src/util/Sha256.cpp
    src/network/DnsClient.cpp
)
target_include_directories(aegis_tests PRIVATE src)
target_compile_definitions(aegis_tests PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
    UNICODE
    _UNICODE
)
if(MSVC)
    target_compile_options(aegis_tests PRIVATE /W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus)
endif()
if(WIN32)
    target_link_libraries(aegis_tests PRIVATE ws2_32)
endif()
add_test(NAME aegis_tests COMMAND aegis_tests)

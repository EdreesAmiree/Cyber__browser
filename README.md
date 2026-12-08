# AEGIS Browser

A native Windows browser project built with C++20, Win32 and Microsoft Edge WebView2. AEGIS brings a customizable start page, browser controls and opt-in diagnostic utilities into a lightweight desktop shell.

> **Development status:** This is an evolving project, not a verified security product or final release. Windows builds, UI behavior, installer-free distribution and security features need independent testing. Do not rely on it for sensitive browsing or security decisions until it has been reviewed and validated.

## Highlights

- Tabs with a new-tab button and in-window drag reordering; WebView2-backed browsing and a persistent normal profile.
- Start-page shortcuts, search engine selection, background presets and a user-selected image. Images supported by the installed WebView2 decoder are resized and re-encoded as JPEG for local storage; unsupported or damaged files cannot be used. Image dimming can be adjusted.
- Downloads workspace with current-session transfer controls, approximate per-transfer speed, folder access, removal from the list and SHA-256 display when calculated. Removing a list entry **does not delete the file**. Pause and resume depend on WebView2 and server support; completed entries cannot be resumed.
- Security dashboard showing configured preferences, plus site information and a separate TLS diagnostic. Status is not a security audit; TLS diagnostics use a separate connection.
- User-initiated network utilities including DNS lookup, ping, traceroute, TCP, HTTP and TLS inspection, interfaces and routing. Run network probes only on systems you are authorized to examine.
- Local password generation, UUID, URL, Base64 and JSON utilities. Sensitive data entered in tools remains subject to the browser and operating system's behavior.

## Requirements

- Windows 10 or 11, x64, and the Microsoft Edge **WebView2 Runtime** (Evergreen).
- Visual Studio 2026 with the Desktop development with C++ workload and Windows SDK; CMake 3.24 or newer.
- Internet access at first CMake configuration to download the pinned WebView2 SDK from NuGet. The loader is linked from that SDK; WebView2 Runtime is a separate Microsoft component. The Microsoft Visual C++ x64 Redistributable may be needed on machines without development tools.

## Build on Windows

From a Developer Command Prompt or PowerShell with CMake available, at the repository root:

```powershell
cmake -S . -B build-vs2026 -G "Visual Studio 18 2026" -A x64
cmake --build build-vs2026 --config Release
ctest --test-dir build-vs2026 -C Release --output-on-failure
```

The expected application is `build-vs2026\Release\AEGIS.exe`. Run it only after reviewing the build and test results. No setup program is supplied. An `.exe` alone is not a self-contained browser engine: the WebView2 and Visual C++ runtimes must be available on the destination machine. Review Microsoft dependency licensing before distribution. Actual binary and distribution sizes have not been verified.

## Privacy and security notes

Normal browser data is stored under `%LOCALAPPDATA%\AEGIS\Profile`; WebView2 maintains its own profile data there. Protect and back up that directory appropriately, and close the browser before manually deleting it. Private tabs use a separate temporary profile; private browsing is not anonymity and cleanup after a crash is not guaranteed. Avoid entering secrets into unreviewed builds. Selected home images are saved in the local profile. Downloaded files are not automatically executed; dangerous-file warnings are not a guarantee of safety.

HTTPS-first, tracker blocking and other preferences have limitations. No score or dashboard should be treated as proof a site is safe. Website sign-in is separate from an AEGIS account: the Google shortcut opens Google's website and does not provide Google sync or a profile photo. Cross-window tab detach/reattach, full browser-wide custom color/opacity themes and real native acrylic chrome are not implemented. Current image customization and its dimming apply to the home page only.

## Contributing

Please report the Windows version, build output and exact reproduction steps when opening an issue. Keep credentials, personal profiles, private URLs and downloaded files out of reports and commits. The repository does not include an installer, build outputs or runtime dependencies. Review applicable project and third-party licensing before redistribution; a project-wide license file has not yet been supplied.

### Threat model and limitations

AEGIS is intended to use WebView2's web-content isolation and Windows user-account protections; it is not a sandbox against a compromised operating system, malicious extensions or a local attacker with access to the user's profile. Protection features are incomplete and their coverage has not been independently verified. Download history contains local paths and URLs; a saved background image is stored in settings. Back up or delete profile data explicitly and avoid sharing it publicly. Certificate errors must not be bypassed silently. Network tests are explicit user actions, not continuous monitoring. No anonymity, complete protection, guaranteed private-profile deletion, or site-safety guarantee is claimed.

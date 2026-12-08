#pragma once
#include <windows.h>
#include <wrl/client.h>
#include <WebView2.h>

#include <string>
#include <memory>
#include "../ui/Page.h"
#include <vector>

namespace aegis {

// One browser tab: owns a WebView2 controller + core, plus the model state
// (title, URL, favicon, zoom, security observations) used by the chrome.
class Tab {
public:
    enum class State { Idle, Loading, Error };

    Tab(int id, bool isPrivate) : id_(id), isPrivate_(isPrivate) {}
    ~Tab() {
        if (nativePage && nativePage->hwnd() && IsWindow(nativePage->hwnd()))
            DestroyWindow(nativePage->hwnd());
        nativePage.reset();
        if (favicon_) DestroyIcon(favicon_);
    }

    int id() const { return id_; }
    bool isPrivate() const { return isPrivate_; }
    State state() const { return state_; }
    void setState(State s) { state_ = s; }
    const std::wstring& title() const { return title_; }
    void setTitle(std::wstring t) { title_ = std::move(t); }
    const std::wstring& url() const { return url_; }
    void setUrl(std::wstring u) { url_ = std::move(u); }
    bool canGoBack() const { return canBack_; }
    bool canGoForward() const { return canFwd_; }
    void setNav(bool back, bool fwd) { canBack_ = back; canFwd_ = fwd; }
    HICON favicon() const { return favicon_; }
    void setFavicon(HICON h) {
        if (favicon_) DestroyIcon(favicon_);
        favicon_ = h;
    }
    double zoom() const { return zoom_; }
    void setZoom(double z) { zoom_ = z; }
    bool pinned() const { return pinned_; }
    void setPinned(bool p) { pinned_ = p; }
    int blockedRequests() const { return blocked_; }
    void incBlocked() { ++blocked_; }
    bool mixedContentSeen() const { return mixed_; }
    void setMixedContent() { mixed_ = true; }
    int64_t loadMs() const { return loadMs_; }
    void setLoadMs(int64_t ms) { loadMs_ = ms; }
    int errorCode() const { return errorCode_; }
    void setErrorCode(int c) { errorCode_ = c; }

    // A shell-generated NavigateToString request is identified by its exact
    // data URI and navigation ID; never trust arbitrary about:blank content.
    std::wstring pendingInternalDataUri;
    UINT64 internalNavigationId = 0;
    bool internalNavigationPending = false;
    bool internalDocumentAuthorized = false;

    std::unique_ptr<Page> nativePage;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller;
    Microsoft::WRL::ComPtr<ICoreWebView2> web;
    // Event registration tokens (removed cleanly on close).
    EventRegistrationToken tokNavStart{}, tokNavDone{}, tokSource{}, tokTitle{}, tokFavicon{};
    EventRegistrationToken tokDownload{}, tokPermission{}, tokCert{}, tokResource{};
    EventRegistrationToken tokNewWindow{}, tokMessage{}, tokProcessFailed{};

private:
    int id_;
    bool isPrivate_;
    State state_ = State::Idle;
    std::wstring title_ = L"New Tab";
    std::wstring url_;
    bool canBack_ = false, canFwd_ = false;
    HICON favicon_ = nullptr;
    double zoom_ = 1.0;
    bool pinned_ = false;
    int blocked_ = 0;
    bool mixed_ = false;
    int64_t loadMs_ = 0;
    int errorCode_ = 0;
};

// Decodes PNG bytes (WebView2 favicon) into an HICON via WIC. Returns nullptr
// on failure.
HICON decodePngIcon(const std::vector<uint8_t>& png);

} // namespace aegis

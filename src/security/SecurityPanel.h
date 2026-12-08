#pragma once
#include <windows.h>

#include <string>
#include <memory>
#include <thread>
#include <vector>
#include "../ui/AsyncText.h"

#include "../ui/Page.h"

namespace aegis {

class BrowserWindow;

// Security dashboard + privacy controls for the active tab: connection and
// certificate status, cookies, site permissions, tracking/mixed-content
// observations, and recent security events. Every value shown comes from an
// actual observation or an explicit setting.
class SecurityPanel : public Page {
public:
    ~SecurityPanel() override;
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) override;
    HWND hwnd() const override { return hwnd_; }
    void setBounds(const RECT& r) override {
        if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
        layout();
    }
    void refresh() override;

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void appendText(const std::string& s);
    void clearText();
    void inspectCertificate();
    void showSiteCookies();
    void clearSiteData();
    void layout();

    std::shared_ptr<AsyncText> mailbox_ = std::make_shared<AsyncText>();
    std::vector<std::thread> workers_;
    HWND hwnd_ = nullptr;
    HWND out_ = nullptr;
    HWND btnCert_ = nullptr, btnCookies_ = nullptr, btnClear_ = nullptr, btnRefresh_ = nullptr;
    BrowserWindow* owner_ = nullptr;
    HBRUSH bgBrush_ = nullptr;
};

} // namespace aegis

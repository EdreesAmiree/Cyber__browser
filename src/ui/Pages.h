#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "Page.h"

namespace aegis {

class BrowserWindow;
struct ActiveDownload;

// Downloads manager page: live progress, pause/resume/cancel, open folder,
// SHA-256 of completed files.
class DownloadsPage : public Page {
public:
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) override;
    HWND hwnd() const override { return hwnd_; }
    void setBounds(const RECT& r) override;
    void refresh() override;

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void layout();
    ActiveDownload* selected();

    HWND hwnd_ = nullptr;
    HWND list_ = nullptr;
    HWND btnOpen_ = nullptr, btnPause_ = nullptr, btnCancel_ = nullptr;
    HWND info_ = nullptr;
    BrowserWindow* owner_ = nullptr;
};

// Browsing history page: searchable list + clear.
class HistoryPage : public Page {
public:
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) override;
    HWND hwnd() const override { return hwnd_; }
    void setBounds(const RECT& r) override;
    void refresh() override;

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void layout();

    HWND hwnd_ = nullptr;
    HWND search_ = nullptr;
    HWND list_ = nullptr;
    HWND btnClear_ = nullptr;
    BrowserWindow* owner_ = nullptr;
    std::vector<std::string> shownUrls_;
};

// Bookmarks page: add/open/delete/export/import.
class BookmarksPage : public Page {
public:
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) override;
    HWND hwnd() const override { return hwnd_; }
    void setBounds(const RECT& r) override;
    void refresh() override;

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void layout();

    HWND hwnd_ = nullptr;
    HWND list_ = nullptr;
    HWND btnAdd_ = nullptr, btnOpen_ = nullptr, btnDelete_ = nullptr;
    HWND btnExport_ = nullptr, btnImport_ = nullptr;
    BrowserWindow* owner_ = nullptr;
    std::vector<std::string> shownUrls_;
};

// Settings page: native form bound to Settings.
class SettingsPage : public Page {
public:
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) override;
    HWND hwnd() const override { return hwnd_; }
    void setBounds(const RECT& r) override;
    void refresh() override;

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void layout();
    void save();

    HWND hwnd_ = nullptr;
    HWND edHomepage_ = nullptr, edDownloadDir_ = nullptr, edUa_ = nullptr;
    HWND cbEngine_ = nullptr, cbReferrer_ = nullptr, cbWebRtc_ = nullptr;
    HWND ckHttps_ = nullptr, ckCookies_ = nullptr, ckTracking_ = nullptr, ckDoh_ = nullptr;
    HWND ckRestore_ = nullptr, ckDevTools_ = nullptr, ckConfirm_ = nullptr, ckCache_ = nullptr;
    HWND btnSave_ = nullptr, btnClearHist_ = nullptr, btnClearCookies_ = nullptr;
    HWND note_ = nullptr;
    std::vector<HWND> labels_;
    BrowserWindow* owner_ = nullptr;
};

// Diagnostics page: memory, CPU, tabs, runtime version, profile size.
class DiagnosticsPage : public Page {
public:
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) override;
    HWND hwnd() const override { return hwnd_; }
    void setBounds(const RECT& r) override;
    void refresh() override;

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void layout();

    HWND hwnd_ = nullptr;
    HWND out_ = nullptr;
    HWND btnRefresh_ = nullptr;
    BrowserWindow* owner_ = nullptr;
    HBRUSH bgBrush_ = nullptr;
};

} // namespace aegis

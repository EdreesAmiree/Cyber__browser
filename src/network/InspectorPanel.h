#pragma once
#include <windows.h>

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "../ui/AsyncText.h"

#include "../ui/Page.h"

namespace aegis {

class BrowserWindow;

// Website investigation for the active tab. Clearly separates information
// observed by the browser (final URL, load time) from information obtained
// through separate diagnostic requests (DNS, TLS, HTTP).
class InspectorPanel : public Page {
public:
    ~InspectorPanel() override;
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) override;
    HWND hwnd() const override { return hwnd_; }
    void setBounds(const RECT& r) override;
    void refresh() override;

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void layout();
    void appendText(const std::string& s);
    void runInspection();

    std::shared_ptr<AsyncText> mailbox_ = std::make_shared<AsyncText>();
    std::vector<std::thread> workers_;
    HWND hwnd_ = nullptr;
    HWND out_ = nullptr;
    HWND btnRun_ = nullptr;
    BrowserWindow* owner_ = nullptr;
    HBRUSH bgBrush_ = nullptr;
    std::shared_ptr<std::atomic<int>> gen_ = std::make_shared<std::atomic<int>>(0);
};

} // namespace aegis

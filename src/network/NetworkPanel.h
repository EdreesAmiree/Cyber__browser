#pragma once
#include <windows.h>

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "../ui/AsyncText.h"
#include <vector>

#include "../ui/Page.h"

namespace aegis {

class BrowserWindow;

// Networking investigation panel: ping, traceroute, DNS, reverse DNS, TCP
// test, HTTP inspector, TLS viewer, connections, interfaces, routing table,
// DNS cache, subnet calculator, URL parser, public IP. All tools run on
// worker threads and are explicitly user-initiated.
class NetworkPanel : public Page {
public:
    ~NetworkPanel() override;
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) override;
    HWND hwnd() const override { return hwnd_; }
    void setBounds(const RECT& r) override;
    void refresh() override;
    void selectTool(int index);
    static int toolCount();
    static const char* toolName(int index);

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void layout();
    void onToolSelected(int index);
    void runTool();
    void stopTool();
    void appendText(const std::string& s);

    std::shared_ptr<AsyncText> mailbox_ = std::make_shared<AsyncText>();
    std::vector<std::thread> workers_;
    HWND hwnd_ = nullptr;
    HWND toolList_ = nullptr;
    HWND inLabel_[3] = {};
    HWND inEdit_[3] = {};
    HWND btnRun_ = nullptr, btnStop_ = nullptr;
    HWND out_ = nullptr;
    BrowserWindow* owner_ = nullptr;
    HBRUSH bgBrush_ = nullptr;
    int currentTool_ = -1;
    std::shared_ptr<std::atomic<int>> gen_ = std::make_shared<std::atomic<int>>(0);
    std::shared_ptr<std::atomic<bool>> cancel_ = std::make_shared<std::atomic<bool>>(false);
};

} // namespace aegis

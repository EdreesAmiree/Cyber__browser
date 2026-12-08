#pragma once
#include <windows.h>
#include <wrl/client.h>
#include <WebView2.h>

#include <memory>
#include <mutex>
#include <thread>
#include <deque>
#include <string>
#include <vector>

namespace aegis {

class BrowserWindow;
class Tab;

struct ActiveDownload {
    std::wstring url;
    std::wstring path;
    int64_t received = 0;
    int64_t total = -1;
    bool privateDownload = false;
    bool paused = false;
    bool cancelRequested = false;
    bool hidden = false; // Removed from the UI, retained for callback/index safety.
    int state = 0; // 0 in progress, 1 completed, 2 canceled, 3 interrupted
    std::string sha256;
    Microsoft::WRL::ComPtr<ICoreWebView2DownloadOperation> op;
    EventRegistrationToken tokState{}, tokBytes{};
};

// Tracks WebView2 downloads: progress, pause/resume/cancel, SHA-256 hashing
// on completion, dangerous-file warnings, and persistent metadata.
class DownloadManager {
public:
    explicit DownloadManager(BrowserWindow* owner) : owner_(owner) {}
    ~DownloadManager();

    void onDownloadStarting(Tab* tab, ICoreWebView2DownloadStartingEventArgs* args);
    const std::vector<std::unique_ptr<ActiveDownload>>& active() const { return downloads_; }

    void cancel(ActiveDownload* d);
    void pause(ActiveDownload* d);
    void resume(ActiveDownload* d);
    void openFolder(ActiveDownload* d);
    void consumeCompletedHashes();

    static bool isDangerousFile(const std::wstring& path);
    static std::wstring suggestFileName(const std::wstring& url);

private:
    void wireDownload(ActiveDownload* d);
    void onDownloadStateChanged(ActiveDownload* d);
    void onDownloadBytes(ActiveDownload* d);
    void finishDownload(ActiveDownload* d);

    struct HashResult { int index; std::string hash; uint64_t size; };
    struct HashQueue { std::mutex mutex; HWND target = nullptr; std::deque<HashResult> results; };
    std::shared_ptr<HashQueue> hashQueue_ = std::make_shared<HashQueue>();
    std::vector<std::thread> workers_;
    BrowserWindow* owner_;
    std::vector<std::unique_ptr<ActiveDownload>> downloads_;
};

} // namespace aegis

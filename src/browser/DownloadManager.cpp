#include "DownloadManager.h"

#include <algorithm>
#include <cwctype>
#include <wrl/event.h>
#include <shellapi.h>
#include <thread>

#include "../util/Sha256.h"
#include "../util/WinUtil.h"
#include "BrowserWindow.h"
#include "Tab.h"

namespace aegis {
namespace {

std::wstring toLowerW(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

std::wstring extensionOf(const std::wstring& path) {
    size_t dot = path.rfind(L'.');
    size_t slash = path.find_last_of(L"\\/ ");
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return L"";
    return toLowerW(path.substr(dot + 1));
}

std::wstring uniquePath(const std::wstring& dir, const std::wstring& name) {
    std::wstring base = dir + L"\\" + name;
    if (!win::fileExistsUtf8(win::toUtf8(base))) return base;
    size_t dot = name.rfind(L'.');
    std::wstring stem = (dot == std::wstring::npos) ? name : name.substr(0, dot);
    std::wstring ext = (dot == std::wstring::npos) ? L"" : name.substr(dot);
    for (int i = 1; i < 10000; ++i) {
        std::wstring cand = dir + L"\\" + stem + L" (" + std::to_wstring(i) + L")" + ext;
        if (!win::fileExistsUtf8(win::toUtf8(cand))) return cand;
    }
    return base;
}

} // namespace

bool DownloadManager::isDangerousFile(const std::wstring& path) {
    static const wchar_t* kDangerous[] = {
        L"exe", L"msi", L"msp", L"bat", L"cmd", L"com", L"scr", L"pif", L"ps1", L"psm1",
        L"vbs", L"vbe", L"js", L"jse", L"wsf", L"wsh", L"hta", L"jar", L"lnk", L"reg",
        L"cpl", L"dll", L"sys", L"drv", L"ocx", L"msc", L"sct", L"shb", L"url", L"iso",
        L"img", L"vhd", L"vhdx", L"wim", L"esd", L"appinstaller", L"msix", L"appx",
        L"application", L"hta", L"ins", L"isp", L"lib", L"mde", L"msc", L"msp", L"mst",
        L"nsh", L"paf", L"reg", L"sct", L"shb", L"vb", L"vxd", L"wsc", L"wsf"
    };
    std::wstring ext = extensionOf(path);
    for (const wchar_t* d : kDangerous)
        if (ext == d) return true;
    return false;
}

std::wstring DownloadManager::suggestFileName(const std::wstring& url) {
    std::wstring name;
    size_t slash = url.rfind(L'/');
    if (slash != std::wstring::npos) name = url.substr(slash + 1);
    size_t q = name.find_first_of(L"?#");
    if (q != std::wstring::npos) name = name.substr(0, q);
    // URL-decode %XX.
    std::wstring decoded;
    for (size_t i = 0; i < name.size(); ++i) {
        if (name[i] == L'%' && i + 2 < name.size() &&
            std::iswxdigit(name[i + 1]) && std::iswxdigit(name[i + 2])) {
            auto hex = [](wchar_t c) -> int {
                if (c >= L'0' && c <= L'9') return c - L'0';
                if (c >= L'a' && c <= L'f') return c - L'a' + 10;
                return c - L'A' + 10;
            };
            decoded += static_cast<wchar_t>(hex(name[i + 1]) * 16 + hex(name[i + 2]));
            i += 2;
        } else {
            decoded += name[i];
        }
    }
    name = decoded;
    // Sanitize characters that are invalid in Windows file names.
    for (wchar_t& c : name) {
        if (c < 0x20 || c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'/' ||
            c == L'\\' || c == L'|' || c == L'?' || c == L'*')
            c = L'_';
    }
    while (!name.empty() && (name.back() == L'.' || name.back() == L' ')) name.pop_back();
    if (name.empty() || name == L"." || name == L"..") name = L"download";
    if (name.size() > 200) name.resize(200);
    return name;
}

void DownloadManager::onDownloadStarting(Tab* tab,
                                         ICoreWebView2DownloadStartingEventArgs* args) {
    const bool isPrivate = tab && tab->isPrivate();
    Microsoft::WRL::ComPtr<ICoreWebView2DownloadOperation> op;
    if (FAILED(args->get_DownloadOperation(&op)) || !op) return;
    LPWSTR uriRaw = nullptr;
    op->get_Uri(&uriRaw);
    std::wstring uri = uriRaw ? uriRaw : L"";
    if (uriRaw) CoTaskMemFree(uriRaw);

    std::string dir =
        owner_->settings().effectiveDownloadDir(owner_->profile().defaultDownloadDir());
    win::ensureDirUtf8(dir);
    std::wstring path = uniquePath(win::toWide(dir), suggestFileName(uri));

    if (isDangerousFile(path)) {
        std::wstring text = L"This file could be dangerous:\n\n" + path +
                            L"\n\nDownload it anyway?";
        if (!owner_->confirmDialog(L"Dangerous download", text)) {
            args->put_Cancel(TRUE);
            args->put_Handled(TRUE);
            if (!isPrivate) owner_->events().log("WARN", "Dangerous download blocked: " + win::toUtf8(path));
            return;
        }
        if (!isPrivate) owner_->events().log("WARN",
                             "Dangerous download allowed by user: " + win::toUtf8(path));
    }

    args->put_ResultFilePath(path.c_str());
    args->put_Handled(TRUE);

    auto d = std::make_unique<ActiveDownload>();
    d->url = uri;
    d->path = path;
    d->op = op;
    d->privateDownload = isPrivate;
    d->state = 0;
    ActiveDownload* raw = d.get();
    downloads_.push_back(std::move(d));
    wireDownload(raw);
    if (!raw->privateDownload)
        owner_->downloadStore().add(DownloadRecord{win::toUtf8(uri), win::toUtf8(path), 0, "",
                                                   win::nowUnix(), "in progress"});
    owner_->refreshPanel();
}

DownloadManager::~DownloadManager() {
    { std::lock_guard<std::mutex> lock(hashQueue_->mutex);
      hashQueue_->target = nullptr; hashQueue_->results.clear(); }
    for (auto& worker : workers_) if (worker.joinable()) worker.join();
    for (auto& d : downloads_) {
        if (!d->op) continue;
        d->op->remove_StateChanged(d->tokState);
        d->op->remove_BytesReceivedChanged(d->tokBytes);
    }
}

void DownloadManager::wireDownload(ActiveDownload* d) {
    d->op->add_StateChanged(
        Microsoft::WRL::Callback<ICoreWebView2StateChangedEventHandler>(
            [this, d](ICoreWebView2DownloadOperation*, IUnknown*) -> HRESULT {
                onDownloadStateChanged(d);
                return S_OK;
            }).Get(),
        &d->tokState);
    d->op->add_BytesReceivedChanged(
        Microsoft::WRL::Callback<ICoreWebView2BytesReceivedChangedEventHandler>(
            [this, d](ICoreWebView2DownloadOperation*, IUnknown*) -> HRESULT {
                onDownloadBytes(d);
                return S_OK;
            }).Get(),
        &d->tokBytes);
}

void DownloadManager::onDownloadBytes(ActiveDownload* d) {
    INT64 received = 0, total = -1;
    if (SUCCEEDED(d->op->get_BytesReceived(&received))) d->received = received;
    if (SUCCEEDED(d->op->get_TotalBytesToReceive(&total))) d->total = total;
}

void DownloadManager::onDownloadStateChanged(ActiveDownload* d) {
    COREWEBVIEW2_DOWNLOAD_STATE state = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
    if (FAILED(d->op->get_State(&state))) return;
    d->state = state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED ? 1 :
               state == COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED ? (d->cancelRequested ? 2 : 3) : 0;
    if (state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED) {
        finishDownload(d);
    } else if (state == COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED && !d->privateDownload) {
        owner_->downloadStore().add(
            DownloadRecord{win::toUtf8(d->url), win::toUtf8(d->path),
                           static_cast<uint64_t>(std::max<int64_t>(d->received, 0)), "",
                           win::nowUnix(),
                           d->cancelRequested ? "canceled" : "interrupted"});
    }
    owner_->refreshPanel();
}

void DownloadManager::finishDownload(ActiveDownload* d) {
    std::string path = win::toUtf8(d->path);
    int index = -1;
    for (int i = 0; i < static_cast<int>(downloads_.size()); ++i)
        if (downloads_[i].get() == d) index = i;
    auto queue = hashQueue_;
    {
        std::lock_guard<std::mutex> lock(queue->mutex);
        queue->target = owner_->hwnd();
    }
    workers_.emplace_back([queue, path, index]() {
        HashResult result{index, Sha256::hexDigestFile(path), win::fileSizeUtf8(path)};
        std::lock_guard<std::mutex> lock(queue->mutex);
        if (!queue->target) return;
        queue->results.push_back(std::move(result));
        if (!PostMessageW(queue->target, BrowserWindow::WM_AEGIS_DOWNLOAD_DONE, 0, 0))
            queue->results.pop_back();
    });
}

void DownloadManager::consumeCompletedHashes() {
    std::deque<HashResult> results;
    {
        std::lock_guard<std::mutex> lock(hashQueue_->mutex);
        results.swap(hashQueue_->results);
    }
    for (const auto& result : results) {
        if (result.index < 0 || result.index >= static_cast<int>(downloads_.size())) continue;
        auto* d = downloads_[result.index].get();
        d->sha256 = result.hash;
        if (!d->privateDownload && !d->hidden)
            owner_->downloadStore().add(DownloadRecord{win::toUtf8(d->url), win::toUtf8(d->path),
                result.size, result.hash, win::nowUnix(), "completed"});
    }
    owner_->refreshPanel();
}

void DownloadManager::cancel(ActiveDownload* d) {
    if (!d || !d->op || d->state != 0) return;
    d->cancelRequested = true;
    if (FAILED(d->op->Cancel())) d->cancelRequested = false;
    else { d->state = 2; d->paused = false; }
}
void DownloadManager::pause(ActiveDownload* d) {
    if (d && d->op && SUCCEEDED(d->op->Pause())) d->paused = true;
}
void DownloadManager::resume(ActiveDownload* d) {
    if (d && d->op && SUCCEEDED(d->op->Resume())) d->paused = false;
}
void DownloadManager::openFolder(ActiveDownload* d) {
    if (!d) return;
    std::wstring arg = L"/select,\"" + d->path + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
}

} // namespace aegis

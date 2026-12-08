#include "Stores.h"

#include <algorithm>
#include <cstdio>

#include "../util/Json.h"
#include "../util/WinUtil.h"

namespace aegis {

// ---------------------------------------------------------------- History ---

bool HistoryStore::load() {
    std::string text;
    if (!win::readFileUtf8(path_, text)) return false;
    Json j;
    if (!Json::parse(text, j) || !j.isArray()) return false;
    entries_.clear();
    for (const Json& e : j.asArray()) {
        HistoryEntry h;
        h.url = e.find("url") ? e.find("url")->asString() : "";
        h.title = e.find("title") ? e.find("title")->asString() : "";
        h.ts = e.find("ts") ? e.find("ts")->asInt() : 0;
        if (!h.url.empty()) entries_.push_back(std::move(h));
    }
    return true;
}

bool HistoryStore::save() const {
    Json j = Json::array();
    for (const auto& e : entries_) {
        Json o = Json::object();
        o.set("url", e.url);
        o.set("title", e.title);
        o.set("ts", e.ts);
        j.push(std::move(o));
    }
    return win::writeFileAtomicUtf8(path_, j.dump());
}

void HistoryStore::add(const std::string& url, const std::string& title) {
    if (url.empty()) return;
    if (!entries_.empty() && entries_[0].url == url) {
        entries_[0].title = title;
        entries_[0].ts = win::nowUnix();
    } else {
        entries_.insert(entries_.begin(), HistoryEntry{url, title, win::nowUnix()});
    }
    if (entries_.size() > kMaxEntries) entries_.resize(kMaxEntries);
}

void HistoryStore::clear() {
    entries_.clear();
    save();
}

std::vector<HistoryEntry> HistoryStore::search(const std::string& needle) const {
    if (needle.empty()) return entries_;
    std::string n = needle;
    std::transform(n.begin(), n.end(), n.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::vector<HistoryEntry> out;
    for (const auto& e : entries_) {
        std::string hay = e.url + " " + e.title;
        std::transform(hay.begin(), hay.end(), hay.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (hay.find(n) != std::string::npos) out.push_back(e);
    }
    return out;
}

// --------------------------------------------------------------- Bookmarks ---

bool BookmarkStore::load() {
    std::string text;
    if (!win::readFileUtf8(path_, text)) return false;
    Json j;
    if (!Json::parse(text, j) || !j.isArray()) return false;
    entries_.clear();
    for (const Json& e : j.asArray()) {
        Bookmark b;
        b.name = e.find("name") ? e.find("name")->asString() : "";
        b.url = e.find("url") ? e.find("url")->asString() : "";
        b.folder = e.find("folder") ? e.find("folder")->asString() : "";
        b.created = e.find("created") ? e.find("created")->asInt() : 0;
        if (!b.url.empty()) entries_.push_back(std::move(b));
    }
    return true;
}

bool BookmarkStore::save() const {
    Json j = Json::array();
    for (const auto& b : entries_) {
        Json o = Json::object();
        o.set("name", b.name);
        o.set("url", b.url);
        o.set("folder", b.folder);
        o.set("created", b.created);
        j.push(std::move(o));
    }
    return win::writeFileAtomicUtf8(path_, j.dump(2));
}

void BookmarkStore::add(Bookmark b) {
    if (contains(b.url)) return;
    if (b.created == 0) b.created = win::nowUnix();
    entries_.push_back(std::move(b));
    save();
}

bool BookmarkStore::update(const std::string& oldUrl, Bookmark b) {
    auto it = std::find_if(entries_.begin(), entries_.end(),
                           [&](const Bookmark& item) { return item.url == oldUrl; });
    if (it == entries_.end()) return false;
    if (oldUrl != b.url && contains(b.url)) return false;
    b.created = it->created;
    b.folder = it->folder;
    *it = std::move(b);
    return save();
}

bool BookmarkStore::remove(const std::string& url) {
    auto it = std::remove_if(entries_.begin(), entries_.end(),
                             [&](const Bookmark& b) { return b.url == url; });
    bool removed = it != entries_.end();
    entries_.erase(it, entries_.end());
    if (removed) save();
    return removed;
}

bool BookmarkStore::contains(const std::string& url) const {
    for (const auto& b : entries_)
        if (b.url == url) return true;
    return false;
}

bool BookmarkStore::exportTo(const std::string& path) const {
    Json j = Json::array();
    for (const auto& b : entries_) {
        Json o = Json::object();
        o.set("name", b.name);
        o.set("url", b.url);
        o.set("folder", b.folder);
        o.set("created", b.created);
        j.push(std::move(o));
    }
    return win::writeFileAtomicUtf8(path, j.dump(2));
}

bool BookmarkStore::importFrom(const std::string& path) {
    std::string text;
    if (!win::readFileUtf8(path, text)) return false;
    Json j;
    if (!Json::parse(text, j) || !j.isArray()) return false;
    int added = 0;
    for (const Json& e : j.asArray()) {
        Bookmark b;
        b.name = e.find("name") ? e.find("name")->asString() : "";
        b.url = e.find("url") ? e.find("url")->asString() : "";
        b.folder = e.find("folder") ? e.find("folder")->asString() : "";
        b.created = e.find("created") ? e.find("created")->asInt() : 0;
        if (!b.url.empty() && !contains(b.url)) {
            entries_.push_back(std::move(b));
            ++added;
        }
    }
    if (added > 0) save();
    return true;
}

// ---------------------------------------------------------------- Session ---

bool SessionStore::load(const std::string& plainJson) {
    Json j;
    if (!Json::parse(plainJson, j)) return false;
    data = SessionData{};
    auto readTabs = [](const Json* arr, std::vector<SessionTab>& out) {
        if (!arr || !arr->isArray()) return;
        for (const Json& e : arr->asArray()) {
            SessionTab t;
            t.url = e.find("url") ? e.find("url")->asString() : "";
            t.title = e.find("title") ? e.find("title")->asString() : "";
            if (!t.url.empty()) out.push_back(std::move(t));
        }
    };
    readTabs(j.find("tabs"), data.tabs);
    readTabs(j.find("closedTabs"), data.closedTabs);
    return true;
}

std::string SessionStore::dump() const {
    Json j = Json::object();
    auto writeTabs = [](const std::vector<SessionTab>& tabs) {
        Json arr = Json::array();
        for (const auto& t : tabs) {
            Json o = Json::object();
            o.set("url", t.url);
            o.set("title", t.title);
            arr.push(std::move(o));
        }
        return arr;
    };
    j.set("tabs", writeTabs(data.tabs));
    j.set("closedTabs", writeTabs(data.closedTabs));
    j.set("savedAt", win::nowUnix());
    return j.dump();
}

// --------------------------------------------------------------- Downloads ---

bool DownloadStore::load() {
    std::string text;
    if (!win::readFileUtf8(path_, text)) return false;
    Json j;
    if (!Json::parse(text, j) || !j.isArray()) return false;
    entries_.clear();
    for (const Json& e : j.asArray()) {
        DownloadRecord r;
        r.url = e.find("url") ? e.find("url")->asString() : "";
        r.path = e.find("path") ? e.find("path")->asString() : "";
        r.size = static_cast<uint64_t>(e.find("size") ? e.find("size")->asInt() : 0);
        r.sha256 = e.find("sha256") ? e.find("sha256")->asString() : "";
        r.ts = e.find("ts") ? e.find("ts")->asInt() : 0;
        r.status = e.find("status") ? e.find("status")->asString() : "";
        entries_.push_back(std::move(r));
    }
    return true;
}

bool DownloadStore::save() const {
    Json j = Json::array();
    for (const auto& r : entries_) {
        Json o = Json::object();
        o.set("url", r.url);
        o.set("path", r.path);
        o.set("size", static_cast<int64_t>(r.size));
        o.set("sha256", r.sha256);
        o.set("ts", r.ts);
        o.set("status", r.status);
        j.push(std::move(o));
    }
    return win::writeFileAtomicUtf8(path_, j.dump());
}

void DownloadStore::add(DownloadRecord r) {
    entries_.insert(entries_.begin(), std::move(r));
    if (entries_.size() > kMaxEntries) entries_.resize(kMaxEntries);
    save();
}

void DownloadStore::removePath(const std::string& path) {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
        [&](const DownloadRecord& record) { return record.path == path; }), entries_.end());
    save();
}

void DownloadStore::clear() {
    entries_.clear();
    save();
}

// ---------------------------------------------------------------- EventLog ---

void EventLog::log(const std::string& level, const std::string& message) {
    std::FILE* f = nullptr;
#ifdef _MSC_VER
    if (_wfopen_s(&f, win::toWide(path_).c_str(), L"ab") != 0) return;
#else
    f = _wfopen(win::toWide(path_).c_str(), L"ab");
#endif
    if (!f) return;
    std::string line = "[" + win::nowTimestamp() + "] [" + level + "] " + message + "\n";
    std::fwrite(line.data(), 1, line.size(), f);
    std::fclose(f);
}

std::vector<std::string> EventLog::tail(size_t maxLines) const {
    std::string text;
    if (!win::readFileUtf8(path_, text)) return {};
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t nl = text.find('\n', start);
        if (nl == std::string::npos) nl = text.size();
        if (nl > start) lines.push_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    if (lines.size() > maxLines)
        lines.erase(lines.begin(), lines.begin() + (lines.size() - maxLines));
    return lines;
}

} // namespace aegis

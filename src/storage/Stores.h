#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace aegis {

struct HistoryEntry {
    std::string url;
    std::string title;
    int64_t ts = 0;
};

class HistoryStore {
public:
    explicit HistoryStore(std::string path) : path_(std::move(path)) {}
    bool load();
    bool save() const;
    void add(const std::string& url, const std::string& title);
    void clear();
    const std::vector<HistoryEntry>& entries() const { return entries_; }
    std::vector<HistoryEntry> search(const std::string& needle) const;

private:
    std::string path_;
    std::vector<HistoryEntry> entries_; // newest first
    static constexpr size_t kMaxEntries = 5000;
};

struct Bookmark {
    std::string name;
    std::string url;
    std::string folder;
    int64_t created = 0;
};

class BookmarkStore {
public:
    explicit BookmarkStore(std::string path) : path_(std::move(path)) {}
    bool load();
    bool save() const;
    void add(Bookmark b);
    bool update(const std::string& oldUrl, Bookmark b);
    bool remove(const std::string& url);
    bool contains(const std::string& url) const;
    const std::vector<Bookmark>& entries() const { return entries_; }
    bool exportTo(const std::string& path) const;
    bool importFrom(const std::string& path);

private:
    std::string path_;
    std::vector<Bookmark> entries_;
};

struct SessionTab {
    std::string url;
    std::string title;
};

struct SessionData {
    std::vector<SessionTab> tabs;
    std::vector<SessionTab> closedTabs;
};

// Session data is serialized to plain JSON here; the caller encrypts it with
// DPAPI (Profile) before writing to disk.
class SessionStore {
public:
    explicit SessionStore(std::string path) : path_(std::move(path)) {}
    bool load(const std::string& plainJson);
    std::string dump() const;
    SessionData data;

private:
    std::string path_;
};

struct DownloadRecord {
    std::string url;
    std::string path;
    uint64_t size = 0;
    std::string sha256;
    int64_t ts = 0;
    std::string status;
};

class DownloadStore {
public:
    explicit DownloadStore(std::string path) : path_(std::move(path)) {}
    bool load();
    bool save() const;
    void add(DownloadRecord r);
    void removePath(const std::string& path);
    void clear();
    const std::vector<DownloadRecord>& entries() const { return entries_; }

private:
    std::string path_;
    std::vector<DownloadRecord> entries_;
    static constexpr size_t kMaxEntries = 500;
};

// Append-only security event log (certificate errors, mixed content,
// dangerous downloads, permission decisions). This file never leaves the
// machine; AEGIS has no telemetry.
class EventLog {
public:
    explicit EventLog(std::string path) : path_(std::move(path)) {}
    void log(const std::string& level, const std::string& message);
    std::vector<std::string> tail(size_t maxLines) const;

private:
    std::string path_;
};

} // namespace aegis

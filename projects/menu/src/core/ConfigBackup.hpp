#pragma once
// The user's own arrangement copied to config/SwitchU/backup and back. Artwork
// (hundreds of MB) and themes stay where they are, and the lock password is left
// out: an old one coming back would lock its owner out.
#include "core/Discard.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace switchu::backup {

inline constexpr const char* kRoot = "sdmc:/config/SwitchU";

// What is copied, and the previous version its loader falls back to.
struct Item { const char* path; const char* previous; };
inline constexpr Item kItems[] = {
    {"settings.json", "settings.json.bak"},
    {"layout.json", "layout.json.bak"},
    {"folders.json", "folders.bak"},
    {"gifts.json", "gifts.bak"},
    {"custom_names.json", nullptr},
    {"theme_presets.ini", "theme_presets.ini.bak"},
    {"widgets", nullptr},
    {"ytmusic/playlists", nullptr},
};

// By hand: fs::copy_file also sets the permissions, which the console's card lacks.
inline bool copyFile(const std::string& from, const std::string& to) {
    std::FILE* in = std::fopen(from.c_str(), "rb");
    if (!in) return false;
    std::FILE* out = std::fopen(to.c_str(), "wb");
    bool ok = out != nullptr;
    static char buf[64 * 1024];
    for (std::size_t n; ok && (n = std::fread(buf, 1, sizeof(buf), in)) > 0;)
        ok = std::fwrite(buf, 1, n, out) == n;
    ok = !std::ferror(in) && ok;
    std::fclose(in);
    return (!out || std::fclose(out) == 0) && ok;
}

inline bool clear(const std::filesystem::path& path, const std::filesystem::path& root) {
    return discard::folder(path.string(), (root / ".trash").string());
}

inline bool copyItem(const std::filesystem::path& from, const std::filesystem::path& to) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    if (!fs::is_directory(from, ec))
        return copyFile(from.string(), to.string());
    fs::create_directories(to, ec);
    fs::directory_iterator it(from, ec);
    bool ok = !ec;
    for (; ok && it != fs::directory_iterator(); it.increment(ec)) {
        if (ec) return false;
        ok = copyItem(it->path(), to / it->path().filename());
    }
    return ok && !ec;
}

// When the copy was made, "" without one.
inline std::string date(const std::filesystem::path& root = kRoot) {
    std::string text;
    std::ifstream f(root / "backup" / "date.txt");
    std::getline(f, text);
    return text;
}

// The old copy goes only once the new one is whole.
inline bool save(const std::string& when, const std::filesystem::path& root = kRoot) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path part = root / "backup.part";
    if (!clear(part, root)) return false;
    fs::create_directories(part, ec);
    bool ok = !ec;
    for (const Item& item : kItems)
        if (ok && fs::exists(root / item.path, ec))
            ok = copyItem(root / item.path, part / item.path);
    if (ok) {
        std::ofstream f(part / "date.txt");
        f << (when.empty() ? "?" : when) << '\n';
        f.flush();
        ok = f.good();
    }
    if (ok) {
        clear(root / "backup", root);
        fs::rename(part, root / "backup", ec);
        ok = !ec;
    }
    if (!ok) clear(part, root);
    return ok;
}

// Put back at the next start, before anything is read: a running menu would
// write its own state over it.
inline bool askRestore(const std::filesystem::path& root = kRoot) {
    std::ofstream f(root / "restore_backup");
    f << "1\n";
    f.flush();
    return f.good();
}

// True when a copy was put back. The mark goes last: cut short, it runs again.
inline bool restoreIfAsked(const std::filesystem::path& root = kRoot) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(root / "restore_backup", ec)) return false;
    bool ok = !date(root).empty();
    if (ok) {
        // What it replaces is set aside, in case the wrong copy came back.
        const fs::path before = root / "before_restore";
        clear(before, root);
        for (const Item& item : kItems) {
            fs::create_directories((before / item.path).parent_path(), ec);
            fs::rename(root / item.path, before / item.path, ec);
            // Not in the copy: it did not exist then either.
            clear(root / item.path, root);
            if (item.previous) fs::remove(root / item.previous, ec);
            if (fs::exists(root / "backup" / item.path, ec))
                ok = copyItem(root / "backup" / item.path, root / item.path) && ok;
        }
    }
    fs::remove(root / "restore_backup", ec);
    return ok;
}

} // namespace switchu::backup

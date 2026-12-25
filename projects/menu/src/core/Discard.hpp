#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// A theme or an icon pack is hundreds of files: deleting them where the menu is
// drawn stopped it for seconds. The folder is moved aside, which is instant, and
// a worker empties that place; what it leaves half done, the next time.
namespace switchu::discard {

inline constexpr const char* kTrash = "sdmc:/config/SwitchU/.trash";

// True when it is no longer there.
inline bool folder(const std::string& path, const std::string& trash = kTrash) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (path.empty()) return false;
    fs::create_directories(trash, ec);
    fs::rename(path, trash + "/" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()), ec);
    if (ec) { // a file of it still open: the slow way, what can be deleted
        ec.clear();
        fs::remove_all(path, ec);
    }
    return !fs::exists(path, ec) && !ec;
}

inline void empty(const std::atomic<bool>& stop, const std::string& trash = kTrash) {
    namespace fs = std::filesystem;
    for (bool deleted = true; deleted && !stop;) { // again, for what came meanwhile
        deleted = false;
        std::error_code ec;
        std::vector<fs::path> found;
        for (fs::recursive_directory_iterator it(trash, ec), end; !ec && it != end; it.increment(ec))
            found.push_back(it->path());
        for (auto at = found.rbegin(); at != found.rend() && !stop; ++at) // the files before their folder
            deleted = fs::remove(*at, ec) || deleted;
    }
}

} // namespace switchu::discard

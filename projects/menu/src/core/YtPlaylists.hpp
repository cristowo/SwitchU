#pragma once

#include <switube/playlist_key.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

// The YouTube playlists saved on the SD, as our module files them
// (projects/music/module/playlists.hpp): "<name>.link" holds a browse ID, a
// title and its first song; "<name>.json" the songs of a queue. The menu only
// reads them: what can be pinned on HOME, and which pins still exist.
namespace switchu::ytlists {

struct Playlist {
    std::string key; // playlist_key.hpp
    std::string title;
    std::string firstSong; // its picture is the cover (empty: not known yet)
};

/// `whole` tells whether what is missing here really is gone.
inline std::vector<Playlist> read(const std::filesystem::path& directory, bool& whole) {
    std::vector<Playlist> result;
    std::error_code error;
    std::filesystem::directory_iterator entry(directory, error), end;
    whole = !error;
    for (; !error && entry != end; entry.increment(error)) {
        const auto& path = entry->path();
        const bool link = path.extension() == ".link";
        if (!link && path.extension() != ".json") continue;
        Playlist item;
        item.title = path.stem().string();
        std::ifstream file(path);
        if (link) {
            std::string title;
            std::getline(file, item.key);
            if (std::getline(file, title) && !title.empty()) item.title = std::move(title);
            std::getline(file, item.firstSong);
        } else {
            item.key = std::string(switube::kQueueKey) + item.title;
            // [["<id>","<title>",...],...]: an ID has no quotes to escape.
            std::string start(32, '\0');
            file.read(start.data(), static_cast<std::streamsize>(start.size()));
            const auto open = start.find('"');
            const auto close = open == start.npos ? open : start.find('"', open + 1);
            if (close != start.npos) item.firstSong = start.substr(open + 1, close - open - 1);
        }
        if (item.key.empty()) { // being written
            whole = false;
            continue;
        }
        result.push_back(std::move(item));
    }
    if (error) whole = false;
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.title < b.title; });
    return result;
}

/// Where that song's picture is (4:3, its cover in the middle); none for a file on the SD.
inline std::string coverUrl(const std::string& song) {
    return song.size() == 11 && song.find(':') == song.npos
        ? "https://i.ytimg.com/vi/" + song + "/hqdefault.jpg" : std::string();
}

} // namespace switchu::ytlists

#pragma once

#include "track.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <fstream>
#include <nlohmann/json.hpp>

namespace switube::playlists {
namespace fs = std::filesystem;

inline bool validName(std::string_view name) {
    return !name.empty() && name.size() <= 60 && name.front() != '.' &&
        name.back() != '.' && name.back() != ' ' &&
        name.find_first_of("/\\:*?\"<>|") == name.npos &&
        std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; });
}

// A title as shown: one line, at most 60 bytes, whole UTF-8 characters.
inline std::string cleanTitle(std::string name) {
    for (char& c : name)
        if (static_cast<unsigned char>(c) < 32) c = ' ';
    if (name.size() > 60) {
        size_t cut = 60;
        while (cut && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) --cut;
        name.resize(cut);
    }
    while (!name.empty() && name.back() == ' ') name.pop_back();
    while (!name.empty() && name.front() == ' ') name.erase(name.begin());
    return name.empty() ? "Playlist" : name;
}

// The file a title goes in. The console refuses names with symbols such as a
// star on the SD, so plain ASCII only; the title itself is kept in the file.
inline std::string fileName(const std::string& title) {
    std::string name;
    for (char c : cleanTitle(title)) {
        const auto byte = static_cast<unsigned char>(c);
        const bool ok = byte < 127 && std::string_view("/\\:*?\"<>|").find(c) == std::string_view::npos;
        if (ok) name += c;
        else if ((byte & 0xC0) != 0x80) name += ' '; // once per character
    }
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
    while (!name.empty() && (name.front() == ' ' || name.front() == '.')) name.erase(name.begin());
    return name.empty() ? "Playlist" : name;
}

// Saved queues are "<name>.json" (their songs); favourite online playlists
// "<name>.link": its browse ID, so it opens up to date, then its title (older
// files lack it: the name is the title). id empty: a queue.
// `album`, unused by playlists, holds the file's name without extension.
inline fs::path fileOf(const fs::path& directory, const YtTrack& item) {
    return directory / (item.album + (item.id.empty() ? ".json" : ".link"));
}

inline void writeLink(const fs::path& path, const std::string& id, const std::string& title) {
    std::ofstream out(path, std::ios::trunc);
    out << id << '\n' << title << '\n';
    out.close();
    if (!out) throw std::runtime_error("Could not save playlist");
}

inline std::vector<YtTrack> list(const fs::path& directory) {
    std::vector<YtTrack> result;
    if (!fs::exists(directory)) return result;
    for (const auto& entry : fs::directory_iterator(directory)) {
        const auto name = entry.path().stem().string();
        const auto extension = entry.path().extension();
        if ((extension != ".json" && extension != ".link") || !validName(name) || !entry.is_regular_file()) continue;
        YtTrack item;
        item.title = item.album = name;
        item.isPlaylist = true;
        if (extension == ".link") {
            std::ifstream in(entry.path());
            std::getline(in, item.id);
            if (item.id.empty()) continue;
            std::string title;
            if (std::getline(in, title) && !title.empty()) item.title = std::move(title);
        }
        result.push_back(std::move(item));
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.title < b.title; });
    return result;
}

inline void save(const fs::path& directory, const std::string& name, const std::vector<YtTrack>& tracks) {
    if (!validName(name)) throw std::runtime_error("Choose a different playlist name");
    if (tracks.empty()) throw std::runtime_error("Add songs to the queue first");
    fs::create_directories(directory);
    const auto path = directory / (name + ".json");
    if (fs::exists(path)) throw std::runtime_error("A playlist with that name already exists");
    const auto temp = directory / (name + ".tmp");
    std::ofstream out(temp, std::ios::trunc);
    out << '[';
    for (size_t i = 0; i < tracks.size(); ++i) {
        const auto& t = tracks[i];
        if (i) out << ',';
        out << nlohmann::json::array({t.id, t.title, t.artist, t.durationMs}).dump(
            -1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
    out << ']';
    out.close();
    if (!out) throw std::runtime_error("Could not save playlist");
    fs::rename(temp, path);
}

inline std::vector<YtTrack> load(const fs::path& directory, const std::string& name) {
    if (!validName(name)) throw std::runtime_error("Invalid playlist name");
    const auto path = directory / (name + ".json");
    if (fs::file_size(path) > 512 * 1024) throw std::runtime_error("Playlist too large");
    std::ifstream in(path);
    auto data = nlohmann::json::parse(in, nullptr, false);
    if (!data.is_array() || data.empty() || data.size() > 256) throw std::runtime_error("Invalid playlist");
    std::vector<YtTrack> result;
    for (const auto& row : data) {
        YtTrack t;
        t.id = row.at(0).get<std::string>();
        t.title = row.at(1).get<std::string>();
        t.artist = row.at(2).get<std::string>();
        t.durationMs = row.at(3).get<uint32_t>();
        result.push_back(std::move(t));
    }
    return result;
}

inline bool taken(const fs::path& directory, const std::string& name) {
    return fs::exists(directory / (name + ".json")) || fs::exists(directory / (name + ".link"));
}

// A favourite online playlist. Already there (the same ID): nothing to do.
inline void saveLink(const fs::path& directory, const std::string& title, const std::string& id) {
    fs::create_directories(directory);
    for (const auto& item : list(directory))
        if (item.id == id) return;
    const std::string base = fileName(title);
    std::string name = base;
    for (int n = 2; taken(directory, name); ++n) name = base + " (" + std::to_string(n) + ")";
    writeLink(directory / (name + ".link"), id, cleanTitle(title));
}

inline void rename(const fs::path& directory, const YtTrack& item, const std::string& wanted) {
    if (!item.id.empty()) { // its title is in the file, which stays where it is
        writeLink(fileOf(directory, item), item.id, cleanTitle(wanted));
        return;
    }
    const std::string name = fileName(wanted);
    if (name == item.album) return;
    if (taken(directory, name)) throw std::runtime_error("A playlist with that name already exists");
    YtTrack to = item;
    to.album = name;
    fs::rename(fileOf(directory, item), fileOf(directory, to));
}

inline void remove(const fs::path& directory, const YtTrack& item) {
    fs::remove(fileOf(directory, item));
}

// A link's browse ID: "...list=<id>&...", ".../browse/<id>", or the ID alone.
inline std::string linkId(std::string_view text) {
    auto cut = [&](size_t from) {
        size_t end = from;
        while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '_' || text[end] == '-')) ++end;
        return std::string(text.substr(from, end - from));
    };
    std::string id;
    if (const size_t at = text.find("list="); at != text.npos) id = cut(at + 5);
    else if (const size_t at = text.find("/browse/"); at != text.npos) id = cut(at + 8);
    else id = cut(text.find_first_not_of(" \t") == text.npos ? text.size() : text.find_first_not_of(" \t"));
    if (id.size() < 10) return {};
    return id.starts_with("VL") || id.starts_with("MPRE") ? id : "VL" + id;
}

// links.txt on the SD: links pasted from a computer ("name | link", or the
// link alone) become favourites, then the file is emptied (its help stays).
inline void importLinks(const fs::path& directory, const fs::path& file) {
    static constexpr const char* help =
        "# Paste YouTube Music playlist links here, one per line (\"Name | link\", or just the link).\n"
        "# Pega aqui enlaces de playlists de YouTube Music, uno por linea (\"Nombre | enlace\", o solo el enlace).\n"
        "# SwitchU adds them to Playlists the next time you open it, then empties this file.\n"
        "# SwitchU las agrega a Playlists la proxima vez que la abras y vacia este archivo.\n";
    std::vector<std::pair<std::string, std::string>> found; // name, id
    {
        std::ifstream in(file);
        if (!in) {
            fs::create_directories(file.parent_path());
            std::ofstream(file) << help;
            return;
        }
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line.front() == '#') continue;
            const size_t bar = line.find('|');
            const std::string id = linkId(bar == line.npos ? std::string_view(line) : std::string_view(line).substr(bar + 1));
            if (id.empty()) continue;
            found.emplace_back(bar == line.npos ? std::string("Linked playlist") : line.substr(0, bar), id);
        }
    }
    if (found.empty()) return;
    for (const auto& [name, id] : found) saveLink(directory, name, id);
    std::ofstream(file, std::ios::trunc) << help;
}
}

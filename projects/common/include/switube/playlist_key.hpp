#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

// How the menu and its YouTube module call a playlist: an online one by its
// browse ID ("VLPL..."), a saved queue by its file ("file:Rock").
namespace switube {

inline constexpr std::string_view kQueueKey = "file:";

// What fits in the status (as its album) to tell which one plays, and in the
// names of its files on HOME. Never empty.
inline std::string playlistMark(std::string_view key) {
    std::uint64_t hash = 14695981039346656037ull; // FNV-1a
    for (const char c : key) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    char text[24];
    std::snprintf(text, sizeof(text), "pl%016llx", static_cast<unsigned long long>(hash));
    return text;
}

namespace playlists {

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

} // namespace playlists
} // namespace switube

// The YouTube module's playlist links (links.txt) and the names it files them under.
#include "playlists.hpp"

#include <cassert>

namespace pl = switube::playlists;

int main() {
    assert(pl::linkId("https://music.youtube.com/playlist?list=PLabcdefghij_-12&si=xyz") == "VLPLabcdefghij_-12");
    assert(pl::linkId("  RDCLAK5uy_abcdefghij") == "VLRDCLAK5uy_abcdefghij");
    assert(pl::linkId("https://music.youtube.com/browse/MPREb_abcdefghij") == "MPREb_abcdefghij");
    assert(pl::linkId("VLPLabcdefghij") == "VLPLabcdefghij");
    assert(pl::linkId("https://music.youtube.com/watch?v=dQw4w9WgXcQ").empty()); // a song, not a list
    assert(pl::linkId("hello").empty());

    assert(pl::fileName("Rock: 80s / 90s?") == "Rock  80s   90s");
    assert(pl::fileName("  ..  ") == "Playlist");
    const std::string longName(70, 'a');
    assert(pl::fileName(longName).size() == 60);
    // Titles: cut at 60 bytes, never inside a UTF-8 character ("ñ" is 2 bytes).
    std::string accents = "a";
    for (int i = 0; i < 40; ++i) accents += "\xC3\xB1";
    assert(pl::cleanTitle(accents).size() == 59);
    assert(pl::fileName(accents) == "a");
    assert(pl::fileName("\xE2\x98\x85\xE2\x98\x85") == "Playlist"); // symbols only

    // The title the console refused as a file name: kept whole, in a plain file.
    const auto dir = std::filesystem::temp_directory_path() / "switchu_playlists_test";
    std::filesystem::remove_all(dir);
    const std::string star = "\xE2\x98\x85 Bloque Depresivo + Chico Trujillo \xC2\xB7 50-64 / 64+";
    const std::string heart = "\xE2\x99\xA5 Bloque Depresivo + Chico Trujillo \xC2\xB7 50-64 / 64+";
    pl::saveLink(dir, star, "VLPLone4567890");
    pl::saveLink(dir, star, "VLPLone4567890");  // again: nothing
    pl::saveLink(dir, heart, "VLPLtwo4567890"); // same plain name: its own file
    { std::ofstream(dir / "Old one.link") << "VLPLold4567890\n"; } // saved before titles
    for (const auto& f : std::filesystem::directory_iterator(dir))
        for (unsigned char c : f.path().filename().string()) assert(c >= 32 && c < 127);
    auto find = [&](const std::string& id) {
        for (const auto& p : pl::list(dir)) if (p.id == id) return p;
        assert(false); return switube::YtTrack{};
    };
    assert(pl::list(dir).size() == 3);
    assert(find("VLPLone4567890").title == star && find("VLPLtwo4567890").title == heart);
    assert(find("VLPLold4567890").title == "Old one");
    pl::rename(dir, find("VLPLold4567890"), "\xE2\x98\x85 / ni\xC3\xB1o");
    assert(find("VLPLold4567890").title == "\xE2\x98\x85 / ni\xC3\xB1o");
    pl::remove(dir, find("VLPLone4567890"));
    assert(pl::list(dir).size() == 2 && find("VLPLtwo4567890").title == heart);
    std::filesystem::remove_all(dir);
    return 0;
}

// The YouTube module's playlist links (links.txt) and the names it files them under.
#include "playlists.hpp"
#include "core/YtPlaylists.hpp"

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
    // Its first song: kept through a rename, written only when it changes.
    pl::noteFirstSong(dir, "VLPLold4567890", "dQw4w9WgXcQ");
    pl::rename(dir, find("VLPLold4567890"), "Other");
    assert(find("VLPLold4567890").imageUrl == "dQw4w9WgXcQ" && find("VLPLold4567890").title == "Other");

    // What HOME reads of them, for its pins.
    pl::save(dir, "Rock 80", {{.id = "abcdefghijk", .title = "One [\"x\"]"}, {.id = "lmnopqrstuv", .title = "Two"}});
    bool whole = false;
    auto pins = switchu::ytlists::read(dir, whole);
    const auto pin = [&](const std::string& key) {
        for (const auto& p : pins) if (p.key == key) return p;
        assert(false); return switchu::ytlists::Playlist{};
    };
    assert(whole && pins.size() == 4);
    assert(pin("VLPLold4567890").firstSong == "dQw4w9WgXcQ" && pin("VLPLold4567890").title == "Other");
    assert(pin("file:Rock 80").firstSong == "abcdefghijk" && pin("file:Rock 80").title == "Rock 80");
    assert(pin("VLPLtwo4567890").firstSong.empty());
    { std::ofstream(dir / "Half.link"); } // being written: this reading says nothing of what is gone
    switchu::ytlists::read(dir, whole);
    assert(!whole);
    std::filesystem::remove(dir / "Half.link");
    switchu::ytlists::read(dir / "none", whole);
    assert(!whole);
    std::filesystem::remove(dir / "Rock 80.json");
    assert(switube::playlistMark("file:Rock 80").size() < 40);
    assert(switube::playlistMark("a") != switube::playlistMark("b"));

    pl::remove(dir, find("VLPLone4567890"));
    assert(pl::list(dir).size() == 2 && find("VLPLtwo4567890").title == heart);
    std::filesystem::remove_all(dir);
    return 0;
}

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
    // Cut at 60 bytes, never inside a UTF-8 character ("ñ" is 2 bytes).
    std::string accents;
    for (int i = 0; i < 40; ++i) accents += "\xC3\xB1";
    assert(pl::fileName(accents).size() == 60 && pl::validName(pl::fileName(accents)));
    return 0;
}

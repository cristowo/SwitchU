#include "core/LockMusic.hpp"
#include <cassert>
#include <initializer_list>

int main() {
    for (int source : {1, 2, 4})
        for (int start = 0; start < 8 * 8 * 8 * 8; ++start) {
            const LockMusicMasks before{start & 7, start >> 3 & 7, start >> 6 & 7, start >> 9};
            for (const auto mode : {LockMusic::Off, LockMusic::Hidden, LockMusic::Bars, LockMusic::Cover}) {
                const auto after = withLockMusic(before, source, mode);
                assert(lockMusicOf(after, source) == mode); // whatever it was before
                assert(!(after.hidden & (after.music | after.album) & source));
                for (int other : {1, 2, 4}) // and nothing of the others
                    if (other != source) assert(lockMusicOf(after, other) == lockMusicOf(before, other));
            }
        }
    assert(lockMusicOf({0, 0, 0, 2}, 2) == LockMusic::Bars); // with the screen off, it plays there too
    assert(lockMusicOf({0, 2, 0, 0}, 2) == LockMusic::Off);  // a cover alone plays nothing
}

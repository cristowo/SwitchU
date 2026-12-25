#pragma once

// What the lock screen does with each source of music (kMusicSource*): one
// choice for each, kept as bits in the config's masks.
enum class LockMusic : int { Off, Hidden, Bars, Cover };

struct LockMusicMasks {
    int music = 0;     // it plays, with its bars and its name
    int album = 0;     // and its cover in the middle
    int hidden = 0;    // it plays, with nothing on screen
    int screenOff = 0; // it goes on with the screen off, so on the lock screen too
};

constexpr LockMusic lockMusicOf(const LockMusicMasks& masks, int source) {
    if (masks.hidden & source) return LockMusic::Hidden;
    if (!((masks.music | masks.screenOff) & source)) return LockMusic::Off;
    return masks.album & source ? LockMusic::Cover : LockMusic::Bars;
}

constexpr LockMusicMasks withLockMusic(LockMusicMasks masks, int source, LockMusic mode) {
    const auto set = [source](int& mask, bool on) { mask = on ? mask | source : mask & ~source; };
    set(masks.music, mode == LockMusic::Bars || mode == LockMusic::Cover);
    set(masks.album, mode == LockMusic::Cover);
    set(masks.hidden, mode == LockMusic::Hidden);
    if (mode == LockMusic::Off) set(masks.screenOff, false);
    return masks;
}

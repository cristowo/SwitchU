#pragma once
// A user's friends and play, as the console already keeps them: the friends
// service's own cache and pdm. Only downloadTitleInfo, findByFriendCode and
// sendFriendRequest go to Nintendo's servers. Ported from CardsNX's FriendStore
// (GPL-3.0, like SwitchU).

#include <switch.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct FriendEntry {
    std::string nickname;
    std::uint64_t networkId = 0;   // the friend's Nintendo Account id
    std::uint32_t status = 0;      // 0 offline, 1 online, 2 playing online
    std::int64_t lastOnline = 0;   // POSIX seconds, 0 if unknown
    bool favourite = false;
    std::vector<std::uint8_t> avatar; // JPEG from the cache, may be empty
};

// Online first, then favourites, then by name. Empty on failure (rc says why).
std::vector<FriendEntry> loadFriends(AccountUid uid, Result& rc);

struct PlayRecord {
    std::uint64_t titleId = 0;
    std::uint64_t minutes = 0;
    std::uint64_t seconds = 0;     // yours only (pdm)
    std::uint32_t launches = 0;
    std::int64_t lastPlayed = 0;   // POSIX seconds, 0 if unknown
    bool haveTime = false;
};

// "SW-1234-5678-9012", empty when the account has none; nullopt when the
// console didn't answer.
std::optional<std::string> loadFriendCode(AccountUid uid);
// Everything this user played on this console, most recent first: the
// installed software (as CardsNX: pdm's "recently played" comes back empty
// here) plus whatever that list does give.
// `read` (optional): false when the console didn't answer, rather than no play.
std::vector<PlayRecord> loadMyPlayHistory(AccountUid uid, const std::vector<std::uint64_t>& installed,
                                          bool* read = nullptr);
// What a friend shares of their play, as cached (often nothing).
std::vector<PlayRecord> loadFriendPlayLog(AccountUid uid, std::uint64_t networkId, Result& rc);

// Games that aren't on this console (a friend's): ask ns to download their
// name and icon, as Nintendo's user page does, into SwitchU's control cache.
// Needs the internet. Returns how many it got.
int downloadTitleInfo(const std::vector<std::uint64_t>& titleIds);

// Add friend. Who has this friend code (12 digits, any punctuation):
// LibnxError_BadInput if it isn't a code, LibnxError_NotFound if nobody has it.
Result findByFriendCode(AccountUid uid, const std::string& code, std::uint64_t& networkId,
                        std::string& nickname);
Result sendFriendRequest(AccountUid uid, std::uint64_t networkId);

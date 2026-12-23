#include "FriendStore.hpp"
#include "core/DebugLog.hpp"

#include <switchu/control_cache.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <strings.h>

// libnx opens IFriendService but doesn't wrap the list calls. Layouts are from
// Ryujinx.Horizon (Sdk/Friends/Detail): FriendImpl 0x200, UserPresenceImpl 0xE0.
//   10101 GetFriendList(Uid, SizedFriendFilter, u64 pid_placeholder, s32 offset, pid)
//   10110 GetFriendProfileImage(Uid, u64 nsa_id) -> s32 size, out jpeg
//   20102 GetFriendDetailedInfo(Uid, nsa id) -> FriendDetailedInfoImpl (0x800)
namespace {

struct UserPresence {
    AccountUid uid;
    s64 lastOnline;
    u32 status;
    u8 samePresenceGroup;
    u8 pad[3];
    u8 appKeyValue[0xC0];
};
static_assert(sizeof(UserPresence) == 0xE0);

struct FriendImpl {
    AccountUid uid;
    u64 networkId;
    char nickname[0x21];
    u8 pad[7];
    UserPresence presence;
    u8 favourite;
    u8 isNew;
    u8 unknown[6];
    u8 valid;
    u8 reserved[0x200 - 0x129];
};
static_assert(sizeof(FriendImpl) == 0x200);
static_assert(offsetof(FriendImpl, presence) == 0x40);

constexpr int kMaxFriends = 300;

struct FriendsSession {
    Result rc;
    FriendsSession() {
        rc = friendsInitialize(FriendsServiceType_Administrator);
        if (R_FAILED(rc)) rc = friendsInitialize(FriendsServiceType_System);
    }
    ~FriendsSession() {
        if (R_SUCCEEDED(rc)) friendsExit();
    }
    Service* s() { return friendsGetServiceSession_IFriendsService(); }
};

// GetFriendList's in-raw order isn't confirmed (Ryujinx implies alignment
// order with the offset last, yuzu reads the offset first), so try both.
Result getFriendList(Service* s, AccountUid uid, FriendImpl* list, s32& count, bool offsetFirst) {
    count = 0;
    if (!offsetFirst) {
        struct { AccountUid uid; u8 filter[0x10]; u64 pidPlaceholder; s32 offset; u32 pad; }
            in{uid, {}, 0, 0, 0};
        return serviceDispatchInOut(s, 10101, in, count,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{list, sizeof(FriendImpl) * kMaxFriends}},
            .in_send_pid = true);
    }
    struct { s32 offset; u32 pad; AccountUid uid; u8 filter[0x10]; u64 pidPlaceholder; }
        in{0, 0, uid, {}, 0};
    return serviceDispatchInOut(s, 10101, in, count,
        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
        .buffers = {{list, sizeof(FriendImpl) * kMaxFriends}},
        .in_send_pid = true);
}

// Play log entries are found by their game id (0x0100...000), each assumed to be
// {u64 id, s32 play count, s32 minutes, s64 first played, s64 last played}.
std::vector<PlayRecord> scanPlayLog(const u8* data, size_t size) {
    std::vector<PlayRecord> out;
    const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
    auto plausible = [now](std::int64_t t) { return t > 1488326400 && t < now + 86400; }; // since 2017
    for (size_t o = 0; o + 8 <= size; o += 8) {
        u64 id;
        std::memcpy(&id, data + o, 8);
        if ((id >> 56) != 0x01 || (id & 0xFFF) != 0 || id < 0x0100000000010000ULL) continue;
        if (std::any_of(out.begin(), out.end(), [id](const PlayRecord& r) { return r.titleId == id; })) continue;
        PlayRecord r;
        r.titleId = id;
        if (o + 32 <= size) {
            u32 count, minutes;
            std::int64_t last;
            std::memcpy(&count, data + o + 8, 4);
            std::memcpy(&minutes, data + o + 12, 4);
            std::memcpy(&last, data + o + 24, 8);
            if (count < 1'000'000 && minutes < 10'000'000 && (count | minutes) != 0) {
                r.launches = count;
                r.minutes = minutes;
                r.haveTime = true;
            }
            if (plausible(last)) r.lastPlayed = last;
        }
        out.push_back(r);
    }
    return out;
}

std::int64_t posixOf(std::uint64_t t) {
    return t != 0 && t < 100'000'000ULL ? static_cast<std::int64_t>(t * 60) : static_cast<std::int64_t>(t);
}

void byRecent(std::vector<PlayRecord>& records) {
    std::sort(records.begin(), records.end(),
              [](const PlayRecord& a, const PlayRecord& b) { return a.lastPlayed > b.lastPlayed; });
}

// A name at p: 1..32 bytes of text ending in NUL.
bool nameAt(const u8* p, size_t avail, std::string& out) {
    size_t n = 0;
    while (n < avail && n < 0x21 && p[n]) {
        if (p[n] < 0x20 || p[n] == 0x7F) return false;
        ++n;
    }
    if (n == 0 || n >= 0x21 || n >= avail) return false;
    out.assign(reinterpret_cast<const char*>(p), n);
    return true;
}

} // namespace

std::vector<FriendEntry> loadFriends(AccountUid uid, Result& rc) {
    std::vector<FriendEntry> out;
    FriendsSession fs;
    rc = fs.rc;
    if (R_FAILED(rc)) {
        DebugLog::log("[friends] service unavailable rc=0x%X", rc);
        return out;
    }
    // 20100 GetFriendCount(Uid, SizedFriendFilter, u64 pid_placeholder, pid) -> s32
    struct { AccountUid uid; u8 filter[0x10]; u64 pidPlaceholder; } countIn{uid, {}, 0};
    s32 total = -1;
    serviceDispatchInOut(fs.s(), 20100, countIn, total, .in_send_pid = true);

    auto list = std::make_unique<FriendImpl[]>(kMaxFriends);
    s32 count = 0;
    rc = getFriendList(fs.s(), uid, list.get(), count, false);
    if (R_FAILED(rc) || (count == 0 && total > 0))
        rc = getFriendList(fs.s(), uid, list.get(), count, true);
    DebugLog::log("[friends] count %d, list %d rc=0x%X", total, count, rc);
    if (R_FAILED(rc)) return out;

    count = std::clamp(count, 0, kMaxFriends);
    auto image = std::make_unique<u8[]>(0x20000);
    for (s32 i = 0; i < count; ++i) {
        const FriendImpl& f = list[i];
        FriendEntry e;
        e.nickname.assign(f.nickname, std::find(f.nickname, f.nickname + sizeof(f.nickname), '\0'));
        e.networkId = f.networkId;
        e.status = f.presence.status;
        e.lastOnline = f.presence.lastOnline;
        e.favourite = f.favourite != 0;
        struct { AccountUid uid; u64 networkId; } imgIn{uid, f.networkId};
        s32 size = 0;
        const Result ri = serviceDispatchInOut(fs.s(), 10110, imgIn, size,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{image.get(), 0x20000}});
        if (R_SUCCEEDED(ri) && size > 0 && size <= 0x20000)
            e.avatar.assign(image.get(), image.get() + size);
        out.push_back(std::move(e));
    }
    std::stable_sort(out.begin(), out.end(), [](const FriendEntry& a, const FriendEntry& b) {
        if ((a.status != 0) != (b.status != 0)) return a.status != 0;
        if (a.favourite != b.favourite) return a.favourite;
        return strcasecmp(a.nickname.c_str(), b.nickname.c_str()) < 0;
    });
    return out;
}

std::optional<std::string> loadFriendCode(AccountUid uid) {
    FriendsSession fs;
    if (R_FAILED(fs.rc)) return std::nullopt;
    auto set = std::make_unique<FriendsUserSetting>();
    std::memset(set.get(), 0, sizeof(*set));
    const Result rc = friendsGetUserSetting(uid, set.get());
    DebugLog::log("[friends] own code rc=0x%X", rc);
    if (R_FAILED(rc)) return std::nullopt;
    std::string digits;
    for (const char* c = set->friend_code; c < set->friend_code + sizeof(set->friend_code) && *c; ++c)
        if (*c >= '0' && *c <= '9') digits += *c;
    if (digits.size() != 12) return std::string();
    return "SW-" + digits.substr(0, 4) + "-" + digits.substr(4, 4) + "-" + digits.substr(8, 4);
}

std::vector<PlayRecord> loadMyPlayHistory(AccountUid uid, const std::vector<std::uint64_t>& installed,
                                          bool* read) {
    std::vector<PlayRecord> out;
    if (read) *read = false;
    const Result rc = pdmqryInitialize();
    if (R_FAILED(rc)) {
        DebugLog::log("[social] pdm:qry unavailable rc=0x%X", rc);
        return out;
    }
    std::vector<u64> ids = installed;
    std::vector<u64> recent(1024);
    s32 total = 0;
    const Result rrc = pdmqryQueryRecentlyPlayedApplication(uid, false, recent.data(),
                                                            static_cast<s32>(recent.size()), &total);
    if (R_SUCCEEDED(rrc))
        for (s32 i = 0; i < total && i < static_cast<s32>(recent.size()); ++i)
            if (std::find(ids.begin(), ids.end(), recent[(size_t)i]) == ids.end()) ids.push_back(recent[(size_t)i]);
    // The recent list is gone from newer systems, so each software's own query
    // tells whether pdm is there: a refusal of its own is an answer too.
    bool answered = ids.empty() || R_SUCCEEDED(rrc);
    Result refused = 0;
    for (const u64 id : ids) {
        PdmPlayStatistics st{};
        const Result qrc = pdmqryQueryPlayStatisticsByApplicationIdAndUserAccountId(id, uid, false, &st);
        if (R_SUCCEEDED(qrc) || (R_MODULE(qrc) != Module_Kernel && R_MODULE(qrc) != Module_Libnx)) answered = true;
        if (R_FAILED(qrc)) {
            refused = qrc;
            continue;
        }
        if (st.total_launches == 0 && st.playtime == 0) continue;
        PlayRecord r;
        r.titleId = id;
        r.seconds = st.playtime / 1'000'000'000ULL;
        r.minutes = r.seconds / 60;
        r.launches = st.total_launches;
        r.lastPlayed = posixOf(st.last_timestamp_user);
        r.haveTime = true;
        out.push_back(r);
    }
    pdmqryExit();
    if (read) *read = answered;
    DebugLog::log("[social] play history: %zu played of %zu (recent rc=0x%X total=%d, refused rc=0x%X)",
                  out.size(), ids.size(), rrc, total, refused);
    byRecent(out);
    return out;
}

std::vector<PlayRecord> loadFriendPlayLog(AccountUid uid, std::uint64_t networkId, Result& rc) {
    std::vector<PlayRecord> out;
    FriendsSession fs;
    rc = fs.rc;
    if (R_FAILED(rc)) return out;
    auto buf = std::make_unique<u8[]>(0x800);
    std::memset(buf.get(), 0, 0x800);
    struct { AccountUid uid; u64 networkId; } in{uid, networkId};
    rc = serviceDispatchIn(fs.s(), 20102, in,
        .buffer_attrs = {SfBufferAttr_HipcPointer | SfBufferAttr_Out | SfBufferAttr_FixedSize},
        .buffers = {{buf.get(), 0x800}});
    if (R_SUCCEEDED(rc)) {
        out = scanPlayLog(buf.get(), 0x800);
        // ponytail: the reply's layout is guessed (as CardsNX); the raw rows go
        // to the log to check it against what the user page shows. Drop once known.
        for (size_t o = 0; o < 0x800; o += 32) {
            const u8* p = buf.get() + o;
            if (std::all_of(p, p + 32, [](u8 b) { return b == 0; })) continue;
            char hex[65];
            for (int i = 0; i < 32; ++i) std::snprintf(hex + i * 2, 3, "%02X", p[i]);
            DebugLog::log("[friends] raw %016lX +%03zX %s", static_cast<unsigned long>(networkId), o, hex);
        }
    }
    DebugLog::log("[friends] detailed info %016lX rc=0x%X games=%zu",
                  static_cast<unsigned long>(networkId), rc, out.size());
    byRecent(out);
    return out;
}

Result findByFriendCode(AccountUid uid, const std::string& typed, std::uint64_t& networkId,
                        std::string& nickname) {
    networkId = 0;
    nickname.clear();
    std::string d;
    for (char c : typed)
        if (c >= '0' && c <= '9') d += c;
    if (d.size() != 12) return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    FriendsSession fs;
    if (R_FAILED(fs.rc)) return fs.rc;
    const std::string code = "SW-" + d.substr(0, 4) + "-" + d.substr(4, 4) + "-" + d.substr(8, 4);
    // 30500 GetProfileExtraFromFriendCode(FriendCode, Uid) -> ProfileExtraImpl (0x400, pointer)
    struct { char code[0x20]; AccountUid uid; } in{};
    std::memcpy(in.code, code.c_str(), std::min(code.size(), sizeof(in.code) - 1));
    in.uid = uid;
    auto buf = std::make_unique<u8[]>(0x400);
    std::memset(buf.get(), 0, 0x400);
    const Result rc = serviceDispatchIn(fs.s(), 30500, in,
        .buffer_attrs = {SfBufferAttr_HipcPointer | SfBufferAttr_Out | SfBufferAttr_FixedSize},
        .buffers = {{buf.get(), 0x400}});
    DebugLog::log("[friends] lookup '%s' rc=0x%X", code.c_str(), rc);
    if (R_FAILED(rc)) return rc;
    std::memcpy(&networkId, buf.get(), 8);
    for (size_t o = 8; o <= 0x40 && nickname.empty(); o += 8) nameAt(buf.get() + o, 0x400 - o, nickname);
    return networkId != 0 ? 0 : MAKERESULT(Module_Libnx, LibnxError_NotFound);
}

Result sendFriendRequest(AccountUid uid, std::uint64_t networkId) {
    FriendsSession fs;
    if (R_FAILED(fs.rc)) return fs.rc;
    // 30200 SendFriendRequest(RequestType, Uid, nsa id). The RequestType values
    // aren't public: 2 is thought to be "by friend code", the others are tried
    // only if the server refuses it (as CardsNX).
    Result rc = 0;
    for (u32 type : {2u, 1u, 3u, 4u}) {
        struct { u32 type; u32 pad; AccountUid uid; u64 networkId; } in{type, 0, uid, networkId};
        rc = serviceDispatchIn(fs.s(), 30200, in);
        DebugLog::log("[friends] send request type=%u rc=0x%X", type, rc);
        if (R_SUCCEEDED(rc)) break;
    }
    return rc;
}

int downloadTitleInfo(const std::vector<std::uint64_t>& titleIds) {
    if (titleIds.empty() || R_FAILED(nifmInitialize(NifmServiceType_User))) return 0;
    // ns only downloads for a program whose own internet request was accepted.
    NifmRequest request{};
    Result nrc = nifmCreateRequest(&request, true);
    if (R_SUCCEEDED(nrc)) nrc = nifmRequestSubmitAndWait(&request);
    if (R_SUCCEEDED(nrc)) nrc = nifmGetResult(&request);
    DebugLog::log("[friends] internet request rc=0x%X accepted=%d", nrc,
                  nifmIsAnyInternetRequestAccepted(nifmGetClientId()) ? 1 : 0);
    auto data = std::make_unique<NsApplicationControlData>();
    int got = 0;
    for (const std::uint64_t id : titleIds) {
        AsyncResult async{};
        Result rc = nsRequestDownloadApplicationControlData(&async, id);
        if (R_SUCCEEDED(rc)) {
            rc = asyncResultWait(&async, 15'000'000'000ULL);
            if (R_SUCCEEDED(rc)) rc = asyncResultGet(&async);
            asyncResultClose(&async);
        }
        u64 size = 0;
        if (R_SUCCEEDED(rc))
            rc = nsGetApplicationControlData(NsApplicationControlSource_Storage, id, data.get(), sizeof(*data), &size);
        const bool ok = R_SUCCEEDED(rc) && size > 0 && switchu::control_cache::writeFromControlData(id, *data, size);
        got += ok;
        DebugLog::log("[friends] title info %016lX rc=0x%X size=%lu %s", static_cast<unsigned long>(id), rc,
                      static_cast<unsigned long>(size), ok ? "saved" : "missing");
    }
    nifmRequestClose(&request);
    nifmExit();
    return got;
}

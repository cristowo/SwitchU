#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace switchu::folders {

inline constexpr int kFolderStyleClassic = 0;
inline constexpr int kFolderStyleSimple = 1;
inline constexpr int kFolderStyleMinimal = 2;
inline constexpr int kFolderStyleTab = 3;
inline constexpr int kFolderStyleRing = 4;
inline constexpr int kFolderStyleManila = 5;
inline constexpr int kFolderStyleLabel = 6;
inline constexpr int kFolderStyleCase = 7;
inline constexpr int kFolderStyleCount = 8;
inline constexpr int kDefaultFolderStyle = kFolderStyleClassic;
inline constexpr int kMaxFolderPages = 8;

inline bool folderStyleSupportsCover(int styleIndex) {
    return styleIndex != kFolderStyleClassic && styleIndex != kFolderStyleCase;
}

inline bool folderShouldShowCover(int styleIndex, bool showCover) {
    return showCover && folderStyleSupportsCover(styleIndex);
}

struct Folder {
    std::uint32_t id = 0;
    std::string name;
    std::vector<std::uint64_t> titleIds;
    int colorIndex = 0;
    // Grid inside the folder; 0×0 follows HOME's grid.
    int columns = 0;
    int rows = 0;
    int pageCount = 1;
    // When true and the folder has a custom hero, always use that hero while
    // the folder is open (titles keep icons/posters/logos).
    bool overrideTitleHeroes = false;
    // Draw the folder's SteamGridDB logo as its face instead of covers + name.
    bool logoFace = false;

    std::size_t titleCount() const;
};

inline std::uint64_t firstCoverTitleId(const Folder& folder) {
    for (const std::uint64_t titleId : folder.titleIds) {
        if (titleId != 0)
            return titleId;
    }
    return 0;
}

class FolderStore final {
public:
    static constexpr const char* kPath = "sdmc:/config/SwitchU/folders.json";
    static constexpr const char* kTempPath = "sdmc:/config/SwitchU/folders.tmp";
    static constexpr const char* kBackupPath = "sdmc:/config/SwitchU/folders.bak";

    bool load();
    bool save() const;

    const std::vector<Folder>& all() const { return m_folders; }
    Folder* find(std::uint32_t id);
    const Folder* find(std::uint32_t id) const;
    std::uint32_t create(std::string name);
    bool rename(std::uint32_t id, std::string name);
    bool remove(std::uint32_t id);
    bool addTitle(std::uint32_t folderId, std::uint64_t titleId);
    bool placeTitle(std::uint32_t folderId, std::uint64_t titleId, std::size_t index);
    bool removeTitle(std::uint32_t folderId, std::uint64_t titleId);
    bool setColorIndex(std::uint32_t folderId, int colorIndex);
    // HOME's grid, for folders that follow it.
    void setHomeGrid(int columns, int rows) { m_homeColumns = columns; m_homeRows = rows; }
    // Columns × rows a folder shows: its own or HOME's, grown when its
    // titles would not fit in kMaxFolderPages pages.
    std::pair<int, int> gridFor(const Folder& folder) const;
    std::size_t capacity(const Folder& folder) const;
    // 0×0 (follow HOME) always fits; a fixed grid must hold every title.
    bool fitsGrid(const Folder& folder, int columns, int rows) const;
    bool setGrid(std::uint32_t folderId, int columns, int rows);
    bool setPageCount(std::uint32_t folderId, int pages);
    bool setOverrideTitleHeroes(std::uint32_t folderId, bool overrideTitleHeroes);
    std::uint32_t folderForTitle(std::uint64_t titleId) const;

private:
    static std::string normalizedName(std::string name);
    std::vector<Folder> m_folders;
    std::uint32_t m_nextId = 1;
    int m_homeColumns = 5;
    int m_homeRows = 3;
};

} // namespace switchu::folders

#include "WidgetStore.hpp"

#include "DebugLog.hpp"
#include "widgets/FolderPalette.hpp"
#include <switchu/sd_commit.hpp>
#include <switch.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <mutex>
#include <fstream>
#include <system_error>

namespace switchu::widgets {
namespace {

bool isSafeAssetReference(const std::string& value) {
    if (value.empty()) return true;
    if (value.find("..") != std::string::npos || value.find('\\') != std::string::npos)
        return false;
    return value.rfind("theme:", 0) == 0 || value.rfind("widget:", 0) == 0 || value.rfind("lilypad:", 0) == 0;
}

// Whatever a file or a screen gives, inside what the tiles can draw.
void sanitize(Widget& widget) {
    widget.size = validatedSize(widget.type, widget.size, AppLayoutMode::Grid);
    widget.refreshSeconds = std::clamp(widget.refreshSeconds, 10, 86400);
    if (widget.style < 0 || widget.style >= styleCount(widget.type)) widget.style = 0;
    if (widget.text.size() > kMaxWidgetText) {
        std::size_t end = kMaxWidgetText; // not in the middle of a character
        while (end > 0 && (static_cast<unsigned char>(widget.text[end]) & 0xC0) == 0x80) --end;
        widget.text.resize(end);
    }
    const auto within = [](float value, float low, float high, float otherwise) {
        return std::isfinite(value) ? std::clamp(value, low, high) : otherwise;
    };
    if (widget.border != kPinNoBorder) widget.border = folders::sanitizeColorIndex(widget.border);
    widget.zoom = within(widget.zoom, 1.f, 3.f, 1.f);
    widget.focusX = within(widget.focusX, 0.f, 1.f, 0.5f);
    widget.focusY = within(widget.focusY, 0.f, 1.f, 0.5f);
}

} // namespace

bool WidgetStore::load() {
    m_widgets.clear();
    m_recent = {};
    m_nextId = 1;

    std::ifstream file(kPath);
    if (!file.is_open()) {
        DebugLog::log("[widgets] no store yet");
        return true;
    }

    nlohmann::json root;
    try {
        file >> root;
    } catch (const std::exception& error) {
        DebugLog::log("[widgets] parse failed: %s", error.what());
        return false;
    }

    const auto items = root.find("widgets");
    if (items != root.end() && items->is_array()) {
        for (const auto& item : *items) {
            if (!item.is_object()) continue;
            Widget widget;
            WidgetType type;
            try {
                widget.id = item.value("id", 0u);
                const std::string key = item.value("type", std::string());
                if (!parseType(key, type)) continue;
                widget.type = type;
                widget.size.columns = item.value("columns", 1);
                widget.size.rows = item.value("rows", 1);
                widget.assetRef = item.value("asset", std::string());
                widget.refreshSeconds = item.value("refreshSeconds", 60);
                // "Recent playtime" was a widget of its own: now the card
                // style of the last game's.
                widget.style = item.value("style", key == "recent_playtime"
                    ? static_cast<int>(RecentStyle::Card) : 0);
                widget.text = item.value("text", std::string());
                widget.date = item.value("date", 0);
                widget.gameId = item.value("gameId", std::uint64_t{0});
                widget.fill = item.value("fill", false);
                widget.zoom = item.value("zoom", 1.f);
                widget.focusX = item.value("focusX", 0.5f);
                widget.focusY = item.value("focusY", 0.5f);
                widget.logo = item.value("logo", false);
                const auto art = item.value("art", std::vector<int>{});
                for (std::size_t i = 0; i < widget.art.size() && i < art.size(); ++i)
                    if (art[i] > 0 && art[i] <= static_cast<int>(PhotoArt::Poster))
                        widget.art[i] = static_cast<PhotoArt>(art[i]);
                widget.border = item.value("border", type == WidgetType::ImagePin ? kFrameWood : kPinWhite);
                widget.launch = item.value("launch", true);
                widget.launchId = item.value("launchId", std::uint64_t{0});
            } catch (...) {
                continue;
            }
            if (widget.id == 0 || find(widget.id) || !isSafeAssetReference(widget.assetRef))
                continue;
            sanitize(widget);
            m_nextId = std::max(m_nextId, widget.id + 1);
            m_widgets.push_back(std::move(widget));
        }
    }

    const auto activity = root.find("recentActivity");
    if (activity != root.end() && activity->is_object()) {
        try {
            m_recent.titleId = activity->value("titleId", std::uint64_t{0});
            m_recent.title = activity->value("title", std::string());
            m_recent.launchedAt = activity->value("launchedAt", std::int64_t{0});
            m_recent.sessionMeasuredAt = activity->value(
                "sessionMeasuredAt", m_recent.launchedAt);
            m_recent.recentSeconds = activity->value("recentSeconds", std::uint64_t{0});
            m_recent.totalSeconds = activity->value("totalSeconds", std::uint64_t{0});
        } catch (...) {
            m_recent = {};
        }
    }

    DebugLog::log("[widgets] loaded count=%d", static_cast<int>(m_widgets.size()));
    return true;
}

namespace {
std::atomic<std::uint64_t> g_saveSequence{0};
std::mutex g_writeMutex;
std::uint64_t g_writtenSequence = 0; // under g_writeMutex
} // namespace

bool WidgetStore::save(bool durable) const {
    return write(serialize(), durable, m_widgets.size(), ++g_saveSequence);
}

std::function<void()> WidgetStore::saveTask() const {
    return [text = serialize(), count = m_widgets.size(), sequence = ++g_saveSequence]() {
        if (!write(text, false, count, sequence))
            DebugLog::log("[widgets] recent activity could not be saved");
    };
}

std::string WidgetStore::serialize() const {
    nlohmann::json root;
    root["version"] = 1;
    root["widgets"] = nlohmann::json::array();
    for (const auto& widget : m_widgets) {
        root["widgets"].push_back({
            {"id", widget.id},
            {"type", typeKey(widget.type)},
            {"columns", widget.size.columns},
            {"rows", widget.size.rows},
            {"asset", widget.assetRef},
            {"refreshSeconds", widget.refreshSeconds},
            {"style", widget.style},
        });
        auto& item = root["widgets"].back();
        if (!widget.text.empty()) item["text"] = widget.text;
        if (widget.date != 0) item["date"] = widget.date;
        if (widget.type == WidgetType::ImagePin) {
            item["gameId"] = widget.gameId;
            item["fill"] = widget.fill;
            item["zoom"] = widget.zoom;
            item["focusX"] = widget.focusX;
            item["focusY"] = widget.focusY;
            item["logo"] = widget.logo;
            item["art"] = widget.art;
            item["border"] = widget.border;
            item["launchId"] = widget.launchId;
        }
        if (widget.type == WidgetType::Pin) {
            item["border"] = widget.border;
            item["launchId"] = widget.launchId;
        }
        if (!widget.launch) item["launch"] = false;
    }
    root["recentActivity"] = {
        {"titleId", m_recent.titleId},
        {"title", m_recent.title},
        {"launchedAt", m_recent.launchedAt},
        {"sessionMeasuredAt", m_recent.sessionMeasuredAt},
        {"recentSeconds", m_recent.recentSeconds},
        {"totalSeconds", m_recent.totalSeconds},
    };

    // A name cut in the middle of a character must not stop the save.
    return root.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) + "\n";
}

bool WidgetStore::write(const std::string& text, bool durable, std::size_t count,
                        std::uint64_t sequence) {
    std::lock_guard lock(g_writeMutex);
    if (sequence < g_writtenSequence)
        return true; // a newer one is already on the SD
    g_writtenSequence = sequence;

    std::error_code ec;
    std::filesystem::create_directories("sdmc:/config/SwitchU/widgets", ec);
    ec.clear();
    std::filesystem::create_directories(kAssetRoot, ec);
    ec.clear();
    {
        std::ofstream file(kTempPath, std::ios::trunc);
        if (!file.is_open()) return false;
        file << text;
        file.flush();
        if (!file.good()) return false;
    }
    if (durable && !switchu::commitSdCard("widgets temp")) return false;

    const bool hadOriginal = std::filesystem::is_regular_file(kPath, ec) && !ec;
    ec.clear();
    if (hadOriginal) {
        std::filesystem::remove(kBackupPath, ec);
        ec.clear();
        std::filesystem::rename(kPath, kBackupPath, ec);
        if (ec) return false;
    }

    std::filesystem::rename(kTempPath, kPath, ec);
    if (ec) {
        if (hadOriginal) {
            std::error_code restoreError;
            std::filesystem::rename(kBackupPath, kPath, restoreError);
        }
        fsdevCommitDevice("sdmc");
        return false;
    }
    if (durable && !switchu::commitSdCard("widgets final")) {
        DebugLog::log("[widgets] final commit failed");
        std::filesystem::remove(kPath, ec);
        if (hadOriginal) {
            ec.clear();
            std::filesystem::rename(kBackupPath, kPath, ec);
        }
        fsdevCommitDevice("sdmc");
        return false;
    }
    if (hadOriginal) {
        std::filesystem::remove(kBackupPath, ec);
        if (durable)
            fsdevCommitDevice("sdmc");
    }
    DebugLog::log("[widgets] saved count=%d", static_cast<int>(count));
    return true;
}

Widget* WidgetStore::find(std::uint32_t id) {
    auto found = std::find_if(m_widgets.begin(), m_widgets.end(),
        [id](const Widget& widget) { return widget.id == id; });
    return found == m_widgets.end() ? nullptr : &*found;
}

const Widget* WidgetStore::find(std::uint32_t id) const {
    auto found = std::find_if(m_widgets.begin(), m_widgets.end(),
        [id](const Widget& widget) { return widget.id == id; });
    return found == m_widgets.end() ? nullptr : &*found;
}

std::uint32_t WidgetStore::create(Widget widget) {
    if (m_widgets.size() >= 64 || !isSafeAssetReference(widget.assetRef)) return 0;
    widget.id = m_nextId++;
    sanitize(widget);
    m_widgets.push_back(std::move(widget));
    return m_widgets.back().id;
}

bool WidgetStore::update(Widget widget) {
    Widget* current = find(widget.id);
    if (!current || !isSafeAssetReference(widget.assetRef)) return false;
    sanitize(widget);
    *current = std::move(widget);
    return true;
}

bool WidgetStore::remove(std::uint32_t id) {
    auto found = std::find_if(m_widgets.begin(), m_widgets.end(),
        [id](const Widget& widget) { return widget.id == id; });
    if (found == m_widgets.end()) return false;
    m_widgets.erase(found);
    return true;
}

void WidgetStore::recordLaunch(std::uint64_t titleId, std::string title,
                               std::int64_t launchedAt) {
    if (titleId == 0) return;
    if (m_recent.titleId != titleId)
        m_recent.totalSeconds = 0;
    m_recent.titleId = titleId;
    m_recent.title = std::move(title);
    m_recent.launchedAt = launchedAt;
    m_recent.sessionMeasuredAt = launchedAt;
    m_recent.recentSeconds = 0;
}

void WidgetStore::updateRecentDuration(std::int64_t now) {
    if (m_recent.sessionMeasuredAt <= 0 || now <= m_recent.sessionMeasuredAt) return;
    constexpr std::uint64_t kMaximumSessionSeconds = 7u * 24u * 60u * 60u;
    const std::uint64_t elapsed = std::min<std::uint64_t>(
        static_cast<std::uint64_t>(now - m_recent.sessionMeasuredAt),
        kMaximumSessionSeconds);
    m_recent.recentSeconds += elapsed;
    m_recent.totalSeconds += elapsed;
    // A session is measured once when SwitchU regains control. Resuming or
    // relaunching records a new measurement start.
    m_recent.sessionMeasuredAt = 0;
}

} // namespace switchu::widgets

#pragma once

#include "TabbedOverlayScreen.hpp"
#include "core/PlayMedals.hpp"

#include <nxui/core/Texture.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

// A profile's medals (from the profile view): the overall ones, then every
// game played with its time and medals. Read only.
class AchievementsScreen final : public TabbedOverlayScreen {
public:
    AchievementsScreen();

    void setProfile(std::string name, std::shared_ptr<nxui::Texture> avatar,
                    switchu::medals::Summary summary,
                    std::function<std::string(std::uint64_t)> gameName);

    // One medal as a row: earned, or how far along (shared with game options).
    static SettingItem medalRow(const switchu::medals::Medal& medal, std::uint64_t progress);

protected:
    void buildTabs() override;
    float overlayHeaderHeight() const override { return 118.f; }
    float overlayTabWidth() const override { return 240.f; }
    void drawOverlayHeader(nxui::Renderer& ren, const nxui::Rect& panel, float opacity) override;

private:
    std::string m_name;
    std::shared_ptr<nxui::Texture> m_avatar;
    switchu::medals::Summary m_summary;
    std::function<std::string(std::uint64_t)> m_gameName;
};

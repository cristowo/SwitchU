#pragma once

#include <nxui/widgets/GlassWidget.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/Theme.hpp>
#include "icons/PackGlyphs.hpp"

#include <string>

// HOME's top bar, beside the profile tile: what is playing, drawn like the 1x1
// "Now playing" widget (the cover, the bars over its foot, a pause badge).
// Always there: with nothing (to show) playing it is a note. Activating it
// opens the music player.
class MusicChipButton : public nxui::GlassWidget {
public:
    MusicChipButton();

    void setTheme(const nxui::Theme* theme);
    // Non-owning: the menu owns the cover and the bars, and clears the cover
    // here before replacing it.
    void setCover(const nxui::Texture* cover) { m_cover = cover; }
    void setBars(const float* levels, int count) { m_bars = levels; m_barCount = count; }
    void setTrack(const std::string& title, const std::string& artist, bool playing);
    // The pack glyph shown with no cover: the music's source (songs, Spotify, YouTube).
    void setSourceSlot(switchu::icons::PackSlot slot) { m_sourceSlot = slot; }
    const std::string& statusText() const { return m_statusText; }

protected:
    void onContentRender(nxui::Renderer& ren) override;

private:
    const nxui::Theme* m_theme = nullptr;
    const nxui::Texture* m_cover = nullptr;
    const float* m_bars = nullptr;
    int m_barCount = 0;
    bool m_playing = false;
    bool m_idle = true; // no song: no pause badge
    switchu::icons::PackSlot m_sourceSlot = switchu::icons::PackSlot::Music;
    std::string m_statusText;
};

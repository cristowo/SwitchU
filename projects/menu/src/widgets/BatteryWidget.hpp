#pragma once
#include <nxui/widgets/GlassWidget.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Types.hpp>


class BatteryWidget : public nxui::GlassWidget {
public:
    BatteryWidget();
    void setFont(nxui::Font* f) { m_font = f; }
    void setTextColor(const nxui::Color& c) { m_textColor = c; }
    void setBatteryStatus(uint32_t percentage, bool charging);
    // Chip temperature in Celsius; negative hides it.
    void setTemperature(int celsius);
    // Wi-Fi bars 0-3, -1 no connection (drawn crossed out), -2 not known yet.
    void setNetwork(int bars);
    bool offline() const { return m_net == -1; }

protected:
    void onContentUpdate(float dt) override;
    void onContentRender(nxui::Renderer& ren) override;
    nxui::Vec2 computeContentSize() const override;

private:
    void refreshAccessibility();

    nxui::Font* m_font = nullptr;
    float m_level   = -1.f;
    int   m_temperature = -1;
    int   m_net = -2;
    bool  m_charging = false;
    float m_timer    = 0.f;
    float m_chargeAnim = 0.f;
    nxui::Color m_textColor {1.f, 1.f, 1.f, 1.f};
};

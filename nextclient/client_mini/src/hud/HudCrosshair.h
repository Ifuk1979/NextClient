#pragma once

#include "nitroapi/NitroApiInterface.h"
#include "nitroapi/NitroApiHelper.h"
#include "HudBase.h"
#include <ncl_math/color.h>
#include <goldsrc/client_api.h>
#include <goldsrc/cvar.h>

namespace crosshair
{
struct Style;
}

class HudCrosshair : public HudBase, public nitroapi::NitroApiHelper
{
    std::vector<std::shared_ptr<nitroapi::Unsubscriber>> unsubscribers_;

    goldsrc::SCREENINFO screeninfo_;

    goldsrc::cvar_t* cl_crosshair_type_;
    goldsrc::cvar_t* cl_crosshair_thickness_;
    goldsrc::cvar_t* cl_crosshair_length_;
    goldsrc::cvar_t* cl_crosshair_gap_;
    goldsrc::cvar_t* cl_crosshair_outline_;
    goldsrc::cvar_t* cl_crosshair_dot_;
    goldsrc::cvar_t* cl_crosshair_alpha_;
    goldsrc::cvar_t* cl_crosshair_recoil_;
    goldsrc::cvar_t* cl_crosshair_sniper_;
    goldsrc::cvar_t* cl_dynamiccrosshair_;
    goldsrc::cvar_t* cl_crosshair_color_;
    goldsrc::cvar_t* cl_crosshair_size_;
    goldsrc::cvar_t* cl_crosshair_translucent_;

    ncl_math::Color m_color{};
    // Raw (unclamped) parsed cvar channels, kept as the change-detection key: a
    // Color would truncate out-of-range channels mod 256 and miss real changes.
    int m_cvarR{}, m_cvarG{}, m_cvarB{};
    int m_bAdditive{};
    char m_szLastCrosshairColor[16]{};
    char m_szLastCrosshairSize[16]{};
    int m_iAmmoLastCheck{};
    float m_flCrosshairDistance{};
    int m_iCrosshairAlpha = 255;
    int m_iCrosshairScaleBase{};
    float m_flLastStockDrawTime = -1.0f;
    bool m_bStockDrawn{};

public:
    explicit HudCrosshair(nitroapi::NitroApiInterface* nitro_api);
    ~HudCrosshair() override;

    void Init() override;
    void VidInit() override;
    void Draw(float time) override;

private:
    int get_center_x() const;

    void DrawCrosshair(float flTime, int weaponid);
    int GetWeaponAccuracyFlags(int iWeaponID);

    void CalculateCrosshairSize();
    void CalculateCrosshairColor();
    void CalculateCrosshairDrawMode();

    crosshair::Style GetStyle() const;
    void DrawCrosshairEx(int iBarSize, float flCrosshairDistance, bool bAdditive, ncl_math::Color color, const crosshair::Style& style);
};

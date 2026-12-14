#include "HudCrosshair.h"

#include "main.h"

#include <goldsrc/client_api.h>
#include <goldsrc/cstrike/game.h>
#include <goldsrc/cstrike/hud_elements.h>
#include <goldsrc/cstrike/weapons.h>
#include <goldsrc/cvar.h>
#include <goldsrc/entity.h>
#include <mathlib/vector.h>
#include <strtools.h>
#include "shared_util.h"


#include <crosshair/crosshair.h>
#include <cvars/cvar_defaults.h>

HudCrosshair::HudCrosshair(nitroapi::NitroApiInterface *nitro_api) :
    nitroapi::NitroApiHelper(nitro_api),
    screeninfo_{sizeof(goldsrc::SCREENINFO)}
{
    unsubscribers_.emplace_back(cl()->CHudAmmo__DrawCrosshair |=
                                [this](goldsrc::cstrike::CHudAmmo* const ptr, float time, int weaponid, const auto& next) {
        m_bStockDrawn = true;
        DrawCrosshair(time, weaponid);
        return 1;
    });
}

HudCrosshair::~HudCrosshair()
{
    for (auto& unsubscriber : unsubscribers_)
    {
        unsubscriber->Unsubscribe();
    }
}

void HudCrosshair::Init()
{
    cl_crosshair_type_ = cl_enginefunc()->pfnRegisterVariable(cvars::kCrosshairType.name, cvars::kCrosshairType.value, goldsrc::FCVAR_ARCHIVE);
    cl_crosshair_thickness_ = cl_enginefunc()->pfnRegisterVariable(cvars::kCrosshairThickness.name, cvars::kCrosshairThickness.value, goldsrc::FCVAR_ARCHIVE);
    cl_crosshair_length_ = cl_enginefunc()->pfnRegisterVariable(cvars::kCrosshairLength.name, cvars::kCrosshairLength.value, goldsrc::FCVAR_ARCHIVE);
    cl_crosshair_gap_ = cl_enginefunc()->pfnRegisterVariable(cvars::kCrosshairGap.name, cvars::kCrosshairGap.value, goldsrc::FCVAR_ARCHIVE);
    cl_crosshair_outline_ = cl_enginefunc()->pfnRegisterVariable(cvars::kCrosshairOutline.name, cvars::kCrosshairOutline.value, goldsrc::FCVAR_ARCHIVE);
    cl_crosshair_dot_ = cl_enginefunc()->pfnRegisterVariable(cvars::kCrosshairDot.name, cvars::kCrosshairDot.value, goldsrc::FCVAR_ARCHIVE);
    cl_crosshair_alpha_ = cl_enginefunc()->pfnRegisterVariable(cvars::kCrosshairAlpha.name, cvars::kCrosshairAlpha.value, goldsrc::FCVAR_ARCHIVE);
    cl_crosshair_recoil_ = cl_enginefunc()->pfnRegisterVariable(cvars::kCrosshairRecoil.name, cvars::kCrosshairRecoil.value, goldsrc::FCVAR_ARCHIVE);
    cl_crosshair_sniper_ = cl_enginefunc()->pfnRegisterVariable(cvars::kCrosshairSniper.name, cvars::kCrosshairSniper.value, goldsrc::FCVAR_ARCHIVE);
    cl_crosshair_color_ = cl_enginefunc()->pfnGetCvarPointer("cl_crosshair_color");
    cl_crosshair_size_ = cl_enginefunc()->pfnGetCvarPointer("cl_crosshair_size");
    cl_crosshair_translucent_ = cl_enginefunc()->pfnGetCvarPointer("cl_crosshair_translucent");
    cl_dynamiccrosshair_ = cl_enginefunc()->pfnGetCvarPointer("cl_dynamiccrosshair");
}

void HudCrosshair::VidInit()
{
    cl_enginefunc()->pfnGetScreenInfo(&screeninfo_);

    m_iAmmoLastCheck = 0;
    m_flCrosshairDistance = 0;
    m_iCrosshairAlpha = 255;
    m_iCrosshairScaleBase = 0;
    m_flLastStockDrawTime = -1.0f;
    m_bStockDrawn = false;
    m_szLastCrosshairColor[0] = '\0';
    m_szLastCrosshairSize[0] = '\0';
}

int HudCrosshair::get_center_x() const
{
    return screeninfo_.iWidth / 2;
}

crosshair::Style HudCrosshair::GetStyle() const
{
    crosshair::Style style;

    if (cl_crosshair_thickness_)
    {
        style.thickness = static_cast<int>(cl_crosshair_thickness_->value);
    }
    if (cl_crosshair_length_)
    {
        style.length = static_cast<int>(cl_crosshair_length_->value);
    }
    if (cl_crosshair_gap_)
    {
        style.gap = static_cast<int>(cl_crosshair_gap_->value);
    }
    if (cl_crosshair_outline_)
    {
        style.outline = static_cast<int>(cl_crosshair_outline_->value);
    }
    if (cl_crosshair_dot_)
    {
        style.dot = static_cast<int>(cl_crosshair_dot_->value);
    }
    if (cl_crosshair_alpha_)
    {
        style.alpha = static_cast<int>(cl_crosshair_alpha_->value);
    }
    if (cl_crosshair_recoil_)
    {
        style.recoil = cl_crosshair_recoil_->value != 0.0f;
    }

    return crosshair::ClampStyle(style);
}

void HudCrosshair::Draw(float time)
{
    // The stock HUD suppresses DrawCrosshair for an unscoped sniper rifle. This
    // fallback runs after that pass and only fills the frame it skipped.
    bool stock_drawn = m_bStockDrawn;
    m_bStockDrawn = false;

    if (!cl_crosshair_sniper_ || cl_crosshair_sniper_->value == 0.0f)
    {
        return;
    }

    if (stock_drawn || std::fabs(time - m_flLastStockDrawTime) < 0.001f)
    {
        return;
    }

    switch (g_CurrentWeaponId)
    {
        case goldsrc::cstrike::WEAPON_SCOUT:
        case goldsrc::cstrike::WEAPON_SG550:
        case goldsrc::cstrike::WEAPON_AWP:
        case goldsrc::cstrike::WEAPON_G3SG1:
            break;
        default:
            return;
    }

    if (g_iUser1 != goldsrc::OBS_NONE || cl_enginefunc()->IsSpectateOnly())
    {
        return;
    }

    auto* hud = cl()->gHUD;
    int hide_flags = hud->m_iHideHUDDisplay ? *hud->m_iHideHUDDisplay : 0;
    if (hide_flags & (goldsrc::cstrike::HIDEHUD_WEAPONS | goldsrc::cstrike::HIDEHUD_ALL | goldsrc::cstrike::HIDEHUD_CROSSHAIR))
    {
        return;
    }

    if ((hud->m_iIntermission && *hud->m_iIntermission) || (hud->m_fPlayerDead && *hud->m_fPlayerDead))
    {
        return;
    }

    int fov = hud->m_iFOV ? *hud->m_iFOV : 0;
    if (fov > 0 && fov < 90)
    {
        return;
    }

    DrawCrosshair(time, g_CurrentWeaponId);
}

void HudCrosshair::DrawCrosshair(float flTime, int weaponid)
{
    m_flLastStockDrawTime = flTime;

    int iDistance;
    int iDeltaDistance;
    float flCurTime = cl_enginefunc()->GetClientTime();

    switch (weaponid)
    {
        case goldsrc::cstrike::WEAPON_P228:
        case goldsrc::cstrike::WEAPON_HEGRENADE:
        case goldsrc::cstrike::WEAPON_SMOKEGRENADE:
        case goldsrc::cstrike::WEAPON_FIVESEVEN:
        case goldsrc::cstrike::WEAPON_USP:
        case goldsrc::cstrike::WEAPON_GLOCK18:
        case goldsrc::cstrike::WEAPON_AWP:
        case goldsrc::cstrike::WEAPON_FLASHBANG:
        case goldsrc::cstrike::WEAPON_DEAGLE:
        {
            iDistance = 8;
            iDeltaDistance = 3;
            break;
        }
        case goldsrc::cstrike::WEAPON_MP5N:
        {
            iDistance = 6;
            iDeltaDistance = 2;
            break;
        }
        case goldsrc::cstrike::WEAPON_M3:
        {
            iDistance = 8;
            iDeltaDistance = 6;
            break;
        }
        case goldsrc::cstrike::WEAPON_G3SG1:
        {
            iDistance = 6;
            iDeltaDistance = 4;
            break;
        }
        case goldsrc::cstrike::WEAPON_AK47:
        {
            iDistance = crosshair::kRifleGap;
            iDeltaDistance = 4;
            break;
        }
        case goldsrc::cstrike::WEAPON_TMP:
        case goldsrc::cstrike::WEAPON_KNIFE:
        case goldsrc::cstrike::WEAPON_P90:
        {
            iDistance = 7;
            iDeltaDistance = 3;
            break;
        }
        case goldsrc::cstrike::WEAPON_XM1014:
        {
            iDistance = 9;
            iDeltaDistance = 4;
            break;
        }
        case goldsrc::cstrike::WEAPON_MAC10:
        {
            iDistance = 9;
            iDeltaDistance = 3;
            break;
        }
        case goldsrc::cstrike::WEAPON_AUG:
        {
            iDistance = 3;
            iDeltaDistance = 3;
            break;
        }
        case goldsrc::cstrike::WEAPON_C4:
        case goldsrc::cstrike::WEAPON_UMP45:
        case goldsrc::cstrike::WEAPON_M249:
        {
            iDistance = 6;
            iDeltaDistance = 4;
            break;
        }
        case goldsrc::cstrike::WEAPON_SCOUT:
        case goldsrc::cstrike::WEAPON_SG550:
        case goldsrc::cstrike::WEAPON_SG552:
        {
            iDistance = 5;
            iDeltaDistance = 3;
            break;
        }
        default:
        {
            iDistance = 4;
            iDeltaDistance = 3;
            break;
        }
    }

    int accuracy_flags = GetWeaponAccuracyFlags(weaponid);
    if (accuracy_flags && cl_dynamiccrosshair_ && cl_dynamiccrosshair_->value != 0.0 && !(*cl()->gHUD->m_iHideHUDDisplay & 1))
    {
        if (g_LastPlayerState.client.flags & goldsrc::FL_ONGROUND || !(accuracy_flags & 1))
        {
            if (g_LastPlayerState.client.flags & goldsrc::FL_DUCKING && accuracy_flags & 4)
            {
                iDistance *= 0.5f;
            }
            else
            {
                float flLimitSpeed;

                switch (weaponid)
                {
                    case goldsrc::cstrike::WEAPON_AUG:
                    case goldsrc::cstrike::WEAPON_M4A1:
                    case goldsrc::cstrike::WEAPON_FAMAS:
                    case goldsrc::cstrike::WEAPON_SG550:
                    case goldsrc::cstrike::WEAPON_GALIL:
                    case goldsrc::cstrike::WEAPON_AK47:
                    case goldsrc::cstrike::WEAPON_M249:
                    case goldsrc::cstrike::WEAPON_SG552:
                    {
                        flLimitSpeed = crosshair::kRifleRunSpeed;
                        break;
                    }
                    case goldsrc::cstrike::WEAPON_P90:
                    {
                        flLimitSpeed = 170;
                        break;
                    }
                    default:
                    {
                        flLimitSpeed = 0;
                        break;
                    }
                }
                if (Vector(g_LastPlayerState.client.velocity).Length() > flLimitSpeed && (accuracy_flags & 2))
                    iDistance *= crosshair::kRunSpread;
            }
        }
        else
        {
            iDistance *= 2;
        }
        if ( accuracy_flags & 8 )
        {
            iDistance *= 1.4f;
        }
        if ( accuracy_flags & 16 )
        {
            iDistance *= 1.4f;
        }
    }

    crosshair::Style style = GetStyle();
    float frametime = (float)*eng()->host_frametime;

    if (*cl()->g_iShotsFired > m_iAmmoLastCheck)
    {
        if (style.recoil)
        {
            m_flCrosshairDistance += (float)iDeltaDistance;

            if (m_flCrosshairDistance > 15.0)
                m_flCrosshairDistance = 15.0;
        }

        m_iCrosshairAlpha = std::max(120, m_iCrosshairAlpha - 40);
    }
    else
    {
        m_flCrosshairDistance = crosshair::Decay(m_flCrosshairDistance, frametime);
        m_iCrosshairAlpha = std::min(255, m_iCrosshairAlpha + std::max(1, static_cast<int>(200.0f * frametime)));
    }

    if (*cl()->g_iShotsFired > 600)
        *cl()->g_iShotsFired = 1;

    m_iAmmoLastCheck = *cl()->g_iShotsFired;

    if ((float)iDistance > m_flCrosshairDistance)
        m_flCrosshairDistance = (float)iDistance;

    int iBarSize = crosshair::AdjustedBarSize(m_flCrosshairDistance, iDistance, style.length);

    CalculateCrosshairColor();
    CalculateCrosshairDrawMode();
    CalculateCrosshairSize();

    float flCrosshairDistance = crosshair::AdjustedDistance(m_flCrosshairDistance, style.gap);
    if (screeninfo_.iWidth != m_iCrosshairScaleBase)
    {
        flCrosshairDistance = crosshair::ScaledDistance(flCrosshairDistance, screeninfo_.iWidth, m_iCrosshairScaleBase);
        iBarSize = crosshair::ScaledBarSize(iBarSize, screeninfo_.iWidth, m_iCrosshairScaleBase);
    }

    if (cl()->gHUD->m_NightVision->m_fOn)
        DrawCrosshairEx(iBarSize, flCrosshairDistance, false, {250, 50, 50, 255}, style);
    else
        DrawCrosshairEx(iBarSize, flCrosshairDistance, m_bAdditive,
            m_color.WithAlpha(crosshair::EffectiveAlpha(style.alpha, m_iCrosshairAlpha)), style);
}

int HudCrosshair::GetWeaponAccuracyFlags(int iWeaponID)
{
    goldsrc::weapon_data_t* weapondata = &g_LastPlayerState.weapondata[g_LastPlayerState.client.m_iId];

    int flags;

    switch (iWeaponID)
    {
        case goldsrc::cstrike::WEAPON_USP:
        {
            flags = (weapondata->m_iWeaponState & goldsrc::cstrike::WPNSTATE_USP_SILENCED) < 1 ? 7 : 15;
            break;
        }
        case goldsrc::cstrike::WEAPON_GLOCK18:
        {
            flags = (weapondata->m_iWeaponState & goldsrc::cstrike::WPNSTATE_GLOCK18_BURST_MODE) < 1 ? 7 : 23;
            break;
        }
        case goldsrc::cstrike::WEAPON_M4A1:
        {
            flags = (weapondata->m_iWeaponState & goldsrc::cstrike::WPNSTATE_M4A1_SILENCED) < 1 ? 3 : 11;
            break;
        }
        case goldsrc::cstrike::WEAPON_FAMAS:
        {
            flags = (weapondata->m_iWeaponState & goldsrc::cstrike::WPNSTATE_FAMAS_BURST_MODE) < 1 ? 3 : 19;
            break;
        }
        case goldsrc::cstrike::WEAPON_MAC10:
        case goldsrc::cstrike::WEAPON_UMP45:
        case goldsrc::cstrike::WEAPON_MP5N:
        case goldsrc::cstrike::WEAPON_TMP:
        {
            flags = 1;
            break;
        }
        case goldsrc::cstrike::WEAPON_AUG:
        case goldsrc::cstrike::WEAPON_GALIL:
        case goldsrc::cstrike::WEAPON_M249:
        case goldsrc::cstrike::WEAPON_SG552:
        case goldsrc::cstrike::WEAPON_AK47:
        case goldsrc::cstrike::WEAPON_P90:
        {
            flags = 3;
            break;
        }
        case goldsrc::cstrike::WEAPON_P228:
        case goldsrc::cstrike::WEAPON_FIVESEVEN:
        case goldsrc::cstrike::WEAPON_DEAGLE:
        {
            flags = 7;
            break;
        }
        default:
        {
            flags = 0;
            break;
        }
    }

    return flags;
}

void HudCrosshair::CalculateCrosshairSize()
{
    char* value = cl_crosshair_size_->string;

    if (!value || V_strcmp(value, m_szLastCrosshairSize) == 0)
        return;

    m_iCrosshairScaleBase = crosshair::ScaleBase(crosshair::SizeIndex(value), screeninfo_.iWidth);

    V_strcpy_safe(m_szLastCrosshairSize, value);
}

void HudCrosshair::CalculateCrosshairColor()
{
    char *value = cl_crosshair_color_->string;

    if (!value || V_strcmp(value, m_szLastCrosshairColor) == 0)
        return;

    int cvarR, cvarG, cvarB;
    char *token;
    char *data = value;

    data = SharedParse(data);
    token = SharedGetToken();

    if (token)
    {
        cvarR = atoi(token);

        data = SharedParse(data);
        token = SharedGetToken();

        if (token)
        {
            cvarG = atoi(token);

            data = SharedParse(data);
            token = SharedGetToken();

            if (token)
            {
                cvarB = atoi(token);

                if (m_cvarR != cvarR || m_cvarG != cvarG || m_cvarB != cvarB)
                {
                    m_color = {std::clamp(cvarR, 0, 255), std::clamp(cvarG, 0, 255), std::clamp(cvarB, 0, 255), 255};
                    m_cvarR = cvarR;
                    m_cvarG = cvarG;
                    m_cvarB = cvarB;
                }

                V_strcpy_safe(m_szLastCrosshairColor, value);
            }
        }
    }
}

void HudCrosshair::CalculateCrosshairDrawMode()
{
    float value = cl_crosshair_translucent_->value;

    if (value == 0)
        m_bAdditive = false;
    else if (value == 1)
        m_bAdditive = true;
}

void HudCrosshair::DrawCrosshairEx(int iBarSize, float flCrosshairDistance, bool bAdditive, ncl_math::Color color, const crosshair::Style& style)
{
    int type = std::clamp((int)cl_crosshair_type_->value, 0, crosshair::kTypeCount - 1);

    const int r = color.r, g = color.g, b = color.b, a = color.a;

    void (*pfnFillRGBA)(int x, int y, int w, int h, int r, int g, int b, int a) = bAdditive ? cl_enginefunc()->pfnFillRGBA : cl_enginefunc()->pfnFillRGBABlend;
    void (*pfnFillBlend)(int x, int y, int w, int h, int r, int g, int b, int a) = cl_enginefunc()->pfnFillRGBABlend;

    auto fill_rect = [&](const crosshair::Rect& rect) {
        if (rect.outline)
        {
            pfnFillBlend(rect.x, rect.y, rect.wide, rect.tall, 0, 0, 0, a);
        }
        else
        {
            pfnFillRGBA(rect.x, rect.y, rect.wide, rect.tall, r, g, b, a);
        }
    };

    if (type == crosshair::kTypeCircle)
    {
        float radius = (iBarSize / 2) + flCrosshairDistance;
        int count = (int)((cos(M_PI / 4) * radius) + 0.5);
        int thickness = crosshair::ClampStyle(style).thickness;
        int outline = crosshair::ClampStyle(style).outline;
        int before = (thickness - 1) / 2;

        // Outline first, as one enlarged pass under the coloured circle.
        for (int pass = outline > 0 ? 0 : 1; pass < 2; pass++)
        {
            int size = thickness + (pass == 0 ? 2 * outline : 0);
            int offset = before + (pass == 0 ? outline : 0);

            for (int i = 0; i < count; i++)
            {
                int y = sqrt((radius * radius) - (float)(i * i));
                const int points[8][2] = {
                    {get_center_x() + i, (screeninfo_.iHeight / 2) + y},
                    {get_center_x() + i, (screeninfo_.iHeight / 2) - y},
                    {get_center_x() - i, (screeninfo_.iHeight / 2) + y},
                    {get_center_x() - i, (screeninfo_.iHeight / 2) - y},
                    {get_center_x() + y, (screeninfo_.iHeight / 2) + i},
                    {get_center_x() + y, (screeninfo_.iHeight / 2) - i},
                    {get_center_x() - y, (screeninfo_.iHeight / 2) + i},
                    {get_center_x() - y, (screeninfo_.iHeight / 2) - i},
                };

                for (const auto& point : points)
                {
                    if (pass == 0)
                    {
                        pfnFillBlend(point[0] - offset, point[1] - offset, size, size, 0, 0, 0, a);
                    }
                    else
                    {
                        pfnFillRGBA(point[0] - offset, point[1] - offset, size, size, r, g, b, a);
                    }
                }
            }
        }

        if (style.dot > 0)
        {
            crosshair::Style dot_style = style;
            dot_style.thickness = 1;
            crosshair::Rect rects[crosshair::kMaxRects];
            int rect_count = crosshair::BuildBars(get_center_x(), screeninfo_.iHeight / 2, 0, 0, dot_style, false, rects);

            for (int i = 0; i < rect_count; i++)
            {
                fill_rect(rects[i]);
            }
        }
    }
    else if (type == crosshair::kTypeDot)
    {
        crosshair::Style dot_style = style;
        dot_style.dot = std::max(3, crosshair::ClampStyle(style).dot);
        crosshair::Rect rects[crosshair::kMaxRects];
        int rect_count = crosshair::BuildBars(get_center_x(), screeninfo_.iHeight / 2, 0, 0, dot_style, false, rects);

        for (int i = 0; i < rect_count; i++)
        {
            fill_rect(rects[i]);
        }
    }
    else
    {
        crosshair::Rect rects[crosshair::kMaxRects];
        int rect_count = crosshair::BuildBars(
            get_center_x(), screeninfo_.iHeight / 2, (int)flCrosshairDistance, iBarSize, style, type == crosshair::kTypeT, rects);

        for (int i = 0; i < rect_count; i++)
        {
            fill_rect(rects[i]);
        }
    }
}

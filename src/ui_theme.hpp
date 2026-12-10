#pragma once

#include "imgui.h"

namespace skillmgr::ui {

// Material You (M3) Dark Tonal Palette
struct M3Palette {
    // Surface tonal hierarchy
    ImVec4 surface               = ImVec4(0.067f, 0.075f, 0.094f, 1.0f); // #111318
    ImVec4 surfaceContainerLow   = ImVec4(0.098f, 0.110f, 0.133f, 1.0f); // #191C22
    ImVec4 surfaceContainer      = ImVec4(0.118f, 0.133f, 0.165f, 1.0f); // #1E222A
    ImVec4 surfaceContainerHigh  = ImVec4(0.157f, 0.173f, 0.212f, 1.0f); // #282C36
    ImVec4 surfaceContainerTop   = ImVec4(0.196f, 0.216f, 0.263f, 1.0f); // #323743

    // Primary (Soft Periwinkle-Cornflower)
    ImVec4 primary               = ImVec4(0.659f, 0.780f, 0.980f, 1.0f); // #A8C7FA
    ImVec4 onPrimary             = ImVec4(0.024f, 0.180f, 0.435f, 1.0f); // #062E6F
    ImVec4 primaryContainer      = ImVec4(0.137f, 0.263f, 0.471f, 1.0f); // #234378
    ImVec4 onPrimaryContainer    = ImVec4(0.827f, 0.890f, 0.992f, 1.0f); // #D3E3FD

    // Secondary
    ImVec4 secondaryContainer    = ImVec4(0.200f, 0.267f, 0.349f, 1.0f); // #334459
    ImVec4 onSecondaryContainer  = ImVec4(0.827f, 0.890f, 0.992f, 1.0f); // #D3E3FD

    // Tertiary (Installed / Verified Sage-Mint)
    ImVec4 tertiary              = ImVec4(0.471f, 0.863f, 0.608f, 1.0f); // #78DC9B
    ImVec4 tertiaryContainer     = ImVec4(0.102f, 0.278f, 0.173f, 1.0f); // #1A472C
    ImVec4 onTertiaryContainer   = ImVec4(0.765f, 0.953f, 0.827f, 1.0f); // #C3F3D3

    // Warning (Passive scripts notice)
    ImVec4 warning               = ImVec4(0.949f, 0.788f, 0.490f, 1.0f); // #F2C97D
    ImVec4 warningContainer      = ImVec4(0.278f, 0.220f, 0.106f, 1.0f); // #47381B

    // Error / Destructive
    ImVec4 error                 = ImVec4(1.000f, 0.706f, 0.671f, 1.0f); // #FFB4AB
    ImVec4 errorContainer        = ImVec4(0.576f, 0.000f, 0.039f, 1.0f); // #93000A
    ImVec4 onErrorContainer      = ImVec4(1.000f, 0.855f, 0.839f, 1.0f); // #FFDAD6

    // Text & Outlines
    ImVec4 onSurface             = ImVec4(0.886f, 0.886f, 0.914f, 1.0f); // #E2E2E9
    ImVec4 onSurfaceVariant      = ImVec4(0.769f, 0.776f, 0.816f, 1.0f); // #C4C6D0
    ImVec4 outline               = ImVec4(0.557f, 0.569f, 0.600f, 1.0f); // #8E9199
    ImVec4 outlineVariant        = ImVec4(0.263f, 0.278f, 0.322f, 1.0f); // #434752
};

struct Fonts {
    ImFont* body  = nullptr;
    ImFont* title = nullptr;
    ImFont* small = nullptr;
    ImFont* mono  = nullptr;
};

inline ImU32 Col32(const ImVec4& v, float alpha_mul = 1.0f) {
    ImVec4 c = v;
    c.w *= alpha_mul;
    return ImGui::ColorConvertFloat4ToU32(c);
}

void ApplyMaterialYouStyle(float dpi_scale, const M3Palette& pal);
bool LoadAppFonts(float dpi_scale, Fonts& out_fonts);

// Material You helper widgets
bool FilledPillButton(const char* label, const M3Palette& pal, float scale, const ImVec2& size = ImVec2(0, 0));
bool TonalPillButton(const char* label, const M3Palette& pal, float scale, const ImVec2& size = ImVec2(0, 0));
bool DangerPillButton(const char* label, const M3Palette& pal, float scale, const ImVec2& size = ImVec2(0, 0));
bool OutlinedPillButton(const char* label, const M3Palette& pal, float scale, const ImVec2& size = ImVec2(0, 0));

void DrawStatusChip(const char* text, ImU32 bg_col, ImU32 fg_col, float scale);

} // namespace skillmgr::ui

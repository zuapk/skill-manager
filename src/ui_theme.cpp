#include "ui_theme.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace skillmgr::ui {

void ApplyMaterialYouStyle(float s, const M3Palette& p) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle{};

    st.WindowPadding     = ImVec2(0.0f, 0.0f);
    st.FramePadding      = ImVec2(14.0f * s, 9.0f * s);
    st.CellPadding       = ImVec2(8.0f * s, 6.0f * s);
    st.ItemSpacing       = ImVec2(10.0f * s, 8.0f * s);
    st.ItemInnerSpacing  = ImVec2(8.0f * s, 6.0f * s);
    st.ScrollbarSize     = 10.0f * s;
    st.GrabMinSize       = 20.0f * s;

    st.WindowBorderSize  = 0.0f;
    st.ChildBorderSize   = 0.0f;
    st.PopupBorderSize   = 1.0f;
    st.FrameBorderSize   = 0.0f;

    st.WindowRounding    = 0.0f;
    st.ChildRounding     = 16.0f * s;
    st.FrameRounding     = 12.0f * s;
    st.PopupRounding     = 16.0f * s;
    st.ScrollbarRounding = 8.0f * s;
    st.GrabRounding      = 8.0f * s;
    st.TabRounding       = 12.0f * s;

    ImVec4* col = st.Colors;
    col[ImGuiCol_Text]                  = p.onSurface;
    col[ImGuiCol_TextDisabled]          = ImVec4(p.onSurfaceVariant.x, p.onSurfaceVariant.y, p.onSurfaceVariant.z, 0.55f);
    col[ImGuiCol_WindowBg]              = p.surface;
    col[ImGuiCol_ChildBg]               = ImVec4(0, 0, 0, 0);
    col[ImGuiCol_PopupBg]               = p.surfaceContainerHigh;
    col[ImGuiCol_Border]                = p.outlineVariant;
    col[ImGuiCol_BorderShadow]          = ImVec4(0, 0, 0, 0);
    col[ImGuiCol_FrameBg]               = p.surfaceContainerHigh;
    col[ImGuiCol_FrameBgHovered]        = p.surfaceContainerTop;
    col[ImGuiCol_FrameBgActive]         = p.secondaryContainer;
    col[ImGuiCol_TitleBg]               = p.surfaceContainerLow;
    col[ImGuiCol_TitleBgActive]         = p.surfaceContainer;
    col[ImGuiCol_MenuBarBg]             = p.surfaceContainerLow;
    col[ImGuiCol_ScrollbarBg]           = ImVec4(0, 0, 0, 0);
    col[ImGuiCol_ScrollbarGrab]         = ImVec4(p.outline.x, p.outline.y, p.outline.z, 0.35f);
    col[ImGuiCol_ScrollbarGrabHovered]  = ImVec4(p.outline.x, p.outline.y, p.outline.z, 0.55f);
    col[ImGuiCol_ScrollbarGrabActive]   = p.primary;
    col[ImGuiCol_CheckMark]             = p.onPrimary;
    col[ImGuiCol_SliderGrab]            = p.primary;
    col[ImGuiCol_SliderGrabActive]      = p.onPrimaryContainer;
    col[ImGuiCol_Button]                = p.secondaryContainer;
    col[ImGuiCol_ButtonHovered]         = ImVec4(p.secondaryContainer.x + 0.06f, p.secondaryContainer.y + 0.06f, p.secondaryContainer.z + 0.06f, 1.0f);
    col[ImGuiCol_ButtonActive]          = p.primaryContainer;
    col[ImGuiCol_Header]                = p.secondaryContainer;
    col[ImGuiCol_HeaderHovered]         = p.surfaceContainerTop;
    col[ImGuiCol_HeaderActive]          = p.primaryContainer;
    col[ImGuiCol_Separator]             = p.outlineVariant;
    col[ImGuiCol_TextSelectedBg]        = ImVec4(p.primary.x, p.primary.y, p.primary.z, 0.28f);
    col[ImGuiCol_ModalWindowDimBg]      = ImVec4(0.03f, 0.04f, 0.06f, 0.72f);
}

static bool FileExistsA(const char* path) {
    DWORD attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool LoadAppFonts(float dpi_scale, Fonts& out_fonts) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    static const ImWchar extra_ranges[] = {
        0x0020, 0x00FF, // Basic Latin + Latin-1 Supplement («»°)
        0x0400, 0x052F, // Cyrillic + Cyrillic Supplement
        0x2000, 0x206F, // General Punctuation (—, –, …, •)
        0x2190, 0x21FF, // Arrows
        0,
    };

    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(extra_ranges);
    static ImVector<ImWchar> ranges;
    ranges.clear();
    builder.BuildRanges(&ranges);

    const char* ui_regular = "C:\\Windows\\Fonts\\segoeui.ttf";
    const char* ui_semi    = "C:\\Windows\\Fonts\\seguisb.ttf";
    const char* ui_bold    = "C:\\Windows\\Fonts\\segoeuib.ttf";
    const char* ui_mono    = "C:\\Windows\\Fonts\\consola.ttf";

    const char* body_path  = FileExistsA(ui_regular) ? ui_regular : "C:\\Windows\\Fonts\\arial.ttf";
    const char* title_path = FileExistsA(ui_semi) ? ui_semi : (FileExistsA(ui_bold) ? ui_bold : body_path);
    const char* mono_path  = FileExistsA(ui_mono) ? ui_mono : body_path;

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH  = true;

    if (FileExistsA(body_path)) {
        out_fonts.body  = io.Fonts->AddFontFromFileTTF(body_path,  std::round(16.0f * dpi_scale), &cfg, ranges.Data);
        out_fonts.small = io.Fonts->AddFontFromFileTTF(body_path,  std::round(13.5f * dpi_scale), &cfg, ranges.Data);
        out_fonts.title = io.Fonts->AddFontFromFileTTF(title_path, std::round(22.0f * dpi_scale), &cfg, ranges.Data);
        out_fonts.mono  = io.Fonts->AddFontFromFileTTF(mono_path,  std::round(14.0f * dpi_scale), &cfg, ranges.Data);
    }

    if (!out_fonts.body) {
        out_fonts.body = io.Fonts->AddFontDefault();
        out_fonts.small = out_fonts.body;
        out_fonts.title = out_fonts.body;
        out_fonts.mono  = out_fonts.body;
    }

    io.FontDefault = out_fonts.body;
    return io.Fonts->Build();
}

static bool PillButtonStyled(const char* label, ImVec4 bg, ImVec4 bg_hover, ImVec4 bg_active,
                             ImVec4 fg, ImVec4 border, float border_sz, float scale, const ImVec2& size) {
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 20.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(18.0f * scale, 9.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, border_sz);
    ImGui::PushStyleColor(ImGuiCol_Button, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, bg_hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, bg_active);
    ImGui::PushStyleColor(ImGuiCol_Text, fg);
    ImGui::PushStyleColor(ImGuiCol_Border, border);
    bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(3);
    return pressed;
}

bool FilledPillButton(const char* label, const M3Palette& pal, float scale, const ImVec2& size) {
    ImVec4 hov(std::min(1.0f, pal.primary.x + 0.06f), std::min(1.0f, pal.primary.y + 0.06f), std::min(1.0f, pal.primary.z + 0.02f), 1.0f);
    ImVec4 act(pal.primary.x * 0.88f, pal.primary.y * 0.88f, pal.primary.z * 0.88f, 1.0f);
    return PillButtonStyled(label, pal.primary, hov, act, pal.onPrimary, ImVec4(0, 0, 0, 0), 0.0f, scale, size);
}

bool TonalPillButton(const char* label, const M3Palette& pal, float scale, const ImVec2& size) {
    ImVec4 hov(pal.secondaryContainer.x + 0.07f, pal.secondaryContainer.y + 0.07f, pal.secondaryContainer.z + 0.07f, 1.0f);
    return PillButtonStyled(label, pal.secondaryContainer, hov, pal.primaryContainer, pal.onSecondaryContainer, ImVec4(0, 0, 0, 0), 0.0f, scale, size);
}

bool DangerPillButton(const char* label, const M3Palette& pal, float scale, const ImVec2& size) {
    ImVec4 bg(pal.errorContainer.x, pal.errorContainer.y, pal.errorContainer.z, 0.85f);
    ImVec4 hov(std::min(1.0f, bg.x + 0.12f), bg.y + 0.04f, bg.z + 0.04f, 1.0f);
    return PillButtonStyled(label, bg, hov, pal.errorContainer, pal.onErrorContainer, ImVec4(0, 0, 0, 0), 0.0f, scale, size);
}

bool OutlinedPillButton(const char* label, const M3Palette& pal, float scale, const ImVec2& size) {
    ImVec4 bg(0, 0, 0, 0);
    return PillButtonStyled(label, bg, pal.surfaceContainerHigh, pal.surfaceContainerTop, pal.primary, pal.outlineVariant, 1.0f, scale, size);
}

void DrawStatusChip(const char* text, ImU32 bg_col, ImU32 fg_col, float scale) {
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 pad(10.0f * scale, 4.0f * scale);
    ImVec2 sz(ts.x + pad.x * 2.0f, ts.y + pad.y * 2.0f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(sz);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), bg_col, sz.y * 0.5f);
    dl->AddText(ImVec2(p.x + pad.x, p.y + pad.y), fg_col, text);
}

} // namespace skillmgr::ui

#pragma once

#include "imgui.h"
#include <cmath>

namespace skillmgr::ui {

inline void DrawIconInstalled(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    const float w = s * 0.42f;
    const float h = s * 0.34f;
    const float t = std::max(1.4f, s * 0.085f);
    // Stacked skill layers / package icon
    dl->AddRect(ImVec2(c.x - w, c.y - h * 0.45f), ImVec2(c.x + w, c.y + h * 0.95f), col, s * 0.14f, 0, t);
    dl->AddLine(ImVec2(c.x - w * 0.65f, c.y - h * 0.92f), ImVec2(c.x + w * 0.65f, c.y - h * 0.92f), col, t);
    dl->AddLine(ImVec2(c.x - w * 0.35f, c.y + h * 0.25f), ImVec2(c.x + w * 0.35f, c.y + h * 0.25f), col, t);
}

inline void DrawIconFolderSearch(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    const float t = std::max(1.4f, s * 0.085f);
    const float r = s * 0.24f;
    const ImVec2 mc(c.x - s * 0.08f, c.y - s * 0.08f);
    dl->AddCircle(mc, r, col, 20, t);
    dl->AddLine(ImVec2(mc.x + r * 0.72f, mc.y + r * 0.72f),
                ImVec2(c.x + s * 0.38f, c.y + s * 0.38f), col, t * 1.2f);
}

inline void DrawIconGitHub(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    const float t = std::max(1.4f, s * 0.085f);
    // Cloud + download arrow
    dl->AddCircle(ImVec2(c.x - s * 0.16f, c.y - s * 0.06f), s * 0.19f, col, 16, t);
    dl->AddCircle(ImVec2(c.x + s * 0.12f, c.y - s * 0.12f), s * 0.22f, col, 18, t);
    dl->AddLine(ImVec2(c.x - s * 0.26f, c.y + s * 0.13f), ImVec2(c.x + s * 0.28f, c.y + s * 0.13f), col, t);
    // Down arrow
    dl->AddLine(ImVec2(c.x, c.y + s * 0.05f), ImVec2(c.x, c.y + s * 0.42f), col, t);
    dl->AddLine(ImVec2(c.x - s * 0.14f, c.y + s * 0.28f), ImVec2(c.x, c.y + s * 0.42f), col, t);
    dl->AddLine(ImVec2(c.x + s * 0.14f, c.y + s * 0.28f), ImVec2(c.x, c.y + s * 0.42f), col, t);
}

inline void DrawIconRefresh(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    const float t = std::max(1.3f, s * 0.09f);
    const float r = s * 0.32f;
    dl->PathClear();
    dl->PathArcTo(c, r, -2.5f, 2.1f, 20);
    dl->PathStroke(col, 0, t);
    float ax = c.x + std::cos(-2.5f) * r;
    float ay = c.y + std::sin(-2.5f) * r;
    dl->AddTriangleFilled(ImVec2(ax - s * 0.06f, ay - s * 0.14f),
                          ImVec2(ax + s * 0.15f, ay - s * 0.02f),
                          ImVec2(ax - s * 0.06f, ay + s * 0.10f), col);
}

inline void DrawIconTrash(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    const float t = std::max(1.3f, s * 0.085f);
    const float w = s * 0.28f;
    const float h = s * 0.34f;
    dl->AddLine(ImVec2(c.x - w * 1.2f, c.y - h * 0.65f), ImVec2(c.x + w * 1.2f, c.y - h * 0.65f), col, t);
    dl->AddLine(ImVec2(c.x - w * 0.45f, c.y - h * 0.95f), ImVec2(c.x + w * 0.45f, c.y - h * 0.95f), col, t);
    dl->AddRect(ImVec2(c.x - w, c.y - h * 0.55f), ImVec2(c.x + w, c.y + h * 0.95f), col, s * 0.08f, 0, t);
    dl->AddLine(ImVec2(c.x - w * 0.35f, c.y - h * 0.18f), ImVec2(c.x - w * 0.35f, c.y + h * 0.58f), col, t);
    dl->AddLine(ImVec2(c.x + w * 0.35f, c.y - h * 0.18f), ImVec2(c.x + w * 0.35f, c.y + h * 0.58f), col, t);
}

inline void DrawIconFolderOpen(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    const float t = std::max(1.3f, s * 0.085f);
    const float w = s * 0.38f;
    const float h = s * 0.28f;
    ImVec2 pts[6] = {
        {c.x - w, c.y - h},
        {c.x - w * 0.25f, c.y - h},
        {c.x - w * 0.05f, c.y - h * 0.45f},
        {c.x + w, c.y - h * 0.45f},
        {c.x + w, c.y + h},
        {c.x - w, c.y + h}
    };
    dl->AddPolyline(pts, 6, col, ImDrawFlags_Closed, t);
}

inline void DrawIconCheck(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    const float t = std::max(1.6f, s * 0.11f);
    dl->AddLine(ImVec2(c.x - s * 0.28f, c.y + s * 0.02f), ImVec2(c.x - s * 0.05f, c.y + s * 0.25f), col, t);
    dl->AddLine(ImVec2(c.x - s * 0.05f, c.y + s * 0.25f), ImVec2(c.x + s * 0.32f, c.y - s * 0.22f), col, t);
}

inline void DrawIconWarning(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    const float t = std::max(1.3f, s * 0.085f);
    const float r = s * 0.38f;
    dl->AddTriangle(ImVec2(c.x, c.y - r * 0.9f),
                    ImVec2(c.x + r * 0.95f, c.y + r * 0.8f),
                    ImVec2(c.x - r * 0.95f, c.y + r * 0.8f), col, t);
    dl->AddLine(ImVec2(c.x, c.y - r * 0.28f), ImVec2(c.x, c.y + r * 0.25f), col, t);
    dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.52f), t * 0.7f, col);
}

inline void DrawIconLogo(ImDrawList* dl, ImVec2 c, float s, ImU32 primary_col, ImU32 bg_col) {
    const float r = s * 0.44f;
    dl->AddCircleFilled(c, r, primary_col, 28);
    // Inner stylized chevron / skill diamond
    const float d = r * 0.48f;
    ImVec2 pts[4] = {
        {c.x, c.y - d},
        {c.x + d, c.y},
        {c.x, c.y + d},
        {c.x - d, c.y}
    };
    dl->AddConvexPolyFilled(pts, 4, bg_col);
}

} // namespace skillmgr::ui

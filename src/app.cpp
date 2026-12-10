#include "app.hpp"
#include "path_safety.hpp"
#include "skill_ops.hpp"
#include "ui_icons.hpp"

#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace skillmgr {

static void CopyStrToBuf(const std::string& src, char* dst, std::size_t dst_sz) {
    if (dst_sz == 0) return;
    std::size_t n = std::min(src.size(), dst_sz - 1);
    std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

static bool ContainsCaseInsensitive(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    auto lower_ascii = [](unsigned char c) -> unsigned char {
        return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + 32) : c;
    };
    auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                          [&](char a, char b) {
                              return lower_ascii(static_cast<unsigned char>(a)) ==
                                     lower_ascii(static_cast<unsigned char>(b));
                          });
    return it != haystack.end();
}

void SkillManagerApp::Initialize(HWND hwnd, float dpi_scale) {
    hwnd_  = hwnd;
    scale_ = dpi_scale;

    ui::ApplyMaterialYouStyle(scale_, pal_);
    ui::LoadAppFonts(scale_, fonts_);

    custom_target_path_ = WideToUtf8(GetUserHomeWide() + L"\\.agents\\skills");
    CopyStrToBuf(custom_target_path_, custom_path_buf_, sizeof(custom_path_buf_));

    std::string home_u8 = GetUserHomeUtf8();
    CopyStrToBuf(home_u8 + "\\Downloads", scan_root_buf_, sizeof(scan_root_buf_));
    github_url_buf_[0] = '\0';

    RefreshInstalledList();
}

void SkillManagerApp::Shutdown() {
    scanner_.Cancel();
    gh_importer_.Cancel();
    gh_importer_.CleanupStagingDir();
}

void SkillManagerApp::OnDpiChanged(float new_scale) {
    scale_ = new_scale;
    ui::ApplyMaterialYouStyle(scale_, pal_);
    ui::LoadAppFonts(scale_, fonts_);
}

void SkillManagerApp::OnWakeMessage() {
    std::vector<SkillEntry> done_skills;
    std::string err;
    bool cancelled = false;

    if (scanner_.TakeCompleted(done_skills, err, cancelled)) {
        if (cancelled) {
            SetToast("Поиск в папке отменён.", false);
        } else if (!err.empty()) {
            SetToast(err, true);
        } else {
            scanned_skills_ = std::move(done_skills);
            scan_sel_ = scanned_skills_.empty() ? -1 : 0;
            RefreshInstalledFlags();
            SetToast("Найдено скиллов: " + std::to_string(scanned_skills_.size()), false);
        }
    }

    std::wstring staging;
    if (gh_importer_.TakeCompleted(done_skills, staging, err, cancelled)) {
        github_staging_dir_ = std::move(staging);
        if (cancelled) {
            SetToast("Импорт из GitHub отменён.", false);
        } else if (!err.empty()) {
            github_skills_.clear();
            github_sel_ = -1;
            SetToast(err, true);
        } else {
            github_skills_ = std::move(done_skills);
            github_sel_ = github_skills_.empty() ? -1 : 0;
            RefreshInstalledFlags();
            SetToast("Загружено скиллов из GitHub: " + std::to_string(github_skills_.size()), false);
        }
    }
}

bool SkillManagerApp::WantsContinuousRedraw() const {
    if (scanner_.IsRunning() || gh_importer_.IsRunning()) return true;
    double now = ImGui::GetTime();
    if (!toast_.text.empty() && now < toast_.expires_at) {
        // Keep a light refresh only near toast expiration
        if (toast_.expires_at - now < 0.3) return true;
    }
    return (now - last_interaction_time_) < 0.35;
}

std::wstring SkillManagerApp::ActiveTargetPathW() const {
    if (target_env_ == TargetEnv::Custom) {
        return NormalizeWinPath(Utf8ToWide(custom_target_path_));
    }
    return DefaultTargetPath(target_env_);
}

std::string SkillManagerApp::ActiveTargetPathUtf8() const {
    return WideToUtf8(ActiveTargetPathW());
}

void SkillManagerApp::RefreshInstalledList() {
    std::wstring target = ActiveTargetPathW();
    installed_skills_ = ScanSkillsSync(target, 2);
    if (installed_sel_ >= static_cast<int>(installed_skills_.size())) {
        installed_sel_ = installed_skills_.empty() ? -1 : 0;
    } else if (installed_sel_ < 0 && !installed_skills_.empty()) {
        installed_sel_ = 0;
    }
    RefreshInstalledFlags();
}

void SkillManagerApp::RefreshInstalledFlags() {
    auto mark_list = [&](std::vector<SkillEntry>& list) {
        for (auto& s : list) {
            bool found = false;
            for (const auto& inst : installed_skills_) {
                if (_stricmp(s.folder_name.c_str(), inst.folder_name.c_str()) == 0) {
                    found = true;
                    break;
                }
            }
            s.already_installed = found;
        }
    };
    for (auto& inst : installed_skills_) inst.already_installed = true;
    mark_list(scanned_skills_);
    mark_list(github_skills_);
}

void SkillManagerApp::SetToast(const std::string& msg, bool is_error) {
    toast_.text       = msg;
    toast_.is_error   = is_error;
    toast_.expires_at = ImGui::GetTime() + 5.0;
}

std::vector<SkillEntry>& SkillManagerApp::CurrentSkillList() {
    switch (page_) {
    case NavPage::Installed: return installed_skills_;
    case NavPage::Scan:      return scanned_skills_;
    case NavPage::GitHub:    return github_skills_;
    }
    return installed_skills_;
}

const std::vector<SkillEntry>& SkillManagerApp::CurrentSkillList() const {
    switch (page_) {
    case NavPage::Installed: return installed_skills_;
    case NavPage::Scan:      return scanned_skills_;
    case NavPage::GitHub:    return github_skills_;
    }
    return installed_skills_;
}

int& SkillManagerApp::CurrentSelectedIndex() {
    switch (page_) {
    case NavPage::Installed: return installed_sel_;
    case NavPage::Scan:      return scan_sel_;
    case NavPage::GitHub:    return github_sel_;
    }
    return installed_sel_;
}

std::vector<int> SkillManagerApp::FilteredIndices() const {
    const auto& list = CurrentSkillList();
    std::string q(filter_buf_);
    std::vector<int> idx;
    idx.reserve(list.size());
    for (int i = 0; i < static_cast<int>(list.size()); ++i) {
        if (q.empty() ||
            ContainsCaseInsensitive(list[i].name, q) ||
            ContainsCaseInsensitive(list[i].folder_name, q) ||
            ContainsCaseInsensitive(list[i].description, q)) {
            idx.push_back(i);
        }
    }
    return idx;
}

void SkillManagerApp::TriggerInstallSingle(const SkillEntry& skill, bool confirmed_overwrite) {
    std::wstring target = ActiveTargetPathW();
    std::string err;

    // Check if destination already exists
    std::wstring dest = target + L"\\" + Utf8ToWide(skill.folder_name);
    DWORD attr = GetFileAttributesW(dest.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && !confirmed_overwrite) {
        pending_installs_.clear();
        pending_installs_.push_back(skill);
        open_overwrite_modal_ = true;
        return;
    }

    if (InstallSkillFolder(skill, target, confirmed_overwrite, err)) {
        RefreshInstalledList();
        SetToast("Скилл «" + skill.name + "» установлен в " + TargetEnvLabel(target_env_), false);
    } else {
        SetToast(err, true);
    }
}

void SkillManagerApp::TriggerInstallAll(const std::vector<SkillEntry>& list) {
    if (list.empty()) return;
    std::wstring target = ActiveTargetPathW();

    bool any_conflict = false;
    for (const auto& s : list) {
        std::wstring dest = target + L"\\" + Utf8ToWide(s.folder_name);
        if (GetFileAttributesW(dest.c_str()) != INVALID_FILE_ATTRIBUTES) {
            any_conflict = true;
            break;
        }
    }
    if (any_conflict) {
        pending_installs_ = list;
        open_overwrite_modal_ = true;
        return;
    }

    int ok_count = 0;
    std::string last_err;
    for (const auto& s : list) {
        std::string err;
        if (InstallSkillFolder(s, target, false, err)) {
            ++ok_count;
        } else {
            last_err = err;
        }
    }
    RefreshInstalledList();
    if (ok_count == static_cast<int>(list.size())) {
        SetToast("Установлено скиллов: " + std::to_string(ok_count), false);
    } else {
        SetToast("Установлено " + std::to_string(ok_count) + " из " + std::to_string(list.size()) +
                     (last_err.empty() ? "" : (": " + last_err)),
                 true);
    }
}

void SkillManagerApp::ExecuteDeleteSelected() {
    std::wstring target = ActiveTargetPathW();
    std::string err;
    if (DeleteInstalledSkill(pending_delete_.folder_path, target, err)) {
        std::string deleted_name = pending_delete_.name;
        RefreshInstalledList();
        SetToast("Скилл «" + deleted_name + "» удалён.", false);
    } else {
        SetToast(err, true);
    }
    pending_delete_ = SkillEntry{};
}

void SkillManagerApp::RenderFrame() {
    OnWakeMessage();

    ImGuiIO& io = ImGui::GetIO();
    if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f ||
        io.MouseWheel != 0.0f || io.MouseDown[0] || io.InputQueueCharacters.Size > 0) {
        last_interaction_time_ = ImGui::GetTime();
    }

    if (!toast_.text.empty() && ImGui::GetTime() >= toast_.expires_at) {
        toast_.text.clear();
    }

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);

    ImGuiWindowFlags root_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                  ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::PushStyleColor(ImGuiCol_WindowBg, pal_.surface);
    ImGui::Begin("##SkillManagerRoot", nullptr, root_flags);

    const float rail_w = std::round(96.0f * scale_);
    const float total_w = ImGui::GetContentRegionAvail().x;
    const float total_h = ImGui::GetContentRegionAvail().y;

    DrawNavigationRail(rail_w, total_h);

    ImGui::SameLine(0.0f, 0.0f);

    // Main workspace right of Navigation Rail
    ImGui::BeginChild("##MainWorkspace", ImVec2(total_w - rail_w, total_h), false, ImGuiWindowFlags_NoScrollbar);
    {
        const float pad = std::round(20.0f * scale_);
        ImGui::SetCursorPos(ImVec2(pad, std::round(16.0f * scale_)));

        ImGui::BeginGroup();
        const float inner_w = std::max(300.0f, (total_w - rail_w) - pad * 2.0f);

        ImGui::PushItemWidth(inner_w);
        DrawTopTargetHeader();
        ImGui::PopItemWidth();

        ImGui::Dummy(ImVec2(0, 12.0f * scale_));

        float banner_h = (scanner_.IsRunning() || gh_importer_.IsRunning() || !toast_.text.empty())
                             ? std::round(44.0f * scale_)
                             : 0.0f;
        float used_y = ImGui::GetCursorPosY();
        float body_h = std::max(200.0f, total_h - used_y - pad - (banner_h > 0.0f ? banner_h + 10.0f * scale_ : 0.0f));

        float list_w = std::round(inner_w * 0.42f);
        float gap_w  = std::round(16.0f * scale_);
        float insp_w = std::max(200.0f, inner_w - list_w - gap_w);

        DrawMasterListPane(list_w, body_h);
        ImGui::SameLine(0.0f, gap_w);
        DrawInspectorPane(insp_w, body_h);

        if (banner_h > 0.0f) {
            ImGui::Dummy(ImVec2(0, 10.0f * scale_));
            DrawStatusBanner();
        }
        ImGui::EndGroup();
    }
    ImGui::EndChild();

    DrawModals();

    ImGui::End();
    ImGui::PopStyleColor();
}

void SkillManagerApp::DrawNavigationRail(float width, float height) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal_.surfaceContainerLow);
    ImGui::BeginChild("##NavRail", ImVec2(width, height), false, ImGuiWindowFlags_NoScrollbar);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 origin = ImGui::GetWindowPos();

    // Right hairline separator
    dl->AddLine(ImVec2(origin.x + width - 1.0f, origin.y),
                ImVec2(origin.x + width - 1.0f, origin.y + height),
                ui::Col32(pal_.outlineVariant, 0.45f), 1.0f);

    // App Logo mark at top
    ImVec2 logo_center(origin.x + width * 0.5f, origin.y + 38.0f * scale_);
    ui::DrawIconLogo(dl, logo_center, 34.0f * scale_, ui::Col32(pal_.primary), ui::Col32(pal_.onPrimary));

    struct NavDef {
        NavPage     page;
        const char* label;
    };
    const std::array<NavDef, 3> items = {{
        {NavPage::Installed, "Скиллы"},
        {NavPage::Scan,      "Поиск"},
        {NavPage::GitHub,    "GitHub"},
    }};

    ImGui::SetCursorPos(ImVec2(0.0f, 84.0f * scale_));

    for (const auto& item : items) {
        bool active = (page_ == item.page);
        float item_h = 68.0f * scale_;
        ImVec2 p = ImGui::GetCursorScreenPos();

        ImGui::PushID(static_cast<int>(item.page));
        if (ImGui::InvisibleButton("##nav_btn", ImVec2(width, item_h))) {
            page_ = item.page;
            if (page_ == NavPage::Installed) {
                RefreshInstalledList();
            }
        }
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();

        float pill_w = 58.0f * scale_;
        float pill_h = 32.0f * scale_;
        ImVec2 pill_min(p.x + (width - pill_w) * 0.5f, p.y + 6.0f * scale_);
        ImVec2 pill_max(pill_min.x + pill_w, pill_min.y + pill_h);

        if (active) {
            dl->AddRectFilled(pill_min, pill_max, ui::Col32(pal_.secondaryContainer), pill_h * 0.5f);
        } else if (hovered) {
            dl->AddRectFilled(pill_min, pill_max, ui::Col32(pal_.onSurface, 0.08f), pill_h * 0.5f);
        }

        ImVec2 icon_c(p.x + width * 0.5f, pill_min.y + pill_h * 0.5f);
        ImU32 icon_col = active ? ui::Col32(pal_.onSecondaryContainer) : ui::Col32(pal_.onSurfaceVariant);
        float icon_s = 20.0f * scale_;

        if (item.page == NavPage::Installed) ui::DrawIconInstalled(dl, icon_c, icon_s, icon_col);
        else if (item.page == NavPage::Scan) ui::DrawIconFolderSearch(dl, icon_c, icon_s, icon_col);
        else ui::DrawIconGitHub(dl, icon_c, icon_s, icon_col);

        if (fonts_.small) ImGui::PushFont(fonts_.small);
        ImVec2 ts = ImGui::CalcTextSize(item.label);
        ImU32 txt_col = active ? ui::Col32(pal_.onSurface) : ui::Col32(pal_.onSurfaceVariant);
        dl->AddText(ImVec2(p.x + (width - ts.x) * 0.5f, pill_max.y + 5.0f * scale_), txt_col, item.label);
        if (fonts_.small) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void SkillManagerApp::DrawTopTargetHeader() {
    const float avail_w = ImGui::GetContentRegionAvail().x;

    // Title row
    const char* title = "Установленные скиллы";
    if (page_ == NavPage::Scan) title = "Поиск скиллов на диске";
    else if (page_ == NavPage::GitHub) title = "Импорт из GitHub";

    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextColored(pal_.onSurface, "%s", title);
    if (fonts_.title) ImGui::PopFont();

    ImGui::SameLine();
    if (fonts_.small) ImGui::PushFont(fonts_.small);
    std::string count_str = "  (" + std::to_string(CurrentSkillList().size()) + ")";
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 5.0f * scale_);
    ImGui::TextColored(pal_.onSurfaceVariant, "%s", count_str.c_str());
    if (fonts_.small) ImGui::PopFont();

    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale_));

    // Material You Target Environment Bar (Surface Container)
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal_.surfaceContainer);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 16.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale_, 10.0f * scale_));
    const float bar_h = std::round(target_env_ == TargetEnv::Custom ? 96.0f * scale_ : 56.0f * scale_);
    ImGui::BeginChild("##TargetBar", ImVec2(avail_w, bar_h), false, ImGuiWindowFlags_NoScrollbar);

    ImGui::SetCursorPos(ImVec2(14.0f * scale_, 10.0f * scale_));

    if (fonts_.small) ImGui::PushFont(fonts_.small);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(pal_.onSurfaceVariant, "Среда:");
    if (fonts_.small) ImGui::PopFont();

    ImGui::SameLine(0.0f, 10.0f * scale_);

    // Segmented button row
    const std::array<TargetEnv, 4> envs = {
        TargetEnv::Antigravity, TargetEnv::Codex, TargetEnv::OpenCode, TargetEnv::Custom
    };
    const std::array<const char*, 4> env_names = {
        "Antigravity", "Codex", "OpenCode", "Свой путь"
    };

    for (int i = 0; i < 4; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 6.0f * scale_);
        bool selected = (target_env_ == envs[i]);
        ImVec4 bg  = selected ? pal_.primaryContainer : pal_.surfaceContainerHigh;
        ImVec4 hov = selected ? pal_.primaryContainer : pal_.surfaceContainerTop;
        ImVec4 fg  = selected ? pal_.onPrimaryContainer : pal_.onSurfaceVariant;

        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 18.0f * scale_);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f * scale_, 6.0f * scale_));
        ImGui::PushStyleColor(ImGuiCol_Button, bg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal_.primaryContainer);
        ImGui::PushStyleColor(ImGuiCol_Text, fg);

        if (ImGui::Button(env_names[i])) {
            target_env_ = envs[i];
            RefreshInstalledList();
        }
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar(2);
    }

    // Active resolved path display + Open / Refresh buttons on right
    const float btn_pad_x = 18.0f * scale_;
    const float gap_btn   = 6.0f * scale_;
    if (target_env_ != TargetEnv::Custom) {
        float w_open = ImGui::CalcTextSize("Открыть").x + btn_pad_x * 2.0f;
        float w_ref  = ImGui::CalcTextSize("Обновить").x + btn_pad_x * 2.0f;
        float right_btns_w = w_open + gap_btn + w_ref;

        ImGui::SameLine(0.0f, 14.0f * scale_);
        std::string path_u8 = ActiveTargetPathUtf8();
        if (fonts_.mono) ImGui::PushFont(fonts_.mono);
        ImVec2 p_txt = ImGui::GetCursorScreenPos();
        float right_limit = ImGui::GetWindowPos().x + avail_w - right_btns_w - 22.0f * scale_;
        float line_y = p_txt.y + (ImGui::GetFrameHeight() - ImGui::GetTextLineHeight()) * 0.5f;
        if (right_limit > p_txt.x + 20.0f) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(ImVec2(p_txt.x, p_txt.y), ImVec2(right_limit, p_txt.y + ImGui::GetFrameHeight()), true);
            dl->AddText(ImVec2(p_txt.x, line_y), ui::Col32(pal_.onSurfaceVariant), path_u8.c_str());
            dl->PopClipRect();
        }
        if (fonts_.mono) ImGui::PopFont();

        ImGui::SameLine(avail_w - right_btns_w - 14.0f * scale_);
        if (ui::TonalPillButton("Открыть", pal_, scale_, ImVec2(w_open, 0))) {
            if (!OpenFolderInExplorer(ActiveTargetPathW())) {
                SetToast("Папка ещё не создана: " + path_u8, true);
            }
        }
        ImGui::SameLine(0.0f, gap_btn);
        if (ui::OutlinedPillButton("Обновить", pal_, scale_, ImVec2(w_ref, 0))) {
            RefreshInstalledList();
            SetToast("Список установленных скиллов обновлён.", false);
        }
    } else {
        // Custom path editor row
        float w_pick = ImGui::CalcTextSize("Выбрать...").x + btn_pad_x * 2.0f;
        float w_open = ImGui::CalcTextSize("Открыть").x + btn_pad_x * 2.0f;
        float btns_w = w_pick + gap_btn + w_open;

        ImGui::SetCursorPos(ImVec2(14.0f * scale_, 52.0f * scale_));
        ImGui::SetNextItemWidth(std::max(160.0f, avail_w - btns_w - 36.0f * scale_));
        if (fonts_.mono) ImGui::PushFont(fonts_.mono);
        if (ImGui::InputTextWithHint("##CustomTargetPath", "Введите путь к папке установки...",
                                     custom_path_buf_, sizeof(custom_path_buf_),
                                     ImGuiInputTextFlags_EnterReturnsTrue)) {
            custom_target_path_ = custom_path_buf_;
            RefreshInstalledList();
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            custom_target_path_ = custom_path_buf_;
            RefreshInstalledList();
        }
        if (fonts_.mono) ImGui::PopFont();

        ImGui::SameLine(0.0f, 8.0f * scale_);
        if (ui::TonalPillButton("Выбрать...", pal_, scale_, ImVec2(w_pick, 0))) {
            std::wstring picked;
            if (PickFolderDialog(hwnd_, L"Выберите папку для установки скиллов", picked)) {
                custom_target_path_ = WideToUtf8(picked);
                CopyStrToBuf(custom_target_path_, custom_path_buf_, sizeof(custom_path_buf_));
                RefreshInstalledList();
            }
        }
        ImGui::SameLine(0.0f, gap_btn);
        if (ui::OutlinedPillButton("Открыть", pal_, scale_, ImVec2(w_open, 0))) {
            if (!OpenFolderInExplorer(ActiveTargetPathW())) {
                SetToast("Папка не найдена: " + ActiveTargetPathUtf8(), true);
            }
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void SkillManagerApp::DrawMasterListPane(float width, float height) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal_.surfaceContainerLow);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 18.0f * scale_);
    ImGui::BeginChild("##MasterPane", ImVec2(width, height), false, ImGuiWindowFlags_NoScrollbar);

    const float pad = std::round(14.0f * scale_);
    const float inner_w = std::max(120.0f, width - pad * 2.0f);
    ImGui::SetCursorPos(ImVec2(pad, pad));

    ImGui::BeginGroup();

    // Context action controls per page
    if (page_ == NavPage::Scan) {
        if (fonts_.mono) ImGui::PushFont(fonts_.mono);
        float btn_pick_w = 105.0f * scale_;
        ImGui::SetNextItemWidth(std::max(100.0f, inner_w - btn_pick_w - 8.0f * scale_));
        ImGui::InputTextWithHint("##ScanRoot", "Папка для поиска SKILL.md...",
                                 scan_root_buf_, sizeof(scan_root_buf_));
        if (fonts_.mono) ImGui::PopFont();

        ImGui::SameLine(0.0f, 8.0f * scale_);
        if (ui::TonalPillButton("Обзор...", pal_, scale_, ImVec2(btn_pick_w, 0))) {
            std::wstring picked;
            if (PickFolderDialog(hwnd_, L"Выберите папку для рекурсивного поиска SKILL.md", picked)) {
                CopyStrToBuf(WideToUtf8(picked), scan_root_buf_, sizeof(scan_root_buf_));
            }
        }

        ImGui::Dummy(ImVec2(0, 4.0f * scale_));
        if (scanner_.IsRunning()) {
            if (ui::DangerPillButton("Остановить поиск", pal_, scale_)) {
                scanner_.Cancel();
            }
        } else {
            if (ui::FilledPillButton("Сканировать", pal_, scale_)) {
                std::wstring root_w = Utf8ToWide(scan_root_buf_);
                scanner_.StartScan(root_w, hwnd_, WM_APP_WAKE, 10);
            }
            if (!scanned_skills_.empty()) {
                ImGui::SameLine(0.0f, 8.0f * scale_);
                std::string all_lbl = "Установить все (" + std::to_string(scanned_skills_.size()) + ")";
                if (ui::TonalPillButton(all_lbl.c_str(), pal_, scale_)) {
                    TriggerInstallAll(scanned_skills_);
                }
            }
        }
        ImGui::Dummy(ImVec2(0, 6.0f * scale_));
    } else if (page_ == NavPage::GitHub) {
        if (fonts_.mono) ImGui::PushFont(fonts_.mono);
        ImGui::SetNextItemWidth(inner_w);
        bool enter_url = ImGui::InputTextWithHint("##GitHubUrl",
                                                  "https://github.com/owner/repo или owner/repo",
                                                  github_url_buf_, sizeof(github_url_buf_),
                                                  ImGuiInputTextFlags_EnterReturnsTrue);
        if (fonts_.mono) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4.0f * scale_));
        if (gh_importer_.IsRunning()) {
            if (ui::DangerPillButton("Отменить загрузку", pal_, scale_)) {
                gh_importer_.Cancel();
            }
        } else {
            bool click_fetch = ui::FilledPillButton("Загрузить с GitHub", pal_, scale_);
            if (click_fetch || enter_url) {
                GitHubSource src;
                std::string err;
                if (ParseGitHubUrl(github_url_buf_, src, err)) {
                    gh_importer_.StartImport(src, hwnd_, WM_APP_WAKE);
                } else {
                    SetToast(err, true);
                }
            }
            if (!github_skills_.empty()) {
                ImGui::SameLine(0.0f, 8.0f * scale_);
                std::string all_lbl = "Установить все (" + std::to_string(github_skills_.size()) + ")";
                if (ui::TonalPillButton(all_lbl.c_str(), pal_, scale_)) {
                    TriggerInstallAll(github_skills_);
                }
            }
        }
        ImGui::Dummy(ImVec2(0, 6.0f * scale_));
    }

    // Search filter pill
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 20.0f * scale_);
    ImGui::SetNextItemWidth(inner_w);
    ImGui::InputTextWithHint("##FilterSkills", "Фильтр по названию или описанию...",
                             filter_buf_, sizeof(filter_buf_));
    ImGui::PopStyleVar();

    ImGui::Dummy(ImVec2(0, 6.0f * scale_));

    // Scrollable list of skills
    float list_avail_h = std::max(80.0f, height - ImGui::GetCursorPosY() - pad);
    ImGui::BeginChild("##SkillsScroll", ImVec2(inner_w, list_avail_h), false);

    const auto& skills = CurrentSkillList();
    int& sel = CurrentSelectedIndex();
    std::vector<int> filtered = FilteredIndices();

    if (skills.empty()) {
        ImGui::Dummy(ImVec2(0, 24.0f * scale_));
        ImGui::PushTextWrapPos(inner_w - 12.0f * scale_);
        if (page_ == NavPage::Installed) {
            ImGui::TextColored(pal_.onSurfaceVariant,
                               "В выбранной среде пока нет установленных скиллов.\n"
                               "Перейдите в «Поиск» или «GitHub», чтобы добавить скиллы.");
        } else if (page_ == NavPage::Scan) {
            ImGui::TextColored(pal_.onSurfaceVariant,
                               "Выберите папку и нажмите «Сканировать», чтобы найти все SKILL.md.");
        } else {
            ImGui::TextColored(pal_.onSurfaceVariant,
                               "Вставьте ссылку на репозиторий или подпапку GitHub и нажмите «Загрузить».");
        }
        ImGui::PopTextWrapPos();
    } else if (filtered.empty()) {
        ImGui::Dummy(ImVec2(0, 16.0f * scale_));
        ImGui::TextColored(pal_.onSurfaceVariant, "Совпадений по фильтру не найдено.");
    } else {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (int idx : filtered) {
            const SkillEntry& s = skills[idx];
            bool is_sel = (idx == sel);

            float card_h = std::round(82.0f * scale_);
            float card_w = ImGui::GetContentRegionAvail().x - 2.0f * scale_;
            ImVec2 p = ImGui::GetCursorScreenPos();

            ImGui::PushID(idx);
            if (ImGui::InvisibleButton("##skill_card", ImVec2(card_w, card_h))) {
                sel = idx;
            }
            bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();

            ImVec4 bg_v = is_sel ? pal_.primaryContainer
                                 : (hovered ? pal_.surfaceContainerHigh : pal_.surfaceContainer);
            dl->AddRectFilled(p, ImVec2(p.x + card_w, p.y + card_h), ui::Col32(bg_v), 14.0f * scale_);
            if (is_sel) {
                dl->AddRect(p, ImVec2(p.x + card_w, p.y + card_h),
                            ui::Col32(pal_.primary, 0.7f), 14.0f * scale_, 0, 1.5f);
            }

            float tx = p.x + 14.0f * scale_;
            float ty = p.y + 10.0f * scale_;
            ImU32 title_col = is_sel ? ui::Col32(pal_.onPrimaryContainer) : ui::Col32(pal_.onSurface);
            ImU32 sub_col   = is_sel ? ui::Col32(pal_.onPrimaryContainer, 0.80f) : ui::Col32(pal_.onSurfaceVariant);

            // Status pill on right if installed (on Scan/GitHub) or scripts badge
            float badge_right = p.x + card_w - 12.0f * scale_;
            float title_max_x = badge_right;

            const char* badge_tag = nullptr;
            ImU32 badge_bg = 0;
            ImU32 badge_fg = 0;
            if (page_ != NavPage::Installed && s.already_installed) {
                badge_tag = "Установлен";
                badge_bg  = ui::Col32(pal_.tertiaryContainer);
                badge_fg  = ui::Col32(pal_.onTertiaryContainer);
            } else if (s.has_scripts) {
                badge_tag = "scripts/";
                badge_bg  = ui::Col32(pal_.warningContainer);
                badge_fg  = ui::Col32(pal_.warning);
            }

            if (badge_tag) {
                if (fonts_.small) ImGui::PushFont(fonts_.small);
                ImVec2 bsz = ImGui::CalcTextSize(badge_tag);
                float pw = bsz.x + 14.0f * scale_;
                float ph = bsz.y + 4.0f * scale_;
                title_max_x = badge_right - pw - 8.0f * scale_;
                dl->AddRectFilled(ImVec2(badge_right - pw, ty - 1.0f),
                                  ImVec2(badge_right, ty - 1.0f + ph),
                                  badge_bg, ph * 0.5f);
                dl->AddText(ImVec2(badge_right - pw + 7.0f * scale_, ty + 1.0f),
                            badge_fg, badge_tag);
                if (fonts_.small) ImGui::PopFont();
            }

            // Title clipped so it never collides with badge
            dl->PushClipRect(ImVec2(tx, ty), ImVec2(std::max(tx + 20.0f, title_max_x), ty + 24.0f * scale_), true);
            dl->AddText(ImVec2(tx, ty), title_col, s.name.c_str());
            dl->PopClipRect();

            // Description preview
            if (fonts_.small) ImGui::PushFont(fonts_.small);
            dl->PushClipRect(ImVec2(tx, ty + 22.0f * scale_), ImVec2(p.x + card_w - 14.0f * scale_, p.y + card_h - 8.0f * scale_), true);
            const char* desc = s.description.empty() ? s.folder_name.c_str() : s.description.c_str();
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                        ImVec2(tx, ty + 24.0f * scale_), sub_col, desc, nullptr,
                        card_w - 28.0f * scale_);
            dl->PopClipRect();
            if (fonts_.small) ImGui::PopFont();

            ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        }
    }

    ImGui::EndChild();
    ImGui::EndGroup();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void SkillManagerApp::DrawInspectorPane(float width, float height) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal_.surfaceContainer);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 18.0f * scale_);
    ImGui::BeginChild("##InspectorPane", ImVec2(width, height), false, ImGuiWindowFlags_NoScrollbar);

    const auto& skills = CurrentSkillList();
    int sel = CurrentSelectedIndex();

    if (sel < 0 || sel >= static_cast<int>(skills.size())) {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        const char* msg = "Выберите скилл слева для просмотра содержимого SKILL.md и установки";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        ImGui::SetCursorPos(ImVec2(std::max(24.0f, (avail.x - ts.x) * 0.5f), avail.y * 0.45f));
        ImGui::TextColored(pal_.onSurfaceVariant, "%s", msg);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        return;
    }

    const SkillEntry& skill = skills[sel];
    const float pad = std::round(20.0f * scale_);
    const float inner_w = std::max(180.0f, width - pad * 2.0f);

    ImGui::SetCursorPos(ImVec2(pad, pad));
    ImGui::BeginGroup();

    // Title
    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + inner_w);
    ImGui::TextColored(pal_.onSurface, "%s", skill.name.c_str());
    ImGui::PopTextWrapPos();
    if (fonts_.title) ImGui::PopFont();

    ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));

    // Folder + size + file count chips (wrap cleanly if narrow)
    if (fonts_.small) ImGui::PushFont(fonts_.small);
    auto place_chip = [&](const char* txt, ImU32 bg, ImU32 fg, bool first) {
        float chip_w = ImGui::CalcTextSize(txt).x + 20.0f * scale_;
        if (!first) {
            float cur_right = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
            if (cur_right + 6.0f * scale_ + chip_w <= pad + inner_w) {
                ImGui::SameLine(0.0f, 6.0f * scale_);
            }
        }
        ui::DrawStatusChip(txt, bg, fg, scale_);
    };

    place_chip(skill.folder_name.c_str(), ui::Col32(pal_.surfaceContainerHigh), ui::Col32(pal_.onSurfaceVariant), true);
    std::string stats = std::to_string(skill.file_count) + " файлов · " + FormatBytes(skill.total_bytes);
    place_chip(stats.c_str(), ui::Col32(pal_.surfaceContainerHigh), ui::Col32(pal_.onSurfaceVariant), false);

    if (skill.already_installed && page_ != NavPage::Installed) {
        place_chip("Уже установлен", ui::Col32(pal_.tertiaryContainer), ui::Col32(pal_.onTertiaryContainer), false);
    }
    if (skill.has_scripts) {
        place_chip("Скрипты не запускаются", ui::Col32(pal_.warningContainer), ui::Col32(pal_.warning), false);
    }
    if (fonts_.small) ImGui::PopFont();

    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));

    // Source folder path
    if (fonts_.mono) ImGui::PushFont(fonts_.mono);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + inner_w);
    ImGui::TextColored(pal_.onSurfaceVariant, "%s", WideToUtf8(skill.folder_path).c_str());
    ImGui::PopTextWrapPos();
    if (fonts_.mono) ImGui::PopFont();

    ImGui::Dummy(ImVec2(0.0f, 10.0f * scale_));

    // Primary Actions row
    if (page_ != NavPage::Installed) {
        std::string cta = skill.already_installed
                              ? (std::string("Обновить в ") + TargetEnvLabel(target_env_))
                              : (std::string("Установить в ") + TargetEnvLabel(target_env_));
        if (ui::FilledPillButton(cta.c_str(), pal_, scale_)) {
            TriggerInstallSingle(skill, false);
        }
        ImGui::SameLine(0.0f, 8.0f * scale_);
    } else {
        if (ui::DangerPillButton("Удалить скилл", pal_, scale_)) {
            pending_delete_ = skill;
            open_delete_modal_ = true;
        }
        ImGui::SameLine(0.0f, 8.0f * scale_);
    }

    if (ui::TonalPillButton("Открыть папку", pal_, scale_)) {
        if (!OpenFolderInExplorer(skill.folder_path)) {
            SetToast("Не удалось открыть папку скилла.", true);
        }
    }
    ImGui::SameLine(0.0f, 8.0f * scale_);
    if (ui::OutlinedPillButton("Копировать путь", pal_, scale_)) {
        ImGui::SetClipboardText(WideToUtf8(skill.folder_path).c_str());
        SetToast("Путь скопирован в буфер обмена.", false);
    }

    ImGui::Dummy(ImVec2(0.0f, 12.0f * scale_));

    // Inspector sub-tabs: SKILL.md | Файлы
    {
        auto draw_tab = [&](int id, const std::string& lbl) {
            bool active = (inspector_tab_ == id);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 16.0f * scale_);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f * scale_, 6.0f * scale_));
            ImGui::PushStyleColor(ImGuiCol_Button, active ? pal_.secondaryContainer : pal_.surfaceContainerLow);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal_.surfaceContainerHigh);
            ImGui::PushStyleColor(ImGuiCol_Text, active ? pal_.onSecondaryContainer : pal_.onSurfaceVariant);
            if (ImGui::Button(lbl.c_str())) inspector_tab_ = id;
            ImGui::PopStyleColor(3);
            ImGui::PopStyleVar(2);
        };
        draw_tab(0, "SKILL.md");
        ImGui::SameLine(0.0f, 6.0f * scale_);
        draw_tab(1, "Файлы (" + std::to_string(skill.file_count) + ")");
    }

    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));

    // Content area inside inspector
    float content_h = std::max(120.0f, height - ImGui::GetCursorPosY() - pad);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal_.surfaceContainerLow);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.0f * scale_);
    ImGui::BeginChild("##InspectorContent", ImVec2(inner_w, content_h), false);

    ImGui::SetCursorPos(ImVec2(14.0f * scale_, 12.0f * scale_));
    if (inspector_tab_ == 0) {
        if (fonts_.mono) ImGui::PushFont(fonts_.mono);
        ImGui::PushTextWrapPos(inner_w - 18.0f * scale_);
        ImGui::TextUnformatted(skill.body_markdown.c_str());
        ImGui::PopTextWrapPos();
        if (fonts_.mono) ImGui::PopFont();
    } else {
        if (fonts_.mono) ImGui::PushFont(fonts_.mono);
        for (const auto& f : skill.files) {
            bool is_scr = IsScriptRelativePath(f);
            ImGui::SetCursorPosX(14.0f * scale_);
            ImGui::TextColored(is_scr ? pal_.warning : pal_.onSurface, "%s", f.c_str());
        }
        if (skill.file_count > skill.files.size()) {
            ImGui::SetCursorPosX(14.0f * scale_);
            ImGui::TextColored(pal_.onSurfaceVariant, "... и ещё %zu файлов",
                               skill.file_count - skill.files.size());
        }
        if (fonts_.mono) ImGui::PopFont();
    }

    ImGui::Dummy(ImVec2(0.0f, 10.0f * scale_));
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::EndGroup();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void SkillManagerApp::DrawStatusBanner() {
    std::string text;
    bool is_error = false;
    bool show_progress = false;

    if (scanner_.IsRunning()) {
        show_progress = true;
        text = "Поиск SKILL.md... Проверено папок: " + std::to_string(scanner_.DirsScanned()) +
               " · Найдено скиллов: " + std::to_string(scanner_.SkillsFound());
    } else if (gh_importer_.IsRunning()) {
        show_progress = true;
        text = gh_importer_.CurrentStage();
        auto bytes = gh_importer_.BytesDownloaded();
        if (bytes > 0) text += " (" + FormatBytes(bytes) + ")";
    } else if (!toast_.text.empty()) {
        text = toast_.text;
        is_error = toast_.is_error;
    }

    if (text.empty()) return;

    float avail_w = ImGui::GetContentRegionAvail().x;
    float bar_h   = std::round(40.0f * scale_);

    ImVec4 bg = is_error ? pal_.errorContainer
                         : (show_progress ? pal_.primaryContainer : pal_.surfaceContainerHigh);
    ImVec4 fg = is_error ? pal_.onErrorContainer
                         : (show_progress ? pal_.onPrimaryContainer : pal_.onSurface);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.0f * scale_);
    ImGui::BeginChild("##StatusBanner", ImVec2(avail_w, bar_h), false, ImGuiWindowFlags_NoScrollbar);

    ImGui::SetCursorPos(ImVec2(14.0f * scale_, (bar_h - ImGui::GetTextLineHeight()) * 0.5f));
    ImGui::TextColored(fg, "%s", text.c_str());

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void SkillManagerApp::DrawModals() {
    if (open_delete_modal_) {
        ImGui::OpenPopup("Удалить скилл?");
        open_delete_modal_ = false;
    }
    if (open_overwrite_modal_) {
        ImGui::OpenPopup("Перезаписать скилл?");
        open_overwrite_modal_ = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.0f * scale_, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f * scale_, 20.0f * scale_));

    if (ImGui::BeginPopupModal("Удалить скилл?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PushTextWrapPos(432.0f * scale_);
        ImGui::TextColored(pal_.onSurface, "Удалить папку скилла «%s»?", pending_delete_.name.c_str());
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        if (fonts_.mono) ImGui::PushFont(fonts_.mono);
        ImGui::TextColored(pal_.onSurfaceVariant, "%s", WideToUtf8(pending_delete_.folder_path).c_str());
        if (fonts_.mono) ImGui::PopFont();
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        ImGui::TextColored(pal_.error, "Папка и все файлы внутри будут удалены безвозвратно.");
        ImGui::PopTextWrapPos();

        ImGui::Dummy(ImVec2(0.0f, 14.0f * scale_));
        if (ui::DangerPillButton("Удалить", pal_, scale_)) {
            ExecuteDeleteSelected();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(0.0f, 10.0f * scale_);
        if (ui::TonalPillButton("Отмена", pal_, scale_)) {
            pending_delete_ = SkillEntry{};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.0f * scale_, 0.0f));
    if (ImGui::BeginPopupModal("Перезаписать скилл?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PushTextWrapPos(432.0f * scale_);
        if (pending_installs_.size() == 1) {
            ImGui::TextColored(pal_.onSurface,
                               "В папке назначения уже есть скилл «%s». Заменить его содержимое?",
                               pending_installs_[0].folder_name.c_str());
        } else {
            ImGui::TextColored(pal_.onSurface,
                               "Некоторые из %zu скиллов уже существуют в папке назначения. Заменить их?",
                               pending_installs_.size());
        }
        ImGui::PopTextWrapPos();

        ImGui::Dummy(ImVec2(0.0f, 14.0f * scale_));
        if (ui::FilledPillButton("Заменить и установить", pal_, scale_)) {
            std::wstring target = ActiveTargetPathW();
            int ok = 0;
            std::string last_err;
            for (const auto& s : pending_installs_) {
                std::string err;
                if (InstallSkillFolder(s, target, true, err)) ++ok;
                else last_err = err;
            }
            RefreshInstalledList();
            if (ok == static_cast<int>(pending_installs_.size())) {
                SetToast("Установлено скиллов: " + std::to_string(ok), false);
            } else {
                SetToast("Установлено " + std::to_string(ok) + " из " + std::to_string(pending_installs_.size()) +
                             (last_err.empty() ? "" : (": " + last_err)),
                         true);
            }
            pending_installs_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(0.0f, 10.0f * scale_);
        if (ui::TonalPillButton("Отмена", pal_, scale_)) {
            pending_installs_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::PopStyleVar();
}

} // namespace skillmgr

#pragma once

#include "github_import.hpp"
#include "skill_model.hpp"
#include "skill_scanner.hpp"
#include "ui_theme.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <array>
#include <string>
#include <vector>

namespace skillmgr {

inline constexpr UINT WM_APP_WAKE = WM_APP + 1;

enum class NavPage {
    Installed = 0,
    Scan      = 1,
    GitHub    = 2
};

class SkillManagerApp {
public:
    void Initialize(HWND hwnd, float dpi_scale);
    void Shutdown();
    void OnDpiChanged(float new_scale);
    void OnWakeMessage();

    void RenderFrame();
    bool WantsContinuousRedraw() const;

private:
    struct ToastState {
        std::string text;
        bool        is_error = false;
        double      expires_at = 0.0;
    };

    void RefreshInstalledList();
    void RefreshInstalledFlags();
    std::wstring ActiveTargetPathW() const;
    std::string  ActiveTargetPathUtf8() const;

    void TriggerInstallSingle(const SkillEntry& skill, bool confirmed_overwrite);
    void TriggerInstallAll(const std::vector<SkillEntry>& list);
    void ExecuteDeleteSelected();

    void SetToast(const std::string& msg, bool is_error = false);

    // UI sections
    void DrawNavigationRail(float width, float height);
    void DrawTopTargetHeader();
    void DrawMasterListPane(float width, float height);
    void DrawInspectorPane(float width, float height);
    void DrawStatusBanner();
    void DrawModals();

    std::vector<SkillEntry>&       CurrentSkillList();
    const std::vector<SkillEntry>& CurrentSkillList() const;
    int&                           CurrentSelectedIndex();
    std::vector<int>               FilteredIndices() const;

    HWND          hwnd_ = nullptr;
    float         scale_ = 1.0f;
    ui::M3Palette pal_{};
    ui::Fonts     fonts_{};

    NavPage       page_ = NavPage::Installed;
    TargetEnv     target_env_ = TargetEnv::Antigravity;
    std::string   custom_target_path_;
    char          custom_path_buf_[1024]{};

    // Per-page state
    std::vector<SkillEntry> installed_skills_;
    int                     installed_sel_ = -1;

    std::vector<SkillEntry> scanned_skills_;
    int                     scan_sel_ = -1;
    char                    scan_root_buf_[1024]{};

    std::vector<SkillEntry> github_skills_;
    int                     github_sel_ = -1;
    char                    github_url_buf_[1024]{};
    std::wstring            github_staging_dir_;

    char                    filter_buf_[256]{};
    int                     inspector_tab_ = 0; // 0 = SKILL.md, 1 = Files

    // Async workers
    AsyncSkillScanner       scanner_;
    AsyncGitHubImporter     gh_importer_;

    // Modals
    bool                    open_delete_modal_ = false;
    SkillEntry              pending_delete_;

    bool                    open_overwrite_modal_ = false;
    std::vector<SkillEntry> pending_installs_;

    ToastState              toast_;
    double                  last_interaction_time_ = 0.0;
};

} // namespace skillmgr

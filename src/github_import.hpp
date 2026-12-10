#pragma once

#include "skill_model.hpp"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace skillmgr {

// Safely validates and extracts an in-memory ZIP archive into staging_dir.
bool SafeExtractZipToDir(const std::vector<std::uint8_t>& zip_bytes,
                         const std::wstring& staging_dir,
                         const std::atomic<bool>& cancel,
                         std::wstring& out_root_dir,
                         std::string& out_error);

class AsyncGitHubImporter {
public:
    AsyncGitHubImporter() = default;
    ~AsyncGitHubImporter();

    AsyncGitHubImporter(const AsyncGitHubImporter&) = delete;
    AsyncGitHubImporter& operator=(const AsyncGitHubImporter&) = delete;

    void StartImport(const GitHubSource& src, HWND notify_hwnd, UINT notify_msg);
    void Cancel();

    bool IsRunning() const { return running_.load(std::memory_order_acquire); }
    std::uint64_t BytesDownloaded() const { return bytes_downloaded_.load(std::memory_order_relaxed); }
    std::string CurrentStage();

    // Retrieves completed import result. staging_dir is owned by caller to clean up later (or on next import).
    bool TakeCompleted(std::vector<SkillEntry>& out_skills,
                       std::wstring& out_staging_dir,
                       std::string& out_error,
                       bool& out_cancelled);

    void CleanupStagingDir();

private:
    void WorkerMain(GitHubSource src, HWND notify_hwnd, UINT notify_msg);
    void SetStage(const std::string& s, HWND notify_hwnd, UINT notify_msg);

    std::thread                worker_;
    std::atomic<bool>          running_{false};
    std::atomic<bool>          cancel_{false};
    std::atomic<bool>          completed_{false};
    std::atomic<std::uint64_t> bytes_downloaded_{0};

    std::mutex                 mu_;
    std::string                stage_;
    std::vector<SkillEntry>    results_;
    std::wstring               staging_dir_;
    std::wstring               active_staging_dir_;
    std::string                error_;
    bool                       was_cancelled_{false};
};

} // namespace skillmgr

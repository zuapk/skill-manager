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

// Synchronously scans an installed skills root (bounded depth, skips junk/reparse points).
std::vector<SkillEntry> ScanSkillsSync(const std::wstring& root_dir, int max_depth = 3);

class AsyncSkillScanner {
public:
    AsyncSkillScanner() = default;
    ~AsyncSkillScanner();

    AsyncSkillScanner(const AsyncSkillScanner&) = delete;
    AsyncSkillScanner& operator=(const AsyncSkillScanner&) = delete;

    void StartScan(const std::wstring& root_dir, HWND notify_hwnd, UINT notify_msg, int max_depth = 10);
    void Cancel();

    bool IsRunning() const { return running_.load(std::memory_order_acquire); }
    std::uint64_t DirsScanned() const { return dirs_scanned_.load(std::memory_order_relaxed); }
    std::uint64_t SkillsFound() const { return skills_found_.load(std::memory_order_relaxed); }

    // Moves completed results if ready. Returns true if a new completed batch was retrieved.
    bool TakeCompleted(std::vector<SkillEntry>& out_skills, std::string& out_error, bool& out_cancelled);

private:
    void WorkerMain(std::wstring root_dir, HWND notify_hwnd, UINT notify_msg, int max_depth);

    std::thread             worker_;
    std::atomic<bool>       running_{false};
    std::atomic<bool>       cancel_{false};
    std::atomic<bool>       completed_{false};
    std::atomic<std::uint64_t> dirs_scanned_{0};
    std::atomic<std::uint64_t> skills_found_{0};

    std::mutex              mu_;
    std::vector<SkillEntry> results_;
    std::string             error_;
    bool                    was_cancelled_{false};
};

} // namespace skillmgr

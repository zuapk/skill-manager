#include "skill_scanner.hpp"
#include "path_safety.hpp"
#include "skill_ops.hpp"

#include <algorithm>
#include <array>
#include <cwchar>

namespace skillmgr {

static bool ShouldSkipDirName(const wchar_t* name) {
    static constexpr std::array<const wchar_t*, 10> kSkip = {
        L".git", L"node_modules", L"__pycache__", L".venv", L"venv",
        L"target", L"dist", L"$RECYCLE.BIN", L"System Volume Information", L".vs"
    };
    for (const wchar_t* s : kSkip) {
        if (_wcsicmp(name, s) == 0) return true;
    }
    return false;
}

static void WalkForSkills(const std::wstring& dir,
                          int depth,
                          int max_depth,
                          const std::atomic<bool>& cancel,
                          std::atomic<std::uint64_t>* dirs_counter,
                          std::atomic<std::uint64_t>* found_counter,
                          HWND notify_hwnd,
                          UINT notify_msg,
                          std::vector<SkillEntry>& out) {
    if (depth > max_depth || cancel.load(std::memory_order_relaxed)) return;

    if (dirs_counter) {
        auto n = dirs_counter->fetch_add(1, std::memory_order_relaxed) + 1;
        if (notify_hwnd && (n % 64 == 0)) {
            PostMessageW(notify_hwnd, notify_msg, 1, 0);
        }
    }

    std::wstring pattern = dir;
    if (!pattern.empty() && pattern.back() != L'\\') pattern.push_back(L'\\');
    pattern.push_back(L'*');

    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd,
                                FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;

    bool has_skill_md = false;
    std::vector<std::wstring> subdirs;

    do {
        if (cancel.load(std::memory_order_relaxed)) break;
        const wchar_t* fname = fd.cFileName;
        if (fname[0] == L'.' && (fname[1] == L'\0' || (fname[1] == L'.' && fname[2] == L'\0'))) {
            continue;
        }
        // Never follow junctions/symlinks
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            continue;
        }

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!ShouldSkipDirName(fname)) {
                std::wstring child = dir;
                if (!child.empty() && child.back() != L'\\') child.push_back(L'\\');
                child += fname;
                subdirs.push_back(std::move(child));
            }
        } else {
            if (_wcsicmp(fname, L"SKILL.md") == 0) {
                has_skill_md = true;
            }
        }
    } while (FindNextFileW(h, &fd));

    FindClose(h);

    if (cancel.load(std::memory_order_relaxed)) return;

    if (has_skill_md) {
        SkillEntry entry;
        if (LoadSkillFromFolder(dir, entry)) {
            out.push_back(std::move(entry));
            if (found_counter) {
                found_counter->fetch_add(1, std::memory_order_relaxed);
            }
            if (notify_hwnd) {
                PostMessageW(notify_hwnd, notify_msg, 1, 0);
            }
        }
        // A skill folder is a self-contained unit; do not recurse inside its scripts/references
        return;
    }

    for (const auto& sub : subdirs) {
        if (cancel.load(std::memory_order_relaxed)) break;
        WalkForSkills(sub, depth + 1, max_depth, cancel, dirs_counter, found_counter,
                      notify_hwnd, notify_msg, out);
    }
}

std::vector<SkillEntry> ScanSkillsSync(const std::wstring& root_dir, int max_depth) {
    std::vector<SkillEntry> out;
    std::wstring norm = NormalizeWinPath(root_dir);
    if (norm.empty()) return out;

    DWORD attr = GetFileAttributesW(norm.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return out;
    }

    std::atomic<bool> never_cancel{false};
    WalkForSkills(norm, 0, max_depth, never_cancel, nullptr, nullptr, nullptr, 0, out);

    std::sort(out.begin(), out.end(), [](const SkillEntry& a, const SkillEntry& b) {
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return out;
}

AsyncSkillScanner::~AsyncSkillScanner() {
    Cancel();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void AsyncSkillScanner::Cancel() {
    cancel_.store(true, std::memory_order_release);
}

void AsyncSkillScanner::StartScan(const std::wstring& root_dir, HWND notify_hwnd, UINT notify_msg, int max_depth) {
    Cancel();
    if (worker_.joinable()) {
        worker_.join();
    }

    cancel_.store(false, std::memory_order_release);
    completed_.store(false, std::memory_order_release);
    dirs_scanned_.store(0, std::memory_order_relaxed);
    skills_found_.store(0, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(mu_);
        results_.clear();
        error_.clear();
        was_cancelled_ = false;
    }

    running_.store(true, std::memory_order_release);
    worker_ = std::thread(&AsyncSkillScanner::WorkerMain, this, root_dir, notify_hwnd, notify_msg, max_depth);
}

void AsyncSkillScanner::WorkerMain(std::wstring root_dir, HWND notify_hwnd, UINT notify_msg, int max_depth) {
    std::vector<SkillEntry> found;
    std::string err;

    std::wstring norm = NormalizeWinPath(root_dir);
    DWORD attr = norm.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(norm.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        err = "Указанная папка не существует или недоступна.";
    } else {
        WalkForSkills(norm, 0, max_depth, cancel_, &dirs_scanned_, &skills_found_,
                      notify_hwnd, notify_msg, found);
        std::sort(found.begin(), found.end(), [](const SkillEntry& a, const SkillEntry& b) {
            return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
        });
    }

    bool cancelled = cancel_.load(std::memory_order_acquire);
    {
        std::lock_guard<std::mutex> lk(mu_);
        results_ = std::move(found);
        error_   = std::move(err);
        was_cancelled_ = cancelled;
    }
    running_.store(false, std::memory_order_release);
    completed_.store(true, std::memory_order_release);
    if (notify_hwnd) {
        PostMessageW(notify_hwnd, notify_msg, 0, 0);
    }
}

bool AsyncSkillScanner::TakeCompleted(std::vector<SkillEntry>& out_skills, std::string& out_error, bool& out_cancelled) {
    if (!completed_.exchange(false, std::memory_order_acq_rel)) {
        return false;
    }
    std::lock_guard<std::mutex> lk(mu_);
    out_skills    = std::move(results_);
    out_error     = std::move(error_);
    out_cancelled = was_cancelled_;
    results_.clear();
    error_.clear();
    return true;
}

} // namespace skillmgr

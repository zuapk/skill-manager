#include "path_safety.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cwctype>

namespace skillmgr {

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                     nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                        out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                     nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                        out.data(), needed);
    return out;
}

std::string FormatBytes(std::uint64_t bytes) {
    char buf[64];
    if (bytes < 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%llu Б", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f КБ", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f МБ", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return buf;
}

std::wstring GetUserHomeWide() {
    PWSTR profile = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &profile)) && profile) {
        std::wstring res(profile);
        CoTaskMemFree(profile);
        return res;
    }
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len);
    }
    return L"C:\\Users\\Public";
}

std::string GetUserHomeUtf8() {
    return WideToUtf8(GetUserHomeWide());
}

static bool DirExists(const std::wstring& p) {
    DWORD attr = GetFileAttributesW(p.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

std::wstring DefaultTargetPath(TargetEnv env) {
    std::wstring home = GetUserHomeWide();
    switch (env) {
    case TargetEnv::Antigravity: {
        // Antigravity Desktop uses ~/.gemini/config/skills (or legacy ~/.gemini/antigravity/skills)
        std::wstring modern = home + L"\\.gemini\\config\\skills";
        std::wstring legacy = home + L"\\.gemini\\antigravity\\skills";
        if (DirExists(modern)) return modern;
        if (DirExists(legacy)) return legacy;
        return modern;
    }
    case TargetEnv::Codex:
        return home + L"\\.codex\\skills";
    case TargetEnv::OpenCode:
        return home + L"\\.config\\opencode\\skills";
    case TargetEnv::Custom:
    default:
        return home;
    }
}

const char* TargetEnvLabel(TargetEnv env) {
    switch (env) {
    case TargetEnv::Antigravity: return "Antigravity Desktop";
    case TargetEnv::Codex:       return "Codex";
    case TargetEnv::OpenCode:    return "OpenCode";
    case TargetEnv::Custom:      return "Другой путь";
    default:                     return "Antigravity Desktop";
    }
}

static bool IsReservedWindowsName(const std::wstring& segment) {
    // Check base name before any '.'
    std::wstring upper;
    for (wchar_t ch : segment) {
        if (ch == L'.') break;
        upper.push_back(static_cast<wchar_t>(std::towupper(ch)));
    }
    static constexpr std::array<const wchar_t*, 22> kReserved = {
        L"CON", L"PRN", L"AUX", L"NUL",
        L"COM1", L"COM2", L"COM3", L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
        L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9"
    };
    for (const wchar_t* r : kReserved) {
        if (upper == r) return true;
    }
    return false;
}

static bool IsValidPathSegment(const std::wstring& seg) {
    if (seg.empty() || seg == L"." || seg == L"..") return false;
    if (seg.size() > 128) return false;
    if (seg.back() == L' ' || seg.back() == L'.') return false;

    for (wchar_t ch : seg) {
        if (ch < 32) return false;
        switch (ch) {
        case L'<': case L'>': case L':': case L'"':
        case L'/': case L'\\': case L'|': case L'?': case L'*':
            return false;
        default:
            break;
        }
    }
    if (IsReservedWindowsName(seg)) return false;
    return true;
}

bool IsValidSkillFolderName(const std::wstring& name) {
    return IsValidPathSegment(name);
}

bool IsSafeRelativeArchivePath(std::string_view rel_utf8, std::wstring& out_rel_w) {
    out_rel_w.clear();
    if (rel_utf8.empty() || rel_utf8.size() > 240) return false;
    for (char c : rel_utf8) {
        if (c == '\0') return false;
    }
    if (rel_utf8.front() == '/' || rel_utf8.front() == '\\') return false;
    if (rel_utf8.size() >= 2 && std::isalpha(static_cast<unsigned char>(rel_utf8[0])) && rel_utf8[1] == ':') {
        return false;
    }

    std::wstring wide = Utf8ToWide(std::string(rel_utf8));
    if (wide.empty()) return false;

    std::wstring built;
    std::size_t depth = 0;
    std::size_t start = 0;
    while (start < wide.size()) {
        std::size_t end = wide.find_first_of(L"/\\", start);
        if (end == std::wstring::npos) end = wide.size();
        std::wstring seg = wide.substr(start, end - start);
        if (seg.empty()) {
            // Trailing slash on directory entry is allowed, consecutive slashes are rejected
            if (end == wide.size() - 1) break;
            return false;
        }
        if (!IsValidPathSegment(seg)) return false;
        if (++depth > 24) return false;
        if (!built.empty()) built.push_back(L'\\');
        built += seg;
        if (end == wide.size()) break;
        start = end + 1;
    }
    if (built.empty()) return false;
    out_rel_w = std::move(built);
    return true;
}

std::wstring NormalizeWinPath(const std::wstring& path) {
    if (path.empty()) return {};
    DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) return {};
    std::wstring out(needed, L'\0');
    DWORD written = GetFullPathNameW(path.c_str(), needed, out.data(), nullptr);
    if (written == 0) return {};
    out.resize(written);
    // Strip trailing backslashes except for "X:\"
    while (out.size() > 3 && (out.back() == L'\\' || out.back() == L'/')) {
        out.pop_back();
    }
    return out;
}

static std::wstring ToLowerCopy(std::wstring s) {
    for (wchar_t& ch : s) ch = static_cast<wchar_t>(std::towlower(ch));
    return s;
}

bool IsPathStrictlyInside(const std::wstring& child, const std::wstring& parent) {
    std::wstring norm_child  = ToLowerCopy(NormalizeWinPath(child));
    std::wstring norm_parent = ToLowerCopy(NormalizeWinPath(parent));
    if (norm_child.empty() || norm_parent.empty()) return false;
    if (norm_child.size() <= norm_parent.size()) return false;
    if (norm_child.compare(0, norm_parent.size(), norm_parent) != 0) return false;
    if (norm_parent.back() == L'\\') return true;
    return norm_child[norm_parent.size()] == L'\\';
}

bool IsDangerousTargetPath(const std::wstring& path) {
    std::wstring norm = NormalizeWinPath(path);
    if (norm.empty()) return true;
    // Reject UNC roots or bare drive roots like "C:\" or "C:"
    if (norm.size() <= 3) return true;
    if (norm.rfind(L"\\\\", 0) == 0) {
        // Require at least \\server\share\subdir
        std::size_t slash1 = norm.find(L'\\', 2);
        if (slash1 == std::wstring::npos) return true;
        std::size_t slash2 = norm.find(L'\\', slash1 + 1);
        if (slash2 == std::wstring::npos) return true;
    }

    std::wstring low = ToLowerCopy(norm);
    wchar_t win_dir[MAX_PATH]{};
    if (GetWindowsDirectoryW(win_dir, MAX_PATH) > 0) {
        std::wstring win_low = ToLowerCopy(NormalizeWinPath(win_dir));
        if (low == win_low || IsPathStrictlyInside(low, win_low)) return true;
    }
    const std::wstring home_low = ToLowerCopy(NormalizeWinPath(GetUserHomeWide()));
    if (low == home_low) return true;

    if (low == L"c:\\program files" || low == L"c:\\program files (x86)" || low == L"c:\\users") {
        return true;
    }
    return false;
}

static std::string_view TrimSv(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
    return sv;
}

static bool IsSafeGitHubToken(std::string_view sv, bool allow_slash) {
    if (sv.empty() || sv.size() > 128) return false;
    if (sv.find("..") != std::string_view::npos) return false;
    for (char c : sv) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) || c == '-' || c == '_' || c == '.') continue;
        if (allow_slash && c == '/') continue;
        return false;
    }
    return true;
}

bool ParseGitHubUrl(std::string_view input, GitHubSource& out, std::string& out_error) {
    out = GitHubSource{};
    out_error.clear();
    input = TrimSv(input);
    if (input.empty()) {
        out_error = "Введите ссылку на репозиторий или папку GitHub.";
        return false;
    }

    // Strip optional fragment (#...) and query (?...)
    if (auto q = input.find_first_of("?#"); q != std::string_view::npos) {
        input = input.substr(0, q);
    }

    std::string_view path_part = input;
    if (path_part.rfind("https://", 0) == 0) {
        path_part.remove_prefix(8);
        if (path_part.rfind("www.", 0) == 0) path_part.remove_prefix(4);
        if (path_part.rfind("github.com/", 0) != 0) {
            out_error = "Поддерживаются только HTTPS-ссылки github.com.";
            return false;
        }
        path_part.remove_prefix(11);
    } else if (path_part.rfind("http://", 0) == 0) {
        out_error = "Небезопасная ссылка HTTP запрещена. Используйте HTTPS (https://github.com/...).";
        return false;
    } else if (path_part.rfind("github.com/", 0) == 0) {
        path_part.remove_prefix(11);
    } else if (path_part.find("://") != std::string_view::npos) {
        out_error = "Неподдерживаемый протокол или домен. Используйте ссылку github.com.";
        return false;
    }

    while (!path_part.empty() && path_part.front() == '/') path_part.remove_prefix(1);
    while (!path_part.empty() && path_part.back() == '/') path_part.remove_suffix(1);

    // Split into segments
    std::vector<std::string_view> segs;
    std::size_t pos = 0;
    while (pos < path_part.size()) {
        std::size_t next = path_part.find('/', pos);
        if (next == std::string_view::npos) next = path_part.size();
        auto seg = path_part.substr(pos, next - pos);
        if (!seg.empty()) segs.push_back(seg);
        pos = next + 1;
    }

    if (segs.size() < 2) {
        out_error = "Укажите ссылку вида https://github.com/owner/repo или owner/repo.";
        return false;
    }

    std::string_view owner = segs[0];
    std::string_view repo  = segs[1];
    if (repo.size() > 4 && repo.substr(repo.size() - 4) == ".git") {
        repo.remove_suffix(4);
    }

    if (!IsSafeGitHubToken(owner, false) || !IsSafeGitHubToken(repo, false) ||
        owner == "." || owner == ".." || repo == "." || repo == "..") {
        out_error = "Некорректное имя владельца или репозитория GitHub.";
        return false;
    }

    out.owner = std::string(owner);
    out.repo  = std::string(repo);

    if (segs.size() >= 4 && (segs[2] == "tree" || segs[2] == "blob")) {
        if (!IsSafeGitHubToken(segs[3], false) || segs[3] == "." || segs[3] == "..") {
            out_error = "Некорректное имя ветки или тега в ссылке GitHub.";
            return false;
        }
        out.ref = std::string(segs[3]);

        std::string sub;
        for (std::size_t i = 4; i < segs.size(); ++i) {
            if (!IsSafeGitHubToken(segs[i], false) || segs[i] == "." || segs[i] == "..") {
                out_error = "Небезопасный путь внутри репозитория GitHub.";
                return false;
            }
            if (!sub.empty()) sub.push_back('/');
            sub.append(segs[i]);
        }
        if (segs[2] == "blob" && !sub.empty()) {
            // If URL points directly to .../SKILL.md, keep parent folder as subpath
            std::size_t last_slash = sub.rfind('/');
            std::string_view fname = (last_slash == std::string::npos) ? std::string_view(sub) : std::string_view(sub).substr(last_slash + 1);
            if (fname == "SKILL.md" || fname == "skill.md") {
                out.is_blob_skill = true;
                sub = (last_slash == std::string::npos) ? std::string{} : sub.substr(0, last_slash);
            }
        }
        out.subpath = std::move(sub);
    } else if (segs.size() > 2) {
        out_error = "Ожидалась ссылка на корень репозитория или ветку (/tree/<ветка>/...).";
        return false;
    }

    return true;
}

bool IsScriptRelativePath(std::string_view rel_path) {
    std::string low;
    low.reserve(rel_path.size());
    for (char c : rel_path) {
        low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c == '\\' ? '/' : c))));
    }
    if (low.rfind("scripts/", 0) == 0 || low.find("/scripts/") != std::string::npos) {
        return true;
    }
    static constexpr std::array<std::string_view, 9> kExts = {
        ".ps1", ".bat", ".cmd", ".sh", ".py", ".js", ".ts", ".vbs", ".exe"
    };
    for (auto ext : kExts) {
        if (low.size() >= ext.size() && low.compare(low.size() - ext.size(), ext.size(), ext) == 0) {
            return true;
        }
    }
    return false;
}

} // namespace skillmgr

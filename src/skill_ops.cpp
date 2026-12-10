#include "skill_ops.hpp"
#include "path_safety.hpp"

#include <shobjidl.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <sstream>

namespace skillmgr {

static std::string TrimCopy(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

static std::string UnquoteYaml(std::string s) {
    s = TrimCopy(s);
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        s = s.substr(1, s.size() - 2);
    }
    return s;
}

static std::wstring JoinPath(const std::wstring& base, const std::wstring& leaf) {
    if (base.empty()) return leaf;
    if (base.back() == L'\\' || base.back() == L'/') return base + leaf;
    return base + L'\\' + leaf;
}

static std::wstring BaseName(const std::wstring& path) {
    std::wstring norm = NormalizeWinPath(path);
    if (norm.empty()) return {};
    std::size_t pos = norm.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? norm : norm.substr(pos + 1);
}

static bool ReadTextFileLimited(const std::wstring& path, std::size_t max_bytes, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        CloseHandle(h);
        return false;
    }
    std::size_t to_read = static_cast<std::size_t>(std::min<LONGLONG>(sz.QuadPart, static_cast<LONGLONG>(max_bytes)));
    out.resize(to_read);

    std::size_t total = 0;
    while (total < to_read) {
        DWORD chunk = 0;
        DWORD want = static_cast<DWORD>(std::min<std::size_t>(to_read - total, 65536));
        if (!ReadFile(h, out.data() + total, want, &chunk, nullptr) || chunk == 0) {
            break;
        }
        total += chunk;
    }
    out.resize(total);
    CloseHandle(h);

    // Strip UTF-8 BOM if present
    if (out.size() >= 3 &&
        static_cast<unsigned char>(out[0]) == 0xEF &&
        static_cast<unsigned char>(out[1]) == 0xBB &&
        static_cast<unsigned char>(out[2]) == 0xBF) {
        out.erase(0, 3);
    }
    return true;
}

bool ParseSkillMd(const std::wstring& skill_md_path, SkillEntry& out) {
    std::string raw;
    if (!ReadTextFileLimited(skill_md_path, 256 * 1024, raw)) {
        return false;
    }
    out.skill_md_path = skill_md_path;
    out.body_markdown = raw;

    // Parse YAML frontmatter if document begins with ---
    std::istringstream iss(raw);
    std::string line;
    if (std::getline(iss, line) && TrimCopy(line) == "---") {
        std::string current_key;
        std::string block_accum;
        bool in_block = false;

        auto flush_key = [&]() {
            if (!current_key.empty() && !block_accum.empty()) {
                std::string val = TrimCopy(block_accum);
                if (current_key == "name") out.name = val;
                else if (current_key == "description") out.description = val;
            }
            current_key.clear();
            block_accum.clear();
            in_block = false;
        };

        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string trimmed = TrimCopy(line);
            if (trimmed == "---") {
                flush_key();
                break;
            }

            if (in_block) {
                if (!line.empty() && (line[0] == ' ' || line[0] == '\t')) {
                    if (!block_accum.empty()) block_accum.push_back(' ');
                    block_accum += trimmed;
                    continue;
                } else {
                    flush_key();
                }
            }

            // Key: Value at top indentation
            if (!line.empty() && line[0] != ' ' && line[0] != '\t' && line[0] != '#') {
                std::size_t colon = line.find(':');
                if (colon != std::string::npos) {
                    std::string key = TrimCopy(std::string_view(line).substr(0, colon));
                    for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    std::string val = TrimCopy(std::string_view(line).substr(colon + 1));

                    if (val == ">" || val == ">-" || val == "|" || val == "|-") {
                        current_key = key;
                        in_block = true;
                        block_accum.clear();
                    } else {
                        val = UnquoteYaml(val);
                        if (key == "name" && !val.empty()) out.name = val;
                        else if (key == "description" && !val.empty()) out.description = val;
                    }
                }
            }
        }
    }

    // Fallback: extract first markdown heading or paragraph if frontmatter lacked them
    if (out.name.empty() || out.description.empty()) {
        std::istringstream bss(raw);
        bool skip_fm = false;
        bool first_line = true;
        while (std::getline(bss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string t = TrimCopy(line);
            if (first_line && t == "---") {
                skip_fm = true;
                first_line = false;
                continue;
            }
            first_line = false;
            if (skip_fm) {
                if (t == "---") skip_fm = false;
                continue;
            }
            if (t.empty()) continue;
            if (t[0] == '#') {
                if (out.name.empty()) {
                    std::size_t p = t.find_first_not_of("# \t");
                    if (p != std::string::npos) out.name = t.substr(p);
                }
                continue;
            }
            if (out.description.empty()) {
                out.description = t;
                if (out.description.size() > 220) {
                    out.description.resize(217);
                    out.description += "...";
                }
                break;
            }
        }
    }

    if (out.name.empty()) {
        out.name = out.folder_name;
    }
    return true;
}

static void InspectDirWalk(const std::wstring& base_dir, const std::wstring& rel_prefix,
                           SkillEntry& out, int depth) {
    if (depth > 20) return;

    std::wstring pattern = JoinPath(base_dir, L"*");
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd,
                                FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        const wchar_t* fname = fd.cFileName;
        if (fname[0] == L'.' && (fname[1] == L'\0' || (fname[1] == L'.' && fname[2] == L'\0'))) {
            continue;
        }
        // Never follow junctions/symlinks
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            continue;
        }

        std::wstring child_full = JoinPath(base_dir, fname);
        std::wstring child_rel  = rel_prefix.empty() ? std::wstring(fname) : (rel_prefix + L"/" + fname);

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            InspectDirWalk(child_full, child_rel, out, depth + 1);
        } else {
            ++out.file_count;
            std::uint64_t fsize = (static_cast<std::uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
            out.total_bytes += fsize;
            std::string rel_u8 = WideToUtf8(child_rel);
            if (IsScriptRelativePath(rel_u8)) {
                out.has_scripts = true;
            }
            if (out.files.size() < 2000) {
                out.files.push_back(std::move(rel_u8));
            }
        }
    } while (FindNextFileW(h, &fd));

    FindClose(h);
}

bool InspectSkillFolder(const std::wstring& folder_path, SkillEntry& out) {
    out.files.clear();
    out.total_bytes = 0;
    out.file_count  = 0;
    out.has_scripts = false;
    InspectDirWalk(folder_path, L"", out, 0);
    std::sort(out.files.begin(), out.files.end());
    return true;
}

bool LoadSkillFromFolder(const std::wstring& folder_path, SkillEntry& out) {
    std::wstring norm = NormalizeWinPath(folder_path);
    if (norm.empty()) return false;

    std::wstring md_path = JoinPath(norm, L"SKILL.md");
    DWORD attr = GetFileAttributesW(md_path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }

    out = SkillEntry{};
    out.folder_path = norm;
    out.folder_name = WideToUtf8(BaseName(norm));
    if (!ParseSkillMd(md_path, out)) {
        return false;
    }
    InspectSkillFolder(norm, out);
    return true;
}

static bool CreateDirChain(const std::wstring& dir) {
    std::wstring norm = NormalizeWinPath(dir);
    if (norm.empty()) return false;
    DWORD attr = GetFileAttributesW(norm.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) {
        return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    std::size_t pos = norm.find_last_of(L'\\');
    if (pos != std::wstring::npos && pos > 2) {
        if (!CreateDirChain(norm.substr(0, pos))) return false;
    }
    if (CreateDirectoryW(norm.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

static bool DeleteDirInternal(const std::wstring& dir, int depth) {
    if (depth > 32) return false;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return true;
    if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        // Remove the junction/symlink itself without descending into target
        return RemoveDirectoryW(dir.c_str()) != 0;
    }
    if ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_NORMAL);
        return DeleteFileW(dir.c_str()) != 0;
    }

    std::wstring pattern = JoinPath(dir, L"*");
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd,
                                FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    bool ok = true;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const wchar_t* fname = fd.cFileName;
            if (fname[0] == L'.' && (fname[1] == L'\0' || (fname[1] == L'.' && fname[2] == L'\0'))) {
                continue;
            }
            std::wstring child = JoinPath(dir, fname);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!DeleteDirInternal(child, depth + 1)) ok = false;
            } else {
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                if (!DeleteFileW(child.c_str())) ok = false;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_NORMAL);
    if (!RemoveDirectoryW(dir.c_str())) ok = false;
    return ok;
}

void DeleteDirectoryRecursiveSafe(const std::wstring& dir_path) {
    wchar_t tmp_buf[MAX_PATH]{};
    DWORD len = GetTempPathW(MAX_PATH, tmp_buf);
    if (len == 0) return;
    std::wstring tmp_root = NormalizeWinPath(tmp_buf);
    std::wstring norm_dir = NormalizeWinPath(dir_path);
    if (!IsPathStrictlyInside(norm_dir, tmp_root)) return;
    DeleteDirInternal(norm_dir, 0);
}

static bool CopyDirSafe(const std::wstring& src, const std::wstring& dst, int depth, std::string& out_error) {
    if (depth > 24) {
        out_error = "Превышена допустимая глубина вложенности папок.";
        return false;
    }
    if (!CreateDirChain(dst)) {
        out_error = "Не удалось создать папку назначения: " + WideToUtf8(dst);
        return false;
    }

    std::wstring pattern = JoinPath(src, L"*");
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd,
                                FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) {
        out_error = "Не удалось прочитать содержимое папки скилла.";
        return false;
    }

    bool ok = true;
    do {
        const wchar_t* fname = fd.cFileName;
        if (fname[0] == L'.' && (fname[1] == L'\0' || (fname[1] == L'.' && fname[2] == L'\0'))) {
            continue;
        }
        // Skip symlinks/reparse points for safety
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            continue;
        }
        std::wstring s_child = JoinPath(src, fname);
        std::wstring d_child = JoinPath(dst, fname);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!CopyDirSafe(s_child, d_child, depth + 1, out_error)) {
                ok = false;
                break;
            }
        } else {
            if (!CopyFileW(s_child.c_str(), d_child.c_str(), FALSE)) {
                out_error = "Ошибка копирования файла: " + WideToUtf8(fname);
                ok = false;
                break;
            }
        }
    } while (FindNextFileW(h, &fd));

    FindClose(h);
    return ok;
}

bool InstallSkillFolder(const SkillEntry& skill, const std::wstring& target_root,
                        bool overwrite, std::string& out_error) {
    out_error.clear();
    std::wstring norm_target = NormalizeWinPath(target_root);
    if (IsDangerousTargetPath(norm_target)) {
        out_error = "Недопустимая или системная папка установки.";
        return false;
    }

    std::wstring folder_w = Utf8ToWide(skill.folder_name);
    if (!IsValidSkillFolderName(folder_w)) {
        out_error = "Небезопасное имя папки скилла: " + skill.folder_name;
        return false;
    }

    std::wstring src_norm = NormalizeWinPath(skill.folder_path);
    DWORD src_attr = GetFileAttributesW(src_norm.c_str());
    if (src_attr == INVALID_FILE_ATTRIBUTES || (src_attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        out_error = "Исходная папка скилла не найдена.";
        return false;
    }

    if (!CreateDirChain(norm_target)) {
        out_error = "Не удалось создать целевую папку: " + WideToUtf8(norm_target);
        return false;
    }

    std::wstring dest = JoinPath(norm_target, folder_w);
    if (!IsPathStrictlyInside(dest, norm_target)) {
        out_error = "Обнаружена попытка выхода за пределы папки установки.";
        return false;
    }

    // Installing onto itself is a no-op error
    if (_wcsicmp(src_norm.c_str(), dest.c_str()) == 0) {
        out_error = "Скилл уже находится в выбранной папке установки.";
        return false;
    }

    DWORD dest_attr = GetFileAttributesW(dest.c_str());
    if (dest_attr != INVALID_FILE_ATTRIBUTES) {
        if (!overwrite) {
            out_error = "Скилл «" + skill.folder_name + "» уже установлен. Подтвердите замену.";
            return false;
        }
        if (!DeleteDirInternal(dest, 0)) {
            out_error = "Не удалось очистить существующую папку скилла перед обновлением.";
            return false;
        }
    }

    if (!CopyDirSafe(src_norm, dest, 0, out_error)) {
        return false;
    }
    return true;
}

bool DeleteInstalledSkill(const std::wstring& skill_folder, const std::wstring& target_root,
                          std::string& out_error) {
    out_error.clear();
    std::wstring norm_target = NormalizeWinPath(target_root);
    std::wstring norm_skill  = NormalizeWinPath(skill_folder);

    if (IsDangerousTargetPath(norm_target) || !IsPathStrictlyInside(norm_skill, norm_target)) {
        out_error = "Удаление запрещено: путь находится вне папки скиллов.";
        return false;
    }

    std::wstring md = JoinPath(norm_skill, L"SKILL.md");
    DWORD md_attr = GetFileAttributesW(md.c_str());
    if (md_attr == INVALID_FILE_ATTRIBUTES || (md_attr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        out_error = "В удаляемой папке отсутствует SKILL.md — операция отменена для безопасности.";
        return false;
    }

    if (!DeleteDirInternal(norm_skill, 0)) {
        out_error = "Не удалось полностью удалить папку скилла (возможно, файл занят другой программой).";
        return false;
    }
    return true;
}

bool PickFolderDialog(HWND owner, const wchar_t* title, std::wstring& out_path) {
    out_path.clear();
    HRESULT hr_init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool need_uninit = SUCCEEDED(hr_init);

    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL,
                                  IID_IFileOpenDialog, reinterpret_cast<void**>(&dlg));
    bool picked = false;
    if (SUCCEEDED(hr) && dlg) {
        DWORD opts = 0;
        if (SUCCEEDED(dlg->GetOptions(&opts))) {
            dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
        }
        if (title) dlg->SetTitle(title);

        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    out_path = path;
                    CoTaskMemFree(path);
                    picked = true;
                }
                item->Release();
            }
        }
        dlg->Release();
    }

    if (need_uninit) CoUninitialize();
    return picked;
}

bool OpenFolderInExplorer(const std::wstring& folder_path) {
    std::wstring norm = NormalizeWinPath(folder_path);
    if (norm.empty()) return false;
    DWORD attr = GetFileAttributesW(norm.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return false;
    }
    HINSTANCE res = ShellExecuteW(nullptr, L"open", norm.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(res) > 32;
}

} // namespace skillmgr

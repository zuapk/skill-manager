#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace skillmgr {

enum class TargetEnv {
    Antigravity = 0,
    Codex       = 1,
    OpenCode    = 2,
    Custom      = 3
};

struct SkillEntry {
    std::string  name;              // Display name (from frontmatter or folder name)
    std::string  description;       // Short description from frontmatter
    std::string  folder_name;       // UTF-8 basename of the folder holding SKILL.md
    std::wstring folder_path;       // Full Windows path to the folder holding SKILL.md
    std::wstring skill_md_path;     // Full path to SKILL.md
    std::string  body_markdown;     // Full SKILL.md text (capped for preview)
    std::vector<std::string> files; // Relative file paths inside folder_path
    std::uint64_t total_bytes = 0;
    std::size_t   file_count  = 0;
    bool          has_scripts = false;
    bool          already_installed = false;
};

struct GitHubSource {
    std::string owner;
    std::string repo;
    std::string ref;       // Empty means resolve repository default branch
    std::string subpath;   // Normalized forward-slash subpath inside repo (no leading/trailing /)
    bool        is_blob_skill = false;
};

std::string  WideToUtf8(const std::wstring& w);
std::wstring Utf8ToWide(const std::string& s);
std::string  FormatBytes(std::uint64_t bytes);
std::string  GetUserHomeUtf8();
std::wstring GetUserHomeWide();
std::wstring DefaultTargetPath(TargetEnv env);
const char*  TargetEnvLabel(TargetEnv env);

} // namespace skillmgr

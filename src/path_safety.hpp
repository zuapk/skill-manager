#pragma once

#include "skill_model.hpp"
#include <string>
#include <string_view>

namespace skillmgr {

// Validates a single folder/file name on Windows (rejects traversal, reserved device names, illegal chars).
bool IsValidSkillFolderName(const std::wstring& name);

// Validates a relative path from a ZIP archive and converts '/' to '\\' in out_rel_w.
// Rejects absolute paths, drive letters, '.', '..', NUL bytes, reserved names, and excessive depth.
bool IsSafeRelativeArchivePath(std::string_view rel_utf8, std::wstring& out_rel_w);

// Normalizes a Windows path (removes trailing slashes except drive root) via GetFullPathNameW.
std::wstring NormalizeWinPath(const std::wstring& path);

// Returns true if child is strictly nested inside parent (child != parent).
bool IsPathStrictlyInside(const std::wstring& child, const std::wstring& parent);

// Returns true if path points to a drive root, Windows directory, Program Files, or empty path.
bool IsDangerousTargetPath(const std::wstring& path);

// Parses https://github.com/owner/repo[/tree|blob/ref[/subpath]] or owner/repo shorthand.
bool ParseGitHubUrl(std::string_view input, GitHubSource& out, std::string& out_error);

// Checks if an extension or relative path corresponds to an executable/script (informational only).
bool IsScriptRelativePath(std::string_view rel_path);

} // namespace skillmgr

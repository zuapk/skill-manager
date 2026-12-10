#pragma once

#include "skill_model.hpp"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>

namespace skillmgr {

// Reads SKILL.md (up to 256 KB), extracts YAML frontmatter (name, description) and body text.
bool ParseSkillMd(const std::wstring& skill_md_path, SkillEntry& out);

// Populates out.files, out.total_bytes, out.file_count, out.has_scripts for out.folder_path.
// Skips reparse points (junctions/symlinks) for safety.
bool InspectSkillFolder(const std::wstring& folder_path, SkillEntry& out);

// Builds a full SkillEntry from a directory known to contain SKILL.md.
bool LoadSkillFromFolder(const std::wstring& folder_path, SkillEntry& out);

// Installs the entire skill folder into <target_root>/<skill.folder_name>.
// Never follows reparse points and never executes scripts.
bool InstallSkillFolder(const SkillEntry& skill, const std::wstring& target_root,
                        bool overwrite, std::string& out_error);

// Safely deletes an installed skill folder strictly inside target_root.
bool DeleteInstalledSkill(const std::wstring& skill_folder, const std::wstring& target_root,
                          std::string& out_error);

// Safely deletes a temporary staging directory (must be strictly inside %TEMP%).
void DeleteDirectoryRecursiveSafe(const std::wstring& dir_path);

// Opens a native Windows folder picker dialog.
bool PickFolderDialog(HWND owner, const wchar_t* title, std::wstring& out_path);

// Opens an existing directory in Windows Explorer (refuses files/scripts).
bool OpenFolderInExplorer(const std::wstring& folder_path);

} // namespace skillmgr

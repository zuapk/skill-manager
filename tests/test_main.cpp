#include "github_import.hpp"
#include "path_safety.hpp"
#include "skill_model.hpp"
#include "skill_ops.hpp"
#include "skill_scanner.hpp"
#include "miniz.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using namespace skillmgr;

static void TestGitHubUrlParsing() {
    GitHubSource src;
    std::string err;

    assert(ParseGitHubUrl("https://github.com/vercel-labs/agent-skills", src, err));
    assert(src.owner == "vercel-labs" && src.repo == "agent-skills" && src.ref.empty() && src.subpath.empty());

    assert(ParseGitHubUrl("owner/repo", src, err));
    assert(src.owner == "owner" && src.repo == "repo");

    assert(ParseGitHubUrl("https://github.com/org/repo/tree/main/skills/my-skill", src, err));
    assert(src.owner == "org" && src.repo == "repo" && src.ref == "main" && src.subpath == "skills/my-skill");

    assert(ParseGitHubUrl("https://github.com/org/repo/blob/dev/skills/demo/SKILL.md", src, err));
    assert(src.ref == "dev" && src.subpath == "skills/demo" && src.is_blob_skill);

    assert(!ParseGitHubUrl("http://github.com/org/repo", src, err));
    assert(!ParseGitHubUrl("https://evil.com/org/repo", src, err));
    assert(!ParseGitHubUrl("https://github.com/org/repo/tree/main/../../etc", src, err));
    std::printf("[PASS] TestGitHubUrlParsing\n");
}

static void TestPathAndArchiveSafety() {
    std::wstring rel;
    assert(IsSafeRelativeArchivePath("repo-main/skills/demo/SKILL.md", rel));
    assert(rel == L"repo-main\\skills\\demo\\SKILL.md");

    assert(!IsSafeRelativeArchivePath("../evil.txt", rel));
    assert(!IsSafeRelativeArchivePath("a/../../evil.txt", rel));
    assert(!IsSafeRelativeArchivePath("/etc/passwd", rel));
    assert(!IsSafeRelativeArchivePath("C:\\Windows\\system32\\cmd.exe", rel));
    assert(!IsSafeRelativeArchivePath("folder/CON/file.txt", rel));
    assert(!IsSafeRelativeArchivePath("folder/NUL.txt", rel));

    assert(IsValidSkillFolderName(L"frontend-design"));
    assert(!IsValidSkillFolderName(L".."));
    assert(!IsValidSkillFolderName(L"CON"));
    assert(!IsValidSkillFolderName(L"bad:name"));

    assert(IsDangerousTargetPath(L"C:\\"));
    assert(IsDangerousTargetPath(L"C:\\Windows\\System32"));
    assert(!IsDangerousTargetPath(L"C:\\Users\\Test\\skills"));

    assert(IsPathStrictlyInside(L"C:\\Temp\\skills\\demo", L"C:\\Temp\\skills"));
    assert(!IsPathStrictlyInside(L"C:\\Temp\\skills", L"C:\\Temp\\skills"));
    assert(!IsPathStrictlyInside(L"C:\\Temp\\skills2\\demo", L"C:\\Temp\\skills"));
    std::printf("[PASS] TestPathAndArchiveSafety\n");
}

static void TestSkillScanInstallDelete() {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    fs::path sandbox = fs::path(tmp) / ("skillmgr_test_" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(sandbox);

    fs::path src_root    = sandbox / "source_repo";
    fs::path skill_dir   = src_root / "nested" / "my-skill";
    fs::path scripts_dir = skill_dir / "scripts";
    fs::path target_root = sandbox / "target_skills";

    fs::create_directories(scripts_dir);
    fs::create_directories(target_root);

    {
        std::ofstream f(skill_dir / "SKILL.md");
        f << "---\n"
          << "name: test-skill\n"
          << "description: >-\n"
          << "  Тестовый скилл на русском языке.\n"
          << "---\n\n# Test Skill\nBody content.\n";
    }
    {
        std::ofstream f(scripts_dir / "helper.ps1");
        f << "Write-Output 'never run'\n";
    }

    auto found = ScanSkillsSync(src_root.wstring(), 5);
    assert(found.size() == 1);
    assert(found[0].name == "test-skill");
    assert(found[0].folder_name == "my-skill");
    assert(found[0].description == "Тестовый скилл на русском языке.");
    assert(found[0].has_scripts);
    assert(found[0].file_count == 2);

    std::string err;
    assert(InstallSkillFolder(found[0], target_root.wstring(), false, err));
    assert(fs::exists(target_root / "my-skill" / "SKILL.md"));
    assert(fs::exists(target_root / "my-skill" / "scripts" / "helper.ps1"));

    // Should refuse overwrite when overwrite=false
    assert(!InstallSkillFolder(found[0], target_root.wstring(), false, err));
    // Should succeed when overwrite=true
    assert(InstallSkillFolder(found[0], target_root.wstring(), true, err));

    // Installed scan finds it
    auto installed = ScanSkillsSync(target_root.wstring(), 2);
    assert(installed.size() == 1);
    assert(installed[0].name == "test-skill");

    // Delete outside target root must fail
    assert(!DeleteInstalledSkill(skill_dir.wstring(), target_root.wstring(), err));

    // Delete installed skill must succeed
    assert(DeleteInstalledSkill(installed[0].folder_path, target_root.wstring(), err));
    assert(!fs::exists(target_root / "my-skill"));

    fs::remove_all(sandbox);
    std::printf("[PASS] TestSkillScanInstallDelete\n");
}

static std::vector<std::uint8_t> BuildMemZip(const std::vector<std::pair<std::string, std::string>>& entries) {
    mz_zip_archive zip{};
    assert(mz_zip_writer_init_heap(&zip, 0, 0));
    for (const auto& [name, content] : entries) {
        assert(mz_zip_writer_add_mem(&zip, name.c_str(), content.data(), content.size(), MZ_DEFAULT_COMPRESSION));
    }
    void* buf = nullptr;
    size_t sz = 0;
    assert(mz_zip_writer_finalize_heap_archive(&zip, &buf, &sz));
    std::vector<std::uint8_t> out(static_cast<std::uint8_t*>(buf), static_cast<std::uint8_t*>(buf) + sz);
    mz_free(buf);
    mz_zip_writer_end(&zip);
    return out;
}

static void TestZipExtractionSafety() {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    fs::path sandbox = fs::path(tmp) / ("skillmgr_zip_test_" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(sandbox);
    fs::create_directories(sandbox);

    std::atomic<bool> cancel{false};
    std::wstring root_dir;
    std::string err;

    // 1. Valid archive extracts cleanly and strips single top-level repo folder
    auto good_zip = BuildMemZip({
        {"repo-main/skills/demo/SKILL.md", "---\nname: zip-demo\ndescription: From ZIP\n---\nHello\n"},
        {"repo-main/skills/demo/scripts/run.sh", "echo hi\n"}
    });
    fs::path good_stage = sandbox / "good";
    fs::create_directories(good_stage);
    assert(SafeExtractZipToDir(good_zip, good_stage.wstring(), cancel, root_dir, err));
    auto found = ScanSkillsSync(root_dir, 5);
    assert(found.size() == 1 && found[0].name == "zip-demo" && found[0].has_scripts);

    // 2. Malicious archive with path traversal must be rejected before writing any file
    auto bad_zip = BuildMemZip({
        {"repo-main/SKILL.md", "ok"},
        {"repo-main/../../pwned.txt", "evil"}
    });
    fs::path bad_stage = sandbox / "bad";
    fs::create_directories(bad_stage);
    assert(!SafeExtractZipToDir(bad_zip, bad_stage.wstring(), cancel, root_dir, err));
    assert(!fs::exists(sandbox / "pwned.txt"));
    assert(!fs::exists(bad_stage / "repo-main" / "SKILL.md"));

    fs::remove_all(sandbox);
    std::printf("[PASS] TestZipExtractionSafety\n");
}

int main() {
    TestGitHubUrlParsing();
    TestPathAndArchiveSafety();
    TestSkillScanInstallDelete();
    TestZipExtractionSafety();
    std::printf("All tests passed!\n");
    return 0;
}

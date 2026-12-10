#include "github_import.hpp"
#include "path_safety.hpp"
#include "skill_ops.hpp"
#include "skill_scanner.hpp"

#include <winhttp.h>
#include "miniz.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace skillmgr {

static constexpr std::size_t   kMaxDownloadBytes    = 64ULL * 1024ULL * 1024ULL;
static constexpr std::size_t   kMaxApiBytes         = 512ULL * 1024ULL;
static constexpr std::size_t   kMaxZipEntries       = 4096;
static constexpr std::uint64_t kMaxSingleFileBytes  = 16ULL * 1024ULL * 1024ULL;
static constexpr std::uint64_t kMaxUncompressedBytes = 128ULL * 1024ULL * 1024ULL;

struct HttpResult {
    DWORD status_code = 0;
    std::vector<std::uint8_t> body;
    std::string error;
};

static bool WinHttpGetHttps(const std::wstring& url_w,
                            std::size_t max_bytes,
                            const std::atomic<bool>& cancel,
                            std::atomic<std::uint64_t>* progress_bytes,
                            HWND notify_hwnd,
                            UINT notify_msg,
                            HttpResult& out) {
    out = HttpResult{};
    if (url_w.rfind(L"https://", 0) != 0) {
        out.error = "Разрешены только HTTPS-запросы.";
        return false;
    }

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName      = host;
    uc.dwHostNameLength  = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath       = path;
    uc.dwUrlPathLength   = static_cast<DWORD>(std::size(path));

    if (!WinHttpCrackUrl(url_w.c_str(), static_cast<DWORD>(url_w.size()), 0, &uc)) {
        out.error = "Не удалось разобрать URL для загрузки.";
        return false;
    }

    HINTERNET hSession = WinHttpOpen(L"SkillManager/1.0",
                                     WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        out.error = "Не удалось инициализировать WinHTTP.";
        return false;
    }

    WinHttpSetTimeouts(hSession, 10000, 15000, 15000, 30000);

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        out.error = "Не удалось подключиться к серверу GitHub.";
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, nullptr,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        out.error = "Не удалось создать HTTPS-запрос.";
        return false;
    }

    // Allow redirects only to HTTPS
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    const wchar_t* headers = L"Accept: application/vnd.github+json, application/octet-stream\r\n";
    BOOL sent = WinHttpSendRequest(hRequest, headers, static_cast<DWORD>(-1L),
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!sent || !WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        out.error = "Сетевая ошибка при обращении к GitHub (код " + std::to_string(err) + ").";
        return false;
    }

    DWORD status = 0;
    DWORD status_sz = sizeof(status);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);
    out.status_code = status;

    if (status < 200 || status >= 300) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        if (status == 404) out.error = "Репозиторий или ветка не найдены на GitHub (404).";
        else if (status == 403 || status == 429) out.error = "Ограничение запросов GitHub (" + std::to_string(status) + ").";
        else out.error = "Сервер GitHub вернул статус " + std::to_string(status) + ".";
        return false;
    }

    std::uint8_t buf[32768];
    DWORD avail = 0;
    while (!cancel.load(std::memory_order_relaxed)) {
        avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
            out.error = "Ошибка чтения ответа GitHub.";
            break;
        }
        if (avail == 0) break;

        DWORD to_read = std::min<DWORD>(avail, static_cast<DWORD>(sizeof(buf)));
        DWORD read_bytes = 0;
        if (!WinHttpReadData(hRequest, buf, to_read, &read_bytes)) {
            out.error = "Сбой при скачивании данных с GitHub.";
            break;
        }
        if (read_bytes == 0) break;

        if (out.body.size() + read_bytes > max_bytes) {
            out.error = "Превышен безопасный лимит размера архива (64 МБ).";
            break;
        }
        out.body.insert(out.body.end(), buf, buf + read_bytes);

        if (progress_bytes) {
            progress_bytes->store(out.body.size(), std::memory_order_relaxed);
            if (notify_hwnd) {
                PostMessageW(notify_hwnd, notify_msg, 1, 0);
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (cancel.load(std::memory_order_relaxed)) {
        out.error = "Загрузка отменена.";
        return false;
    }
    return out.error.empty();
}

static std::string ExtractJsonStringField(const std::string& json, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    std::size_t pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    std::size_t end = json.find('"', pos + 1);
    if (end == std::string::npos) return {};
    return json.substr(pos + 1, end - (pos + 1));
}

static bool CreateDirRecursiveW(const std::wstring& dir) {
    if (dir.empty()) return false;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) {
        return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    std::size_t pos = dir.find_last_of(L'\\');
    if (pos != std::wstring::npos && pos > 2) {
        if (!CreateDirRecursiveW(dir.substr(0, pos))) return false;
    }
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

static std::wstring CreateUniqueStagingDir() {
    wchar_t tmp[MAX_PATH]{};
    DWORD len = GetTempPathW(MAX_PATH, tmp);
    if (len == 0) return {};
    std::wstring base = NormalizeWinPath(tmp);
    static std::atomic<std::uint64_t> seq{1};
    std::uint64_t id = seq.fetch_add(1, std::memory_order_relaxed);
    std::wstring dir = base + L"\\SkillManager_gh_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(id);
    if (!CreateDirRecursiveW(dir)) return {};
    return dir;
}

bool SafeExtractZipToDir(const std::vector<std::uint8_t>& zip_bytes,
                         const std::wstring& staging_dir,
                         const std::atomic<bool>& cancel,
                         std::wstring& out_root_dir,
                         std::string& out_error) {
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, zip_bytes.data(), zip_bytes.size(), 0)) {
        out_error = "Скачанный файл не является корректным ZIP-архивом.";
        return false;
    }

    mz_uint num_files = mz_zip_reader_get_num_files(&zip);
    if (num_files == 0) {
        mz_zip_reader_end(&zip);
        out_error = "Архив репозитория пуст.";
        return false;
    }
    if (num_files > kMaxZipEntries) {
        mz_zip_reader_end(&zip);
        out_error = "В архиве слишком много файлов (лимит: 4096).";
        return false;
    }

    std::uint64_t total_uncompressed = 0;
    std::wstring top_folder_name;
    bool multiple_tops = false;

    // Pass 1: validate all entries before writing anything
    for (mz_uint i = 0; i < num_files; ++i) {
        if (cancel.load(std::memory_order_relaxed)) {
            mz_zip_reader_end(&zip);
            out_error = "Операция отменена.";
            return false;
        }
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st)) {
            mz_zip_reader_end(&zip);
            out_error = "Повреждённый заголовок файла в ZIP-архиве.";
            return false;
        }

        // Reject Unix symlinks (mode 0120000 stored in upper 16 bits of external_attr)
        std::uint32_t unix_mode = (st.m_external_attr >> 16) & 0xF000u;
        if (unix_mode == 0xA000u) {
            mz_zip_reader_end(&zip);
            out_error = "Архив содержит символическую ссылку — распаковка отклонена для безопасности.";
            return false;
        }

        std::wstring rel_w;
        if (!IsSafeRelativeArchivePath(st.m_filename, rel_w)) {
            mz_zip_reader_end(&zip);
            out_error = std::string("Обнаружен небезопасный путь в архиве: ") + st.m_filename;
            return false;
        }

        std::size_t slash = rel_w.find(L'\\');
        std::wstring first = (slash == std::wstring::npos) ? rel_w : rel_w.substr(0, slash);
        if (top_folder_name.empty()) top_folder_name = first;
        else if (top_folder_name != first) multiple_tops = true;

        if (!mz_zip_reader_is_file_a_directory(&zip, i)) {
            if (st.m_uncomp_size > kMaxSingleFileBytes) {
                mz_zip_reader_end(&zip);
                out_error = "Файл в архиве превышает лимит 16 МБ.";
                return false;
            }
            total_uncompressed += st.m_uncomp_size;
            if (total_uncompressed > kMaxUncompressedBytes) {
                mz_zip_reader_end(&zip);
                out_error = "Суммарный размер распакованных файлов превышает лимит 128 МБ.";
                return false;
            }
        }
    }

    // Pass 2: extract validated entries
    std::vector<std::uint8_t> file_buf;
    for (mz_uint i = 0; i < num_files; ++i) {
        if (cancel.load(std::memory_order_relaxed)) {
            mz_zip_reader_end(&zip);
            out_error = "Операция отменена.";
            return false;
        }
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st)) continue;

        std::wstring rel_w;
        if (!IsSafeRelativeArchivePath(st.m_filename, rel_w)) continue;

        std::wstring dest_path = staging_dir + L"\\" + rel_w;
        if (!IsPathStrictlyInside(dest_path, staging_dir)) {
            mz_zip_reader_end(&zip);
            out_error = "Нарушение границ временной папки при распаковке.";
            return false;
        }

        if (mz_zip_reader_is_file_a_directory(&zip, i)) {
            CreateDirRecursiveW(dest_path);
            continue;
        }

        std::size_t last_sep = dest_path.find_last_of(L'\\');
        if (last_sep != std::wstring::npos) {
            if (!CreateDirRecursiveW(dest_path.substr(0, last_sep))) {
                mz_zip_reader_end(&zip);
                out_error = "Не удалось создать подпапку при распаковке.";
                return false;
            }
        }

        file_buf.resize(static_cast<std::size_t>(st.m_uncomp_size));
        if (st.m_uncomp_size > 0) {
            if (!mz_zip_reader_extract_to_mem(&zip, i, file_buf.data(), file_buf.size(), 0)) {
                mz_zip_reader_end(&zip);
                out_error = "Ошибка распаковки файла из архива.";
                return false;
            }
        }

        HANDLE hf = CreateFileW(dest_path.c_str(), GENERIC_WRITE, 0, nullptr,
                                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf == INVALID_HANDLE_VALUE) {
            mz_zip_reader_end(&zip);
            out_error = "Не удалось записать распакованный файл на диск.";
            return false;
        }
        DWORD written = 0;
        bool write_ok = true;
        if (!file_buf.empty()) {
            write_ok = WriteFile(hf, file_buf.data(), static_cast<DWORD>(file_buf.size()), &written, nullptr) &&
                       written == file_buf.size();
        }
        CloseHandle(hf);
        if (!write_ok) {
            mz_zip_reader_end(&zip);
            out_error = "Ошибка записи файла при распаковке архива.";
            return false;
        }
    }

    mz_zip_reader_end(&zip);

    if (!multiple_tops && !top_folder_name.empty()) {
        std::wstring candidate = staging_dir + L"\\" + top_folder_name;
        DWORD attr = GetFileAttributesW(candidate.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            out_root_dir = candidate;
            return true;
        }
    }
    out_root_dir = staging_dir;
    return true;
}

AsyncGitHubImporter::~AsyncGitHubImporter() {
    Cancel();
    if (worker_.joinable()) {
        worker_.join();
    }
    CleanupStagingDir();
}

void AsyncGitHubImporter::Cancel() {
    cancel_.store(true, std::memory_order_release);
}

void AsyncGitHubImporter::CleanupStagingDir() {
    std::wstring dir;
    {
        std::lock_guard<std::mutex> lk(mu_);
        dir = std::move(active_staging_dir_);
        active_staging_dir_.clear();
    }
    if (!dir.empty()) {
        DeleteDirectoryRecursiveSafe(dir);
    }
}

void AsyncGitHubImporter::SetStage(const std::string& s, HWND notify_hwnd, UINT notify_msg) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        stage_ = s;
    }
    if (notify_hwnd) {
        PostMessageW(notify_hwnd, notify_msg, 1, 0);
    }
}

std::string AsyncGitHubImporter::CurrentStage() {
    std::lock_guard<std::mutex> lk(mu_);
    return stage_;
}

void AsyncGitHubImporter::StartImport(const GitHubSource& src, HWND notify_hwnd, UINT notify_msg) {
    Cancel();
    if (worker_.joinable()) {
        worker_.join();
    }
    CleanupStagingDir();

    cancel_.store(false, std::memory_order_release);
    completed_.store(false, std::memory_order_release);
    bytes_downloaded_.store(0, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(mu_);
        stage_ = "Подключение к GitHub...";
        results_.clear();
        staging_dir_.clear();
        error_.clear();
        was_cancelled_ = false;
    }

    running_.store(true, std::memory_order_release);
    worker_ = std::thread(&AsyncGitHubImporter::WorkerMain, this, src, notify_hwnd, notify_msg);
}

void AsyncGitHubImporter::WorkerMain(GitHubSource src, HWND notify_hwnd, UINT notify_msg) {
    std::vector<SkillEntry> found;
    std::wstring staging;
    std::string err;

    std::vector<std::string> candidate_refs;
    if (!src.ref.empty()) {
        candidate_refs.push_back(src.ref);
    } else {
        SetStage("Определение ветки репозитория...", notify_hwnd, notify_msg);
        std::string api_url = "https://api.github.com/repos/" + src.owner + "/" + src.repo;
        HttpResult api_res;
        if (WinHttpGetHttps(Utf8ToWide(api_url), kMaxApiBytes, cancel_, nullptr, nullptr, 0, api_res)) {
            std::string json(api_res.body.begin(), api_res.body.end());
            std::string def_branch = ExtractJsonStringField(json, "default_branch");
            if (!def_branch.empty()) candidate_refs.push_back(def_branch);
        }
        if (std::find(candidate_refs.begin(), candidate_refs.end(), "main") == candidate_refs.end()) {
            candidate_refs.push_back("main");
        }
        if (std::find(candidate_refs.begin(), candidate_refs.end(), "master") == candidate_refs.end()) {
            candidate_refs.push_back("master");
        }
    }

    HttpResult zip_res;
    bool downloaded = false;
    for (const auto& ref : candidate_refs) {
        if (cancel_.load(std::memory_order_relaxed)) break;
        SetStage("Скачивание архива (" + ref + ")...", notify_hwnd, notify_msg);
        bytes_downloaded_.store(0, std::memory_order_relaxed);

        std::string zip_url = "https://github.com/" + src.owner + "/" + src.repo + "/archive/" + ref + ".zip";
        if (WinHttpGetHttps(Utf8ToWide(zip_url), kMaxDownloadBytes, cancel_,
                            &bytes_downloaded_, notify_hwnd, notify_msg, zip_res)) {
            downloaded = true;
            break;
        }
        if (zip_res.status_code != 404) {
            break;
        }
    }

    if (!downloaded) {
        err = zip_res.error.empty() ? "Не удалось скачать репозиторий с GitHub." : zip_res.error;
    } else if (!cancel_.load(std::memory_order_relaxed)) {
        SetStage("Проверка и распаковка архива...", notify_hwnd, notify_msg);
        staging = CreateUniqueStagingDir();
        if (staging.empty()) {
            err = "Не удалось создать временную папку для распаковки.";
        } else {
            std::wstring repo_root;
            if (!SafeExtractZipToDir(zip_res.body, staging, cancel_, repo_root, err)) {
                DeleteDirectoryRecursiveSafe(staging);
                staging.clear();
            } else {
                // Free compressed ZIP buffer before scanning
                zip_res.body.clear();
                zip_res.body.shrink_to_fit();

                SetStage("Поиск SKILL.md в архиве...", notify_hwnd, notify_msg);
                std::wstring scan_root = repo_root;
                if (!src.subpath.empty()) {
                    std::wstring sub_w;
                    if (!IsSafeRelativeArchivePath(src.subpath, sub_w)) {
                        err = "Некорректный подпуть внутри репозитория.";
                    } else {
                        scan_root = repo_root + L"\\" + sub_w;
                        if (!IsPathStrictlyInside(scan_root, staging)) {
                            err = "Недопустимый подпуть репозитория.";
                        }
                    }
                }

                if (err.empty()) {
                    DWORD attr = GetFileAttributesW(scan_root.c_str());
                    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                        err = "Указанная папка в репозитории не найдена.";
                    } else {
                        found = ScanSkillsSync(scan_root, 10);
                        if (found.empty()) {
                            err = "В выбранном репозитории/папке не найдено ни одного SKILL.md.";
                        }
                    }
                }
            }
        }
    }

    bool cancelled = cancel_.load(std::memory_order_acquire);
    if (cancelled && !staging.empty()) {
        DeleteDirectoryRecursiveSafe(staging);
        staging.clear();
        found.clear();
    }

    {
        std::lock_guard<std::mutex> lk(mu_);
        results_            = std::move(found);
        staging_dir_        = staging;
        active_staging_dir_ = staging;
        error_              = std::move(err);
        was_cancelled_      = cancelled;
        stage_.clear();
    }

    running_.store(false, std::memory_order_release);
    completed_.store(true, std::memory_order_release);
    if (notify_hwnd) {
        PostMessageW(notify_hwnd, notify_msg, 0, 0);
    }
}

bool AsyncGitHubImporter::TakeCompleted(std::vector<SkillEntry>& out_skills,
                                          std::wstring& out_staging_dir,
                                          std::string& out_error,
                                          bool& out_cancelled) {
    if (!completed_.exchange(false, std::memory_order_acq_rel)) {
        return false;
    }
    std::lock_guard<std::mutex> lk(mu_);
    out_skills      = std::move(results_);
    out_staging_dir = std::move(staging_dir_);
    out_error       = std::move(error_);
    out_cancelled   = was_cancelled_;
    results_.clear();
    staging_dir_.clear();
    error_.clear();
    return true;
}

} // namespace skillmgr

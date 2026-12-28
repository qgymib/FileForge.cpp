#include "local_windows_filesystem.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <ranges>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <shlobj.h>
#include <windows.h>
#endif

namespace fileforge::vfs {

namespace {

#ifdef _WIN32

std::string to_utf8(const std::wstring &wide) {
    if (wide.empty())
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), result.data(), size,
                        nullptr, nullptr);
    return result;
}

std::wstring from_utf8(const std::string &utf8) {
    if (utf8.empty())
        return {};
    const int size =
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (size <= 0)
        return {};
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), result.data(),
                        size);
    return result;
}

ErrorCode map_win32_error(DWORD error) {
    switch (error) {
    case ERROR_SUCCESS:
        return ErrorCode::Ok;
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_DRIVE:
        return ErrorCode::NotFound;
    case ERROR_ACCESS_DENIED:
    case ERROR_PRIVILEGE_NOT_HELD:
        return ErrorCode::AccessDenied;
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        return ErrorCode::AlreadyExists;
    case ERROR_NOT_SUPPORTED:
    case ERROR_INVALID_FUNCTION:
        return ErrorCode::NotSupported;
    case ERROR_INVALID_PARAMETER:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
        return ErrorCode::InvalidArgument;
    case ERROR_OPERATION_ABORTED:
        return ErrorCode::Cancelled;
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
        return ErrorCode::QuotaExceeded;
    case ERROR_DIR_NOT_EMPTY:
        return ErrorCode::NotEmpty;
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        return ErrorCode::Busy;
    case ERROR_WRITE_PROTECT:
        return ErrorCode::ReadOnly;
    case ERROR_NOT_READY:
    case ERROR_BAD_NETPATH:
    case ERROR_NETNAME_DELETED:
        return ErrorCode::NetworkUnavailable;
    default:
        return ErrorCode::IoError;
    }
}

Result error_from_last_error() {
    const DWORD error = GetLastError();
    return Result::error(map_win32_error(error), "Windows API error", static_cast<int>(error));
}

std::optional<TimePoint> file_time_to_time_point(const FILETIME &ft) {
    ULARGE_INTEGER value;
    value.LowPart = ft.dwLowDateTime;
    value.HighPart = ft.dwHighDateTime;
    if (value.QuadPart == 0)
        return std::nullopt;
    // FILETIME is 100ns ticks since 1601-01-01 UTC.
    constexpr std::uint64_t kEpochDiff = 116444736000000000ULL;
    const std::uint64_t unix100ns = value.QuadPart - kEpochDiff;
    const auto nanos = std::chrono::nanoseconds(unix100ns * 100ULL);
    return TimePoint(std::chrono::duration_cast<std::chrono::system_clock::duration>(nanos));
}

FILETIME time_point_to_file_time(TimePoint point) {
    const auto duration =
        std::chrono::duration_cast<std::chrono::nanoseconds>(point.time_since_epoch()).count();
    const auto unix100ns = static_cast<std::uint64_t>(duration / 100);
    constexpr std::uint64_t kEpochDiff = 116444736000000000ULL;
    ULARGE_INTEGER value;
    value.QuadPart = unix100ns + kEpochDiff;
    FILETIME ft;
    ft.dwLowDateTime = value.LowPart;
    ft.dwHighDateTime = value.HighPart;
    return ft;
}

Capabilities entry_capabilities(bool isDir, bool writable) {
    Capabilities caps;
    caps.list = false;
    caps.stat = true;
    caps.read = !isDir;
    caps.write = !isDir && writable;
    caps.createDir = isDir && writable;
    caps.createFile = isDir && writable;
    caps.rename = writable;
    caps.del = writable;
    caps.copy = true;
    caps.move = true;
    caps.setMeta = !isDir && writable;
    caps.preview = !isDir && writable;
    caps.treeExpand = isDir;
    caps.resolve = true;
    return caps;
}

bool is_writable(const std::wstring &path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return false;
    return (attributes & FILE_ATTRIBUTE_READONLY) == 0;
}

void fill_entry_from_find_data(const std::wstring &fullPath, const WIN32_FIND_DATAW &data,
                               Entry &entry) {
    const std::wstring name = data.cFileName;
    entry.name = to_utf8(name);
    entry.url = Url::from_local_path(to_utf8(fullPath)).to_string();
    entry.isContainer = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    entry.category = entry.isContainer ? IconCategory::Folder : IconCategory::File;
    if (!entry.isContainer) {
        const std::wstring ext = std::wstring(std::filesystem::path(name).extension().wstring());
        if (ext == L".exe" || ext == L".com" || ext == L".bat" || ext == L".cmd" || ext == L".msi")
            entry.category = IconCategory::Executable;
        else if (ext == L".zip" || ext == L".7z" || ext == L".rar" || ext == L".tar" ||
                 ext == L".gz" || ext == L".bz2" || ext == L".xz")
            entry.category = IconCategory::Archive;
    }
    if (entry.isContainer)
        entry.capabilities = entry_capabilities(true, true);
    else
        entry.capabilities = entry_capabilities(false, is_writable(fullPath));
    const ULARGE_INTEGER size = {data.nFileSizeLow, data.nFileSizeHigh};
    entry.size = entry.isContainer ? std::optional<UInt64>{} : std::optional<UInt64>(size.QuadPart);
    entry.modified = file_time_to_time_point(data.ftLastWriteTime);
}

DriveKind to_drive_kind(UINT type) {
    switch (type) {
    case DRIVE_FIXED:
        return DriveKind::Fixed;
    case DRIVE_REMOVABLE:
        return DriveKind::Removable;
    case DRIVE_CDROM:
        return DriveKind::Optical;
    case DRIVE_REMOTE:
        return DriveKind::Network;
    default:
        return DriveKind::Unknown;
    }
}

/** Reads the drive volume label ("Local Disk", "Data", ...). */
std::wstring drive_label(wchar_t letter) {
    std::wstring root;
    root.push_back(letter);
    root += L":\\";
    std::array<wchar_t, MAX_PATH + 1> name = {};
    if (GetVolumeInformationW(root.c_str(), name.data(), MAX_PATH, nullptr, nullptr, nullptr,
                              nullptr, 0) != 0 &&
        name[0] != 0)
        return name.data();
    return {};
}

std::wstring drive_display_name(wchar_t letter) {
    std::wstring root;
    root.push_back(letter);
    root += L":\\";
    const UINT type = GetDriveTypeW(root.c_str());
    const std::wstring label = drive_label(letter);
    std::wstring letterText = std::wstring(1, letter) + L":";
    if (!label.empty())
        return label + L" (" + letterText + L")";
    switch (type) {
    case DRIVE_FIXED:
        return L"Local Disk (" + letterText + L")";
    case DRIVE_REMOVABLE:
        return L"Removable Disk (" + letterText + L")";
    case DRIVE_CDROM:
        return L"CD Drive (" + letterText + L")";
    case DRIVE_REMOTE:
        return L"Network Drive (" + letterText + L")";
    default:
        return letterText;
    }
}

std::wstring resolve_known_folder(REFKNOWNFOLDERID id, const wchar_t *fallback) {
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)) && path != nullptr) {
        std::wstring result = path;
        CoTaskMemFree(path);
        return result;
    }
    if (fallback != nullptr && fallback[0] != 0)
        return fallback;
    return {};
}

Entry known_folder_entry(REFKNOWNFOLDERID id, const wchar_t *fallbackPath,
                         const std::string &displayName, IconCategory category) {
    const std::wstring native = resolve_known_folder(id, fallbackPath);
    Entry entry;
    entry.name = displayName;
    if (!native.empty())
        entry.url = Url::from_local_path(to_utf8(native)).to_string();
    entry.isContainer = true;
    entry.category = category;
    entry.capabilities = entry_capabilities(true, true);
    return entry;
}

/** Creates a virtual entry for the Recycle Bin. */
Entry trash_entry() {
    Entry entry;
    entry.name = "Recycle Bin";
    entry.url = "vfs:///$Trash";
    entry.isContainer = true;
    entry.category = IconCategory::Trash;
    entry.capabilities = entry_capabilities(true, false);
    return entry;
}

std::wstring local_path_of(const Url &url) { return from_utf8(url.to_local_path()); }

Result require_local(const Url &url) {
    if (url.scheme() != "local")
        return Result::error(ErrorCode::NotSupported, "Provider only supports local URLs");
    if (url.to_local_path().empty())
        return Result::error(ErrorCode::InvalidArgument, "Empty local path");
    return Result::success();
}

Result copy_file_with_overwrite(const std::wstring &source, const std::wstring &destination,
                                bool overwrite) {
    const BOOL result = CopyFileW(source.c_str(), destination.c_str(), overwrite ? FALSE : TRUE);
    if (result == 0)
        return error_from_last_error();
    return Result::success();
}

Result move_file_with_overwrite(const std::wstring &source, const std::wstring &destination,
                                bool overwrite) {
    const DWORD flags =
        MoveFileExW(source.c_str(), destination.c_str(),
                    overwrite ? MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED : 0);
    if (flags == 0)
        return error_from_last_error();
    return Result::success();
}

#endif // _WIN32

std::string mime_type_for_name(const std::string &name) {
    const std::size_t dot = name.find_last_of('.');
    std::string extension;
    if (dot != std::string::npos)
        extension = name.substr(dot);
    std::ranges::transform(extension, extension.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (extension == ".txt" || extension == ".log" || extension == ".md" || extension == ".json" ||
        extension == ".cpp" || extension == ".h" || extension == ".cs" || extension == ".py" ||
        extension == ".js" || extension == ".ts" || extension == ".xml" || extension == ".yaml" ||
        extension == ".yml" || extension == ".ini" || extension == ".cfg")
        return "text/plain";
    if (extension == ".png")
        return "image/png";
    if (extension == ".jpg" || extension == ".jpeg")
        return "image/jpeg";
    if (extension == ".gif")
        return "image/gif";
    if (extension == ".bmp")
        return "image/bmp";
    if (extension == ".webp")
        return "image/webp";
    if (extension == ".svg")
        return "image/svg+xml";
    if (extension == ".pdf")
        return "application/pdf";
    if (extension == ".zip")
        return "application/zip";
    if (extension == ".7z")
        return "application/x-7z-compressed";
    if (extension == ".rar")
        return "application/vnd.rar";
    if (extension == ".exe" || extension == ".dll")
        return "application/octet-stream";
    if (extension == ".html" || extension == ".htm")
        return "text/html";
    if (extension == ".csv")
        return "text/csv";
    return "application/octet-stream";
}

bool looks_like_text(const std::string &sample) {
    if (sample.empty())
        return true;
    return std::ranges::all_of(sample, [](char c) {
        const auto ch = static_cast<unsigned char>(c);
        if (ch == 0)
            return false;
        return ch >= 0x20 || ch == '\n' || ch == '\r' || ch == '\t' || ch == 0x1B;
    });
}

} // namespace

struct LocalWindowsFileSystem::Impl {};

LocalWindowsFileSystem::LocalWindowsFileSystem() : impl_(std::make_unique<Impl>()) {}

LocalWindowsFileSystem::~LocalWindowsFileSystem() = default;

Result
LocalWindowsFileSystem::init(std::optional<std::reference_wrapper<CredentialStore>> credentials) {
    (void)credentials;
#ifndef _WIN32
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#else
    // Ensure the shell/paths used by root_header are available.
    return Result::success();
#endif
}

Capabilities LocalWindowsFileSystem::capabilities() const {
    Capabilities caps;
    caps.list = true;
    caps.stat = true;
    caps.read = true;
    caps.write = true;
    caps.createDir = true;
    caps.createFile = true;
    caps.rename = true;
    caps.del = true;
    caps.copy = true;
    caps.move = true;
    caps.setMeta = true;
    caps.preview = true;
    caps.treeExpand = true;
    caps.resolve = true;
    return caps;
}

std::vector<Entry> LocalWindowsFileSystem::root_header() const {
    std::vector<Entry> roots;
#ifdef _WIN32
    // "My Computer" root
    Entry computer;
    computer.name = "My Computer";
    computer.url = "vfs:///";
    computer.isContainer = true;
    computer.category = IconCategory::Computer;
    computer.capabilities = capabilities();
    roots.push_back(computer);

    // Drives
    const DWORD driveMask = GetLogicalDrives();
    for (wchar_t letter = L'A'; letter <= L'Z'; ++letter) {
        if ((driveMask & (1U << (letter - L'A'))) == 0)
            continue;
        std::wstring rootPath;
        rootPath.push_back(letter);
        rootPath += L":\\";
        const UINT type = GetDriveTypeW(rootPath.c_str());
        if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN)
            continue;
        Entry drive;
        drive.name = to_utf8(drive_display_name(letter));
        drive.url = Url::from_local_path(to_utf8(rootPath)).to_string();
        drive.isContainer = true;
        drive.category = IconCategory::Drive;
        drive.driveKind = to_drive_kind(type);
        drive.capabilities = entry_capabilities(true, true);
        roots.push_back(drive);
    }

    // Home virtual node with known folders
    Entry home;
    home.name = "Home";
    home.url = "vfs:///home";
    home.isContainer = true;
    home.category = IconCategory::Home;
    home.capabilities = capabilities();
    roots.push_back(home);

    roots.push_back(
        known_folder_entry(FOLDERID_Desktop, nullptr, "Desktop", IconCategory::Desktop));
    roots.push_back(
        known_folder_entry(FOLDERID_Documents, nullptr, "Documents", IconCategory::Documents));
    roots.push_back(
        known_folder_entry(FOLDERID_Downloads, nullptr, "Downloads", IconCategory::Downloads));
    roots.push_back(
        known_folder_entry(FOLDERID_Pictures, nullptr, "Pictures", IconCategory::Pictures));
    roots.push_back(known_folder_entry(FOLDERID_Music, nullptr, "Music", IconCategory::Music));
    roots.push_back(known_folder_entry(FOLDERID_Videos, nullptr, "Videos", IconCategory::Videos));

    roots.push_back(trash_entry());
#else
    (void)roots;
#endif
    return roots;
}

Result LocalWindowsFileSystem::list(const Url &dir, const ListOptions &options,
                                    std::vector<Entry> &out) {
#ifdef _WIN32
    out.clear();
    // Virtual root listings.
    if (dir.scheme() == "vfs") {
        if (dir.path() == "/") {
            out = root_header();
            return Result::success();
        }
        if (dir.path() == "/home") {
            for (const Entry &entry : root_header()) {
                if (entry.category == IconCategory::Desktop ||
                    entry.category == IconCategory::Documents ||
                    entry.category == IconCategory::Downloads ||
                    entry.category == IconCategory::Pictures ||
                    entry.category == IconCategory::Music ||
                    entry.category == IconCategory::Videos) {
                    out.push_back(entry);
                }
            }
            return Result::success();
        }
        return Result::error(ErrorCode::NotFound, "Unknown virtual directory");
    }

    Result check = require_local(dir);
    if (!check.ok())
        return check;

    const std::wstring path = local_path_of(dir);
    std::wstring pattern = path;
    if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/')
        pattern += L"\\";
    pattern += L"*";

    WIN32_FIND_DATAW data;
    HANDLE handle = FindFirstFileW(pattern.c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND)
            return Result::success();
        return Result::error(map_win32_error(error), "Failed to enumerate directory",
                             static_cast<int>(error));
    }

    do {
        const std::wstring name = data.cFileName;
        if (name == L"." || name == L"..")
            continue;
        if (!options.includeHidden && (data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0)
            continue;
        Entry entry;
        std::wstring fullPath = path;
        if (!name.empty() && !path.empty()) {
            if (path.back() == L'\\' || path.back() == L'/')
                fullPath += name;
            else
                fullPath += L"\\" + name;
        }
        fill_entry_from_find_data(fullPath, data, entry);
        out.push_back(std::move(entry));
    } while (FindNextFileW(handle, &data) != 0);

    FindClose(handle);

    if (options.sort) {
        std::ranges::sort(out, [](const Entry &a, const Entry &b) {
            if (a.isContainer != b.isContainer)
                return a.isContainer;
            return a.name < b.name;
        });
    }
    return Result::success();
#else
    (void)dir;
    (void)options;
    (void)out;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

Result LocalWindowsFileSystem::stat(const Url &target, Entry &out) {
#ifdef _WIN32
    if (target.scheme() == "vfs") {
        for (const Entry &entry : root_header()) {
            if (entry.url == target.to_string()) {
                out = entry;
                return Result::success();
            }
        }
        return Result::error(ErrorCode::NotFound, "Unknown virtual node");
    }
    Result check = require_local(target);
    if (!check.ok())
        return check;

    const std::wstring path = local_path_of(target);
    WIN32_FIND_DATAW data;
    HANDLE handle = FindFirstFileW(path.c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE)
        return error_from_last_error();
    FindClose(handle);

    fill_entry_from_find_data(path, data, out);
    out.url = target.to_string();
    return Result::success();
#else
    (void)target;
    (void)out;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

Result LocalWindowsFileSystem::resolve(const Url &target, Url &out) {
    out = target;
    return Result::success();
}

Result LocalWindowsFileSystem::open_read(const Url &target, ReadStreamPtr &out) {
#ifdef _WIN32
    Result check = require_local(target);
    if (!check.ok())
        return check;
    const std::wstring path = local_path_of(target);

    class WinReadStream final : public ReadStream {
      public:
        explicit WinReadStream(HANDLE handle, UInt64 size) : handle_(handle), size_(size) {}
        ~WinReadStream() override { close(); }
        Result read(UInt64 offset, std::size_t length, std::string &bytes) override {
            bytes.clear();
            LARGE_INTEGER distance;
            distance.QuadPart = static_cast<LONGLONG>(offset);
            if (SetFilePointerEx(handle_, distance, nullptr, FILE_BEGIN) == 0)
                return error_from_last_error();
            bytes.resize(length);
            DWORD readBytes = 0;
            if (ReadFile(handle_, bytes.data(), static_cast<DWORD>(length), &readBytes, nullptr) ==
                0)
                return error_from_last_error();
            bytes.resize(readBytes);
            return Result::success();
        }
        [[nodiscard]] std::optional<UInt64> size() const override { return size_; }
        void close() override {
            if (handle_ != INVALID_HANDLE_VALUE) {
                CloseHandle(handle_);
                handle_ = INVALID_HANDLE_VALUE;
            }
        }

      private:
        HANDLE handle_ = INVALID_HANDLE_VALUE;
        UInt64 size_ = 0;
    };

    HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return error_from_last_error();
    LARGE_INTEGER fileSize;
    if (GetFileSizeEx(handle, &fileSize) == 0) {
        CloseHandle(handle);
        return error_from_last_error();
    }
    out = std::make_unique<WinReadStream>(handle, static_cast<UInt64>(fileSize.QuadPart));
    return Result::success();
#else
    (void)target;
    (void)out;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

Result LocalWindowsFileSystem::open_write(const Url &target, WriteMode mode, WriteStreamPtr &out) {
#ifdef _WIN32
    Result check = require_local(target);
    if (!check.ok())
        return check;
    const std::wstring path = local_path_of(target);

    class WinWriteStream final : public WriteStream {
      public:
        explicit WinWriteStream(HANDLE handle) : handle_(handle) {}
        ~WinWriteStream() override { close(); }
        Result write(const char *data, std::size_t length, std::size_t &written) override {
            DWORD writtenBytes = 0;
            if (WriteFile(handle_, data, static_cast<DWORD>(length), &writtenBytes, nullptr) == 0)
                return error_from_last_error();
            written = writtenBytes;
            return Result::success();
        }
        Result flush() override { return Result::success(); }
        void close() override {
            if (handle_ != INVALID_HANDLE_VALUE) {
                CloseHandle(handle_);
                handle_ = INVALID_HANDLE_VALUE;
            }
        }

      private:
        HANDLE handle_ = INVALID_HANDLE_VALUE;
    };

    DWORD disposition = CREATE_NEW;
    switch (mode) {
    case WriteMode::Create:
        disposition = CREATE_NEW;
        break;
    case WriteMode::Overwrite:
        disposition = CREATE_ALWAYS;
        break;
    case WriteMode::Append:
        disposition = OPEN_ALWAYS;
        break;
    case WriteMode::Truncate:
        disposition = TRUNCATE_EXISTING;
        break;
    }

    HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, disposition,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return error_from_last_error();
    if (mode == WriteMode::Append) {
        LARGE_INTEGER zero;
        zero.QuadPart = 0;
        SetFilePointerEx(handle, zero, nullptr, FILE_END);
    }
    out = std::make_unique<WinWriteStream>(handle);
    return Result::success();
#else
    (void)target;
    (void)mode;
    (void)out;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

PreviewResult LocalWindowsFileSystem::preview(const Url &target, const PreviewOptions &options) {
    PreviewResult result;
    Entry entry;
    const Result statResult = stat(target, entry);
    if (!statResult.ok()) {
        result.result = statResult;
        return result;
    }
    if (entry.isContainer) {
        result.result = Result::error(ErrorCode::InvalidArgument, "Cannot preview a directory");
        return result;
    }

    result.size = entry.size;
    result.mimeType = mime_type_for_name(entry.name);
    result.result = Result::success();

    const std::string &mime = *result.mimeType;
    if (mime.starts_with("image/")) {
        result.kinds = {PreviewKind::Image, PreviewKind::MetadataOnly};
        return result;
    }
    if (mime.starts_with("text/")) {
        result.kinds = {PreviewKind::Text, PreviewKind::MetadataOnly};
        return result;
    }

    // Sniff the start of the file to decide text versus hex.
    ReadStreamPtr stream;
    if (open_read(target, stream).ok() && stream) {
        std::string sample;
        const UInt64 limit = options.maxBytes.value_or(4096);
        stream->read(0, static_cast<std::size_t>(std::min<UInt64>(limit, 4096)), sample);
        if (looks_like_text(sample))
            result.kinds = {PreviewKind::Text, PreviewKind::MetadataOnly};
        else
            result.kinds = {PreviewKind::Hex, PreviewKind::MetadataOnly};
    } else {
        result.kinds = {PreviewKind::MetadataOnly};
    }
    return result;
}

Result LocalWindowsFileSystem::icon(const Url &target, IconDescriptor &out) {
    Entry entry;
    Result statResult = stat(target, entry);
    if (!statResult.ok())
        return statResult;
    out = IconDescriptor{};
    out.category = entry.category;
    switch (entry.category) {
    case IconCategory::File:
    case IconCategory::Executable:
    case IconCategory::Archive:
        out.mimeType = mime_type_for_name(entry.name);
        break;
    case IconCategory::Folder:
        out.category = IconCategory::Folder;
        break;
    default:
        break;
    }
    return Result::success();
}

Result LocalWindowsFileSystem::create(const Url &target, CreateKind kind) {
#ifdef _WIN32
    Result check = require_local(target);
    if (!check.ok())
        return check;
    const std::wstring path = local_path_of(target);
    if (kind == CreateKind::Directory) {
        if (CreateDirectoryW(path.c_str(), nullptr) == 0)
            return error_from_last_error();
        return Result::success();
    }
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return error_from_last_error();
    CloseHandle(handle);
    return Result::success();
#else
    (void)target;
    (void)kind;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

Result LocalWindowsFileSystem::rename(const Url &target, const std::string &newName,
                                      RenameOptions options) {
#ifdef _WIN32
    Result check = require_local(target);
    if (!check.ok())
        return check;
    const std::wstring source = local_path_of(target);
    const std::wstring destination = local_path_of(target.with_name(newName));
    if (destination.empty())
        return Result::error(ErrorCode::InvalidArgument, "Invalid new name");
    const bool overwrite = options == RenameOptions::Overwrite;
    return move_file_with_overwrite(source, destination, overwrite);
#else
    (void)target;
    (void)newName;
    (void)options;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

Result LocalWindowsFileSystem::remove(const Url &target, const DeleteOptions &options) {
#ifdef _WIN32
    Result check = require_local(target);
    if (!check.ok())
        return check;
    const std::wstring path = local_path_of(target);
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return error_from_last_error();

    const bool isDirectory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (!isDirectory) {
        if (DeleteFileW(path.c_str()) == 0)
            return error_from_last_error();
        return Result::success();
    }

    if (!options.recursive) {
        if (RemoveDirectoryW(path.c_str()) == 0) {
            const DWORD error = GetLastError();
            if (error == ERROR_DIR_NOT_EMPTY)
                return Result::error(ErrorCode::NotEmpty, "Directory is not empty",
                                     static_cast<int>(error));
            return error_from_last_error();
        }
        return Result::success();
    }

    std::error_code ec;
    const auto removed = std::filesystem::remove_all(std::filesystem::path(path), ec);
    if (ec)
        return Result::error(ErrorCode::IoError, ec.message(), ec.value());
    (void)removed;
    return Result::success();
#else
    (void)target;
    (void)options;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

namespace {

#ifdef _WIN32
Result copy_entry_recursive(const std::wstring &source, const std::wstring &destination) {
    std::error_code ec;
    const std::filesystem::path src(source);
    const std::filesystem::path dst(destination);
    const bool isDirectory = std::filesystem::is_directory(src, ec);
    if (ec)
        return Result::error(ErrorCode::IoError, ec.message(), ec.value());
    if (!isDirectory)
        return copy_file_with_overwrite(source, destination, true);

    std::filesystem::create_directories(dst, ec);
    if (ec)
        return Result::error(ErrorCode::IoError, ec.message(), ec.value());
    for (const auto &entry : std::filesystem::recursive_directory_iterator(src, ec)) {
        if (ec)
            return Result::error(ErrorCode::IoError, ec.message(), ec.value());
        const std::filesystem::path relative = std::filesystem::relative(entry.path(), src, ec);
        if (ec)
            return Result::error(ErrorCode::IoError, ec.message(), ec.value());
        const std::filesystem::path targetPath = dst / relative;
        if (entry.is_directory()) {
            std::filesystem::create_directories(targetPath, ec);
            if (ec)
                return Result::error(ErrorCode::IoError, ec.message(), ec.value());
        } else {
            const Result result =
                copy_file_with_overwrite(entry.path().wstring(), targetPath.wstring(), true);
            if (!result.ok())
                return result;
        }
    }
    return Result::success();
}
#endif

Result resolve_conflict(const Url &destination, ConflictPolicy policy, std::wstring &outPath) {
#ifdef _WIN32
    const std::wstring destinationPath = local_path_of(destination);
    const DWORD attributes = GetFileAttributesW(destinationPath.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        outPath = destinationPath;
        return Result::success();
    }
    switch (policy) {
    case ConflictPolicy::Fail:
        return Result::error(ErrorCode::AlreadyExists, "Destination already exists");
    case ConflictPolicy::Overwrite:
        outPath = destinationPath;
        return Result::success();
    case ConflictPolicy::Skip:
        outPath.clear();
        return Result::success();
    case ConflictPolicy::Rename: {
        // Append (1), (2), ... until a free name is found.
        const Url parent = destination.parent();
        const std::string baseName = destination.file_name();
        for (int index = 1; index < 10000; ++index) {
            const std::string candidate = baseName + " (" + std::to_string(index) + ")";
            const std::wstring candidatePath = local_path_of(parent.child(candidate));
            if (GetFileAttributesW(candidatePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
                outPath = candidatePath;
                return Result::success();
            }
        }
        return Result::error(ErrorCode::AlreadyExists, "Could not find free name");
    }
    }
    outPath = destinationPath;
    return Result::success();
#else
    (void)destination;
    (void)policy;
    (void)outPath;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

} // namespace

Result LocalWindowsFileSystem::copy(const Url &source, const Url &destination,
                                    const CopyOptions &options) {
#ifdef _WIN32
    Result checkSource = require_local(source);
    if (!checkSource.ok())
        return checkSource;
    Result checkDestination = require_local(destination);
    if (!checkDestination.ok())
        return checkDestination;

    const std::wstring sourcePath = local_path_of(source);
    std::wstring targetPath;
    Result conflict = resolve_conflict(destination, options.conflict, targetPath);
    if (!conflict.ok())
        return conflict;
    if (targetPath.empty())
        return Result::success(); // Skip

    return copy_entry_recursive(sourcePath, targetPath);
#else
    (void)source;
    (void)destination;
    (void)options;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

Result LocalWindowsFileSystem::move(const Url &source, const Url &destination,
                                    const MoveOptions &options) {
#ifdef _WIN32
    Result checkSource = require_local(source);
    if (!checkSource.ok())
        return checkSource;
    Result checkDestination = require_local(destination);
    if (!checkDestination.ok())
        return checkDestination;

    const std::wstring sourcePath = local_path_of(source);
    std::wstring targetPath;
    Result conflict = resolve_conflict(destination, options.conflict, targetPath);
    if (!conflict.ok())
        return conflict;
    if (targetPath.empty())
        return Result::success(); // Skip

    // Try an atomic rename first (same volume), fall back to copy + delete.
    const Result moved = move_file_with_overwrite(sourcePath, targetPath,
                                                  options.conflict == ConflictPolicy::Overwrite);
    if (moved.ok())
        return Result::success();

    Result copied = copy_entry_recursive(sourcePath, targetPath);
    if (!copied.ok())
        return copied;
    const DeleteOptions deleteOptions;
    return remove(source, deleteOptions);
#else
    (void)source;
    (void)destination;
    (void)options;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

Result LocalWindowsFileSystem::set_meta(const Url &target, const Meta &changes, MetaMask mask,
                                        Meta &out) {
#ifdef _WIN32
    Result check = require_local(target);
    if (!check.ok())
        return check;
    const std::wstring path = local_path_of(target);

    if (has_flag(mask, MetaMask::ReadOnly) && changes.readOnly.has_value()) {
        DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES)
            return error_from_last_error();
        if (*changes.readOnly)
            attributes |= FILE_ATTRIBUTE_READONLY;
        else
            attributes &= ~FILE_ATTRIBUTE_READONLY;
        if (SetFileAttributesW(path.c_str(), attributes) == 0)
            return error_from_last_error();
    }

    if (has_flag(mask, MetaMask::Modified) || has_flag(mask, MetaMask::Accessed) ||
        has_flag(mask, MetaMask::Created)) {
        HANDLE handle =
            CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            return error_from_last_error();
        FILETIME created;
        FILETIME accessed;
        FILETIME modified;
        if (GetFileTime(handle, &created, &accessed, &modified) == 0) {
            CloseHandle(handle);
            return error_from_last_error();
        }
        if (has_flag(mask, MetaMask::Modified) && changes.modified.has_value())
            modified = time_point_to_file_time(*changes.modified);
        if (has_flag(mask, MetaMask::Accessed) && changes.accessed.has_value())
            accessed = time_point_to_file_time(*changes.accessed);
        if (has_flag(mask, MetaMask::Created) && changes.created.has_value())
            created = time_point_to_file_time(*changes.created);
        const BOOL ok = SetFileTime(handle, &created, &accessed, &modified);
        CloseHandle(handle);
        if (ok == 0)
            return error_from_last_error();
    }

    // Return the resulting metadata.
    WIN32_FIND_DATAW data;
    HANDLE handle = FindFirstFileW(path.c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE)
        return error_from_last_error();
    FindClose(handle);
    Entry entry;
    fill_entry_from_find_data(path, data, entry);
    out = Meta{};
    out.size = entry.size;
    out.modified = entry.modified;
    out.readOnly = (data.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0;
    out.capabilities = entry.capabilities;
    return Result::success();
#else
    (void)target;
    (void)changes;
    (void)mask;
    (void)out;
    return Result::error(ErrorCode::NotSupported, "LocalWindowsFileSystem requires Windows");
#endif
}

} // namespace fileforge::vfs

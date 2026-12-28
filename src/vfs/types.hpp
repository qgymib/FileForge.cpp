#ifndef FILEFORGE_VFS_TYPES_HPP
#define FILEFORGE_VFS_TYPES_HPP

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * @file types.hpp
 * @brief Platform-neutral value types shared across the VFS interface.
 *
 * @anchor vfs-utf8-convention
 * @section vfs-utf8 UTF-8 Encoding Contract (Normative)
 *
 * Every `std::string` in the VFS interface, including all parameters, return
 * values, and struct fields, is **UTF-8** encoded. This applies to file and
 * display names, URL components, diagnostic messages, metadata strings
 * (owner, group, MIME type), icon names, and credential fields. Providers
 * convert between UTF-8 and native representations at the platform boundary
 * (for example, UTF-16 `wchar_t` Win32 APIs on Windows) and must never leak
 * native or locale-dependent encodings across this interface. Stream content
 * (`ReadStream` / `WriteStream`) is raw binary and carries no encoding
 * semantics; see docs/vfs-design.md section 3.0.
 */

namespace fileforge::vfs {

/**
 * @brief Unsigned 64-bit size/count value used across the VFS.
 */
using UInt64 = std::uint64_t;

/**
 * @brief Wall-clock timestamp used for entry and metadata timestamps.
 */
using TimePoint = std::chrono::system_clock::time_point;

class Url;

/**
 * @brief Platform-independent error codes returned by VFS operations.
 *
 * These codes never correspond to native platform error values. Providers map
 * native failures (Win32 error codes, POSIX errno, protocol error codes) onto
 * this closed set; callers above the VFS branch only on these values.
 */
enum class ErrorCode : std::uint8_t {
    Ok,                     ///< The operation succeeded.
    NotFound,               ///< The target does not exist.
    AccessDenied,           ///< Permission to perform the operation was denied.
    AlreadyExists,          ///< The target already exists and overwrite was not requested.
    NotSupported,           ///< The operation is not supported by this provider or entry.
    InvalidArgument,        ///< A URL, name, or option was invalid.
    Cancelled,              ///< The operation was cancelled.
    Timeout,                ///< The operation timed out.
    IoError,                ///< A generic I/O failure occurred.
    ConnectionFailed,       ///< The remote endpoint could not be reached.
    AuthenticationRequired, ///< The endpoint requires credentials that were not supplied.
    AuthenticationFailed,   ///< The supplied credentials were rejected.
    ReadOnly,               ///< The target file system is read-only.
    NotEmpty,               ///< The directory is not empty (non-recursive delete).
    Busy,                   ///< The target is in use (sharing/lock violation).
    QuotaExceeded,          ///< Storage quota or disk space is exhausted.
    NetworkUnavailable,     ///< The network endpoint is currently unavailable.
    Unknown,                ///< An unclassified error occurred.
};

/**
 * @brief Result of a VFS operation: an error code plus diagnostic information.
 *
 * `code()` is the only field callers should branch on. `message()` is a
 * human-readable, locale-independent diagnostic string. `system_code()` is an
 * optional native code kept solely for logging and must not be used for
 * control flow.
 */
class Result {
  public:
    /** @brief Constructs a successful result. */
    Result() = default;

    /** @brief Creates a successful result (`ErrorCode::Ok`). */
    static Result success() { return Result{}; }

    /**
     * @brief Creates an error result.
     * @param code Platform-independent error code.
     * @param message Human-readable diagnostic message in English, UTF-8 encoded.
     * @param systemCode Optional native error code for diagnostics only.
     * @return A `Result` carrying the error.
     */
    static Result error(ErrorCode code, std::string message,
                        std::optional<int> systemCode = std::nullopt) {
        Result result;
        result.code_ = code;
        result.message_ = std::move(message);
        result.systemCode_ = systemCode;
        return result;
    }

    /** @brief Returns true when the result is `ErrorCode::Ok`. */
    [[nodiscard]] bool ok() const { return code_ == ErrorCode::Ok; }

    /** @brief Returns true when the result is `ErrorCode::Ok`, for boolean checks. */
    explicit operator bool() const { return ok(); }

    /** @brief Returns the platform-independent error code. */
    [[nodiscard]] ErrorCode code() const { return code_; }

    /**
     * @brief Returns the diagnostic message.
     * @return Human-readable English message, UTF-8 encoded.
     */
    [[nodiscard]] const std::string &message() const { return message_; }

    /**
     * @brief Returns the optional native error code (diagnostics only).
     * @note Never branch on this value; it exists for logging only.
     */
    [[nodiscard]] const std::optional<int> &system_code() const { return systemCode_; }

  private:
    ErrorCode code_ = ErrorCode::Ok;
    std::string message_;
    std::optional<int> systemCode_;
};

/**
 * @brief Semantic category of a node or entry, used as the cross-platform icon
 *        representation.
 *
 * Providers report categories instead of platform icon handles. Platform icon
 * layers translate a category (plus MIME type) into a native icon.
 */
enum class IconCategory : std::uint8_t {
    Invalid,          ///< No category was determined.
    Folder,           ///< A regular directory.
    FolderOpen,       ///< A directory in its expanded state.
    File,             ///< A regular file.
    Executable,       ///< An executable or program file.
    Archive,          ///< An archive/container file.
    Drive,            ///< A storage drive; refined by `DriveKind`.
    NetworkHost,      ///< A host on the network.
    NetworkShare,     ///< A network share.
    NetworkWorkspace, ///< A network browsing root (aggregates hosts).
    Home,             ///< The user's home folder.
    Desktop,          ///< The desktop folder.
    Documents,        ///< The documents folder.
    Downloads,        ///< The downloads folder.
    Music,            ///< The music folder.
    Pictures,         ///< The pictures folder.
    Videos,           ///< The videos folder.
    Trash,            ///< The recycle bin / trash.
    Computer,         ///< The top-level "My Computer" container.
    SpecialVirtual,   ///< A virtual node without a more specific category.
    GenericFile,      ///< A file whose type is unknown.
};

/**
 * @brief Refines `IconCategory::Drive` with the kind of storage medium.
 */
enum class DriveKind : std::uint8_t {
    Unknown,   ///< Drive kind is unknown.
    Fixed,     ///< A fixed (local) disk.
    Removable, ///< A removable drive.
    Optical,   ///< An optical drive.
    Network,   ///< A network-mounted drive.
};

/**
 * @brief Describes which operations are supported by a provider or an entry.
 *
 * Used at provider level, at entry level, and by the UI to enable or disable
 * actions without probing with failing calls.
 */
struct Capabilities {
    bool list = false;       ///< Can enumerate directory contents.
    bool stat = false;       ///< Can return metadata.
    bool read = false;       ///< Can open and read content.
    bool write = false;      ///< Can create and overwrite content.
    bool createDir = false;  ///< Can create directories.
    bool createFile = false; ///< Can create files.
    bool rename = false;     ///< Can rename entries.
    bool del = false;        ///< Can delete entries.
    bool copy = false;       ///< Can copy entries within the provider.
    bool move = false;       ///< Can move/rename entries within the provider.
    bool setMeta = false;    ///< Can change metadata (times, permissions, attributes).
    bool preview = false;    ///< Supports content preview.
    bool treeExpand = false; ///< Directory can be lazily expanded in the tree.
    bool resolve = false;    ///< Supports resolving aliases (symlinks, shortcuts).
};

/**
 * @brief One item returned by listing or stat.
 *
 * The minimal data needed to display an entry in a pane or tree node.
 */
struct Entry {
    std::string url;          ///< Canonical identifier of the entry (UTF-8 encoded URL string).
    std::string name;         ///< Display name (file name or virtual-node label), UTF-8 encoded.
    bool isContainer = false; ///< True for directories and expandable virtual nodes.
    IconCategory category =
        IconCategory::Invalid;                ///< Semantic category for icon and classification.
    DriveKind driveKind = DriveKind::Unknown; ///< Drive refinement when `category == Drive`.
    std::optional<UInt64> size;               ///< Size in bytes, when known.
    std::optional<TimePoint> modified;        ///< Last modification time, when known.
    Capabilities capabilities;                ///< Operations supported for this entry.
};

/**
 * @brief A richer tree node extending an entry with hierarchy hints.
 */
struct Node {
    Entry entry;                         ///< Entry data.
    std::optional<std::string> parent;   ///< Parent URL in the logical tree, if meaningful.
    std::optional<bool> hasChildrenHint; ///< Provider's hint whether expansion is worthwhile.
};

/**
 * @brief Platform-neutral permission bits for an entry.
 */
struct Permissions {
    bool ownerRead = false;    ///< Owner read permission.
    bool ownerWrite = false;   ///< Owner write permission.
    bool ownerExecute = false; ///< Owner execute permission.
    bool groupRead = false;    ///< Group read permission.
    bool groupWrite = false;   ///< Group write permission.
    bool groupExecute = false; ///< Group execute permission.
    bool otherRead = false;    ///< Others read permission.
    bool otherWrite = false;   ///< Others write permission.
    bool otherExecute = false; ///< Others execute permission.
};

/**
 * @brief Full metadata returned by `stat` or used by `set_meta`.
 *
 * Every field is optional and filled only when the provider knows it. Missing
 * fields mean "unknown" and are never fabricated.
 */
struct Meta {
    std::optional<UInt64> size;             ///< Size in bytes.
    std::optional<TimePoint> modified;      ///< Last modification time.
    std::optional<TimePoint> accessed;      ///< Last access time.
    std::optional<TimePoint> created;       ///< Creation time.
    std::optional<bool> readOnly;           ///< Read-only attribute.
    std::optional<Permissions> permissions; ///< Platform-neutral permission bits.
    std::optional<std::string> owner;       ///< Owner identity, UTF-8 encoded, when meaningful.
    std::optional<std::string> group;       ///< Group identity, UTF-8 encoded, when meaningful.
    std::optional<std::string> mimeType;    ///< MIME type, ASCII subset of UTF-8, when detected.
    Capabilities capabilities;              ///< Supported operations.
};

/** @brief Computes a single bit for value (0..31). */
constexpr unsigned int bit(unsigned int value) { return 1U << value; }

/**
 * @brief Bitmask selecting which metadata fields `set_meta` should change.
 */
enum class MetaMask : std::uint8_t {
    None = 0,             ///< Change nothing.
    Size = bit(0),        ///< Change `Meta::size` (typically not supported).
    Modified = bit(1),    ///< Change `Meta::modified`.
    Accessed = bit(2),    ///< Change `Meta::accessed`.
    Created = bit(3),     ///< Change `Meta::created`.
    ReadOnly = bit(4),    ///< Change `Meta::readOnly`.
    Permissions = bit(5), ///< Change `Meta::permissions`.
    Owner = bit(6),       ///< Change `Meta::owner`.
    Group = bit(7),       ///< Change `Meta::group`.
};

/** @brief Combines two `MetaMask` values. */
inline MetaMask operator|(MetaMask lhs, MetaMask rhs) {
    return static_cast<MetaMask>(static_cast<std::uint8_t>(lhs) | static_cast<std::uint8_t>(rhs));
}

/** @brief Tests whether `flag` is set in `mask`. */
inline bool has_flag(MetaMask mask, MetaMask flag) {
    return (static_cast<std::uint8_t>(mask) & static_cast<std::uint8_t>(flag)) != 0;
}

/**
 * @brief Platform-neutral icon description returned by `FileSystem::icon`.
 *
 * Never contains a bitmap, resource ID, or platform icon handle.
 */
struct IconDescriptor {
    IconCategory category = IconCategory::Invalid; ///< Required semantic category.
    std::optional<std::string> mimeType;           ///< Optional MIME type for specificity.
    std::optional<std::string>
        iconName; ///< Optional canonical icon name (UTF-8, never a platform path).
};

/**
 * @brief Kinds of content preview that a provider can offer.
 */
enum class PreviewKind : std::uint8_t {
    Text,         ///< Text preview.
    Image,        ///< Image preview.
    Hex,          ///< Hexadecimal preview for binary content.
    MetadataOnly, ///< Only metadata is available.
};

/**
 * @brief Options controlling `FileSystem::preview`.
 */
struct PreviewOptions {
    std::optional<UInt64> maxBytes; ///< Optional cap on bytes inspected/returned.
};

/**
 * @brief Result of `FileSystem::preview`.
 */
struct PreviewResult {
    Result result;                       ///< Operation result.
    std::vector<PreviewKind> kinds;      ///< Available preview kinds.
    std::optional<UInt64> size;          ///< Content size, when known.
    std::optional<std::string> mimeType; ///< Detected MIME type, when known.
};

/**
 * @brief Modes for opening a file for writing.
 */
enum class WriteMode : std::uint8_t {
    Create,    ///< Create a new file; fail if it already exists.
    Overwrite, ///< Create or overwrite an existing file.
    Append,    ///< Open for appending to existing content.
    Truncate,  ///< Open an existing file and truncate its content.
};

/**
 * @brief Kind of object to create with `FileSystem::create`.
 */
enum class CreateKind : std::uint8_t {
    Directory, ///< Create a directory.
    File,      ///< Create an empty file.
};

/**
 * @brief Behaviour when a rename target already exists.
 */
enum class RenameOptions : std::uint8_t {
    Overwrite,    ///< Replace an existing destination.
    FailIfExists, ///< Fail with `AlreadyExists` if the destination exists.
};

/**
 * @brief Options for `FileSystem::remove`.
 */
struct DeleteOptions {
    bool recursive = false;   ///< Recursively delete a directory tree.
    bool moveToTrash = false; ///< Move to trash when supported; otherwise `NotSupported`.
};

/**
 * @brief Policy for resolving a destination conflict in copy/move.
 */
enum class ConflictPolicy : std::uint8_t {
    Fail,      ///< Fail with `AlreadyExists`.
    Overwrite, ///< Replace the destination.
    Skip,      ///< Leave the destination untouched.
    Rename,    ///< Rename the destination with a numeric suffix.
};

/**
 * @brief Options for `FileSystem::copy`.
 */
struct CopyOptions {
    ConflictPolicy conflict = ConflictPolicy::Fail; ///< Conflict resolution policy.
};

/**
 * @brief Options for `FileSystem::move`.
 */
struct MoveOptions {
    ConflictPolicy conflict = ConflictPolicy::Fail; ///< Conflict resolution policy.
};

/**
 * @brief Options for `FileSystem::list`.
 */
struct ListOptions {
    bool includeHidden = false; ///< Include hidden entries.
    bool recursive = false;     ///< Recurse into subdirectories.
    bool withStats = false;     ///< Also populate full metadata.
    bool sort = false;          ///< Provider-defined deterministic ordering.
};

/**
 * @brief Credentials for an authority, kept separate from `Url`.
 *
 * All fields are UTF-8 encoded (see @ref vfs-utf8-convention).
 */
struct Credentials {
    std::string user;     ///< User name, UTF-8 encoded.
    std::string password; ///< Password, UTF-8 encoded.
    std::string domain;   ///< Domain or workgroup, UTF-8 encoded, when applicable.
};

} // namespace fileforge::vfs

#endif // FILEFORGE_VFS_TYPES_HPP

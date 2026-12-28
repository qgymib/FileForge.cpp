#ifndef FILEFORGE_VFS_WINDOWS_LOCAL_WINDOWS_FILESYSTEM_HPP
#define FILEFORGE_VFS_WINDOWS_LOCAL_WINDOWS_FILESYSTEM_HPP

#include "vfs/filesystem.hpp"
#include "vfs/types.hpp"
#include "vfs/url.hpp"

#include <memory>
#include <string>
#include <vector>

namespace fileforge::vfs {

/**
 * @brief Local file system provider for Windows, backed by Win32 file APIs.
 *
 * Implements the synchronous `FileSystem` contract for the `local` scheme on
 * Windows. Tree roots mirror Explorer: "My Computer" contains the drives, the
 * "Home" folder (with its known folders), and the Recycle Bin.
 *
 * All native handles are released via RAII, and native error codes are mapped
 * onto `ErrorCode`.
 */
class LocalWindowsFileSystem final : public FileSystem {
  public:
    LocalWindowsFileSystem();
    ~LocalWindowsFileSystem() override;

    /** @brief Initializes the provider; no connection step is needed for local I/O. */
    Result init(std::optional<std::reference_wrapper<CredentialStore>> credentials) override;

    /** @brief Returns the full set of local file operations. */
    [[nodiscard]] Capabilities capabilities() const override;

    /**
     * @brief Returns the Windows tree roots.
     *
     * Includes "My Computer" (Computer), each drive with its `DriveKind`,
     * "Home" plus the Desktop/Documents/Downloads/Pictures/Music/Videos known
     * folders, and the Recycle Bin.
     */
    [[nodiscard]] std::vector<Entry> root_header() const override;

    /** @brief Lists directory entries using Win32 enumeration. */
    Result list(const Url &dir, const ListOptions &options, std::vector<Entry> &out) override;

    /** @brief Returns entry data for a single target. */
    Result stat(const Url &target, Entry &out) override;

    /** @brief Resolves aliases; the local provider returns the target unchanged. */
    Result resolve(const Url &target, Url &out) override;

    /** @brief Opens a file for random-access reading. */
    Result open_read(const Url &target, ReadStreamPtr &out) override;

    /** @brief Opens a file for writing according to `mode`. */
    Result open_write(const Url &target, WriteMode mode, WriteStreamPtr &out) override;

    /** @brief Classifies content for preview (text, image, hex, metadata only). */
    PreviewResult preview(const Url &target, const PreviewOptions &options) override;

    /**
     * @brief Returns a semantic icon descriptor (category + MIME for files).
     *
     * Never consults the Shell or a bitmap; the platform icon layer does that.
     */
    Result icon(const Url &target, IconDescriptor &out) override;

    /** @brief Creates a directory or an empty file. */
    Result create(const Url &target, CreateKind kind) override;

    /** @brief Renames an entry within its directory. */
    Result rename(const Url &target, const std::string &newName, RenameOptions options) override;

    /** @brief Deletes a file or directory using Win32 removal APIs. */
    Result remove(const Url &target, const DeleteOptions &options) override;

    /** @brief Copies one item (recursively for directories). */
    Result copy(const Url &source, const Url &destination, const CopyOptions &options) override;

    /**
     * @brief Moves one item.
     *
     * Tries an atomic rename first; falls back to copy + delete when a
     * rename is not possible (for example across volumes).
     */
    Result move(const Url &source, const Url &destination, const MoveOptions &options) override;

    /** @brief Applies metadata changes (times, read-only attribute). */
    Result set_meta(const Url &target, const Meta &changes, MetaMask mask, Meta &out) override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fileforge::vfs

#endif // FILEFORGE_VFS_WINDOWS_LOCAL_WINDOWS_FILESYSTEM_HPP

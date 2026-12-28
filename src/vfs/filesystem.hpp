#ifndef FILEFORGE_VFS_FILESYSTEM_HPP
#define FILEFORGE_VFS_FILESYSTEM_HPP

#include "stream.hpp"
#include "types.hpp"
#include "url.hpp"

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace fileforge::vfs {

/**
 * @brief Supplies credentials for an authority when a provider needs them.
 *
 * Credentials are never embedded in a `Url`; providers look them up here
 * when opening a connection (for example, per SMB/FTP authority).
 */
class CredentialStore {
  public:
    virtual ~CredentialStore() = default;

    /**
     * @brief Looks up credentials for an authority.
     * @param authority Authority string from a `Url`, UTF-8 encoded.
     * @return The stored credentials, or nullopt when none are stored.
     */
    [[nodiscard]] virtual std::optional<Credentials> lookup(const std::string &authority) const = 0;
};

/**
 * @brief Abstract provider interface for one file-system scheme.
 *
 * Every provider implements this interface. All methods are synchronous
 * (blocking) and express file semantics only. Asynchronous dispatch, progress,
 * and cancellation belong to the layer above the VFS
 * (see docs/vfs-design.md section 3.9). A provider instance is not required to
 * be reentrant; the upper layer serializes calls per provider/URL or gives
 * concurrent operations their own session.
 *
 * All string parameters, return values, and entry fields crossing this
 * interface are **UTF-8** encoded (see @ref vfs-utf8-convention in
 * `types.hpp`); providers convert to/from native representations at the
 * platform boundary. Stream content is raw binary with no encoding semantics.
 */
class FileSystem {
  public:
    virtual ~FileSystem() = default;

    /**
     * @brief Prepares the provider and verifies its connection when needed.
     * @param credentials Optional reference to the credential store to resolve
     *        authority credentials; nullopt when no store is available.
     * @return `Result::success()` when ready, or a provider-specific error.
     */
    virtual Result init(std::optional<std::reference_wrapper<CredentialStore>> credentials) = 0;

    /** @brief Returns the operations supported at provider level. */
    [[nodiscard]] virtual Capabilities capabilities() const = 0;

    /**
     * @brief Returns the top-level tree nodes for this provider and platform.
     *
     * Each returned entry is a virtual node or mount point using the same
     * `Entry` structure as real entries. Must not recursively scan the file
     * system.
     */
    [[nodiscard]] virtual std::vector<Entry> root_header() const = 0;

    /**
     * @brief Enumerates a directory (one level unless `options.recursive`).
     * @param dir Directory URL.
     * @param options Listing options.
     * @param out Receives the entries; cleared first.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result list(const Url &dir, const ListOptions &options, std::vector<Entry> &out) = 0;

    /**
     * @brief Returns metadata/entry data for a single target.
     * @param target Target URL.
     * @param out Receives the entry.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result stat(const Url &target, Entry &out) = 0;

    /**
     * @brief Canonicalizes aliases (symlinks, shortcuts) to their target.
     * @param target Target URL.
     * @param out Receives the resolved URL.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result resolve(const Url &target, Url &out) = 0;

    /**
     * @brief Opens a target for reading.
     * @param target Target URL.
     * @param out Receives the read stream.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result open_read(const Url &target, ReadStreamPtr &out) = 0;

    /**
     * @brief Opens a target for writing according to `mode`.
     * @param target Target URL.
     * @param mode Creation/overwrite/append/truncate behaviour.
     * @param out Receives the write stream.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result open_write(const Url &target, WriteMode mode, WriteStreamPtr &out) = 0;

    /**
     * @brief Describes how a target can be previewed.
     * @param target Target URL.
     * @param options Preview options.
     * @return Preview description with available kinds and MIME type.
     */
    virtual PreviewResult preview(const Url &target, const PreviewOptions &options) = 0;

    /**
     * @brief Returns a semantic icon descriptor for a target.
     *
     * Must not access the network and must work for unreadable files; the
     * platform icon layer converts the descriptor to a native icon.
     *
     * @param target Target URL.
     * @param out Receives the descriptor.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result icon(const Url &target, IconDescriptor &out) = 0;

    /**
     * @brief Creates a directory or an empty file.
     * @param target Target URL.
     * @param kind What to create.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result create(const Url &target, CreateKind kind) = 0;

    /**
     * @brief Renames an entry within its directory.
     * @param target Target URL.
     * @param newName New name (final path segment), UTF-8 encoded.
     * @param options Conflict behaviour when the destination exists.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result rename(const Url &target, const std::string &newName, RenameOptions options) = 0;

    /**
     * @brief Removes a file or directory.
     * @param target Target URL.
     * @param options Recursion and trash behaviour.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result remove(const Url &target, const DeleteOptions &options) = 0;

    /**
     * @brief Copies one source item to a destination (synchronous).
     * @param source Source URL.
     * @param destination Destination URL.
     * @param options Conflict resolution policy.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result copy(const Url &source, const Url &destination, const CopyOptions &options) = 0;

    /**
     * @brief Moves one source item to a destination (synchronous).
     *
     * Uses a rename when possible, otherwise a copy followed by delete.
     *
     * @param source Source URL.
     * @param destination Destination URL.
     * @param options Conflict resolution policy.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result move(const Url &source, const Url &destination, const MoveOptions &options) = 0;

    /**
     * @brief Changes metadata fields selected by `mask`.
     * @param target Target URL.
     * @param changes New values to apply.
     * @param mask Which fields to change.
     * @param out Receives the resulting metadata.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result set_meta(const Url &target, const Meta &changes, MetaMask mask, Meta &out) = 0;
};

} // namespace fileforge::vfs

#endif // FILEFORGE_VFS_FILESYSTEM_HPP

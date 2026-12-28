#ifndef FILEFORGE_VFS_STREAM_HPP
#define FILEFORGE_VFS_STREAM_HPP

#include "types.hpp"

#include <memory>
#include <string>

namespace fileforge::vfs {

/**
 * @brief Synchronous random-access read stream.
 *
 * Streams are synchronous like the rest of the VFS interface: each `read`
 * blocks until it completes. They are move-only through their owning pointer
 * (`ReadStreamPtr`); native resources are released on `close()` or
 * destruction. Underlying native handles are never exposed.
 *
 * Stream content is **raw binary**: buffers carry no text-encoding semantics.
 * Unlike the UTF-8 strings elsewhere in the VFS interface (see
 * @ref vfs-utf8-convention in `types.hpp`), interpreting stream bytes as text,
 * and in which encoding, is the responsibility of the layer above the VFS.
 */
class ReadStream {
  public:
    virtual ~ReadStream() = default;

    /**
     * @brief Reads up to `length` bytes starting at `offset`.
     *
     * On success, `out` receives the bytes read (possibly fewer than requested
     * at end of file). Random access by offset is supported.
     *
     * @param offset Byte offset from the start of the stream.
     * @param length Maximum number of bytes to read.
     * @param out Receives the bytes read; cleared first.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result read(UInt64 offset, std::size_t length, std::string &out) = 0;

    /** @brief Returns the total size in bytes, when the provider knows it. */
    [[nodiscard]] virtual std::optional<UInt64> size() const = 0;

    /** @brief Releases the native resource. Safe to call more than once. */
    virtual void close() = 0;
};

/**
 * @brief Synchronous sequential write stream.
 *
 * Streams are synchronous like the rest of the VFS interface: each `write`
 * blocks until it completes. They are move-only through their owning pointer
 * (`WriteStreamPtr`); native resources are released on `close()` or
 * destruction.
 */
class WriteStream {
  public:
    virtual ~WriteStream() = default;

    /**
     * @brief Writes the buffer to the stream.
     * @param data Pointer to the raw bytes to write (no encoding semantics).
     * @param length Number of bytes to write.
     * @param written Receives the number of bytes written on success.
     * @return `Result::success()` on success, or an error code.
     */
    virtual Result write(const char *data, std::size_t length, std::size_t &written) = 0;

    /** @brief Flushes buffered data to the underlying storage. */
    virtual Result flush() = 0;

    /** @brief Releases the native resource. Safe to call more than once. */
    virtual void close() = 0;
};

/** @brief Owning pointer to a `ReadStream`. */
using ReadStreamPtr = std::unique_ptr<ReadStream>;

/** @brief Owning pointer to a `WriteStream`. */
using WriteStreamPtr = std::unique_ptr<WriteStream>;

} // namespace fileforge::vfs

#endif // FILEFORGE_VFS_STREAM_HPP

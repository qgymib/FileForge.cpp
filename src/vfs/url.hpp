#ifndef FILEFORGE_VFS_URL_HPP
#define FILEFORGE_VFS_URL_HPP

#include <string>
#include <vector>

namespace fileforge::vfs {

/**
 * @brief Canonical platform-independent resource identifier.
 *
 * A URL has three components: `scheme://authority/path`. The canonical string
 * form is stable: the same resource always produces the same string, and
 * string equality means URL equality. Credentials are never part of a URL;
 * they are supplied separately through a `CredentialStore`.
 *
 * Paths are always normalized with `/` as the separator, `.` and `..` segments
 * are resolved, and the path never ends with a trailing slash (except the
 * root path `/`). Windows drive roots use the `/C:` form.
 *
 * All string parameters, return values, and components are **UTF-8** encoded
 * (see @ref vfs-utf8-convention in `types.hpp`). Percent-encoding follows
 * RFC 3986: each percent-escaped octet represents one byte of the UTF-8
 * encoding of the character, so decoding yields UTF-8 byte sequences.
 */
class Url {
  public:
    /** @brief Constructs an empty (invalid) URL. */
    Url() = default;

    /**
     * @brief Parses a URL string or a native path into a `Url`.
     *
     * If the text contains `://`, it is parsed as `scheme://authority/path`.
     * Otherwise it is treated as a platform-native path (for example
     * `C:\work` or `/home/alice`) and converted via `from_local_path`.
     *
     * @param text URL string or native path, UTF-8 encoded.
     * @return The normalized URL; an empty URL when `text` cannot be parsed.
     */
    static Url parse(const std::string &text);

    /**
     * @brief Builds a `local` URL from a platform-native path.
     *
     * Backslashes are converted to `/`, a leading `/` is added when missing,
     * and the result is normalized.
     *
     * @param nativePath Native path such as `C:\work\notes`, UTF-8 encoded.
     * @return The normalized `local://` URL.
     */
    static Url from_local_path(const std::string &nativePath);

    /**
     * @brief Builds a URL from explicit components.
     * @param scheme Scheme name (normalized to lowercase), UTF-8 encoded.
     * @param authority Endpoint inside the scheme (may be empty for local), UTF-8 encoded.
     * @param path Absolute path, UTF-8 encoded; separators and dot segments are normalized.
     * @return The normalized URL.
     */
    static Url build(const std::string &scheme, const std::string &authority,
                     const std::string &path);

    /** @brief Returns the scheme component (lowercase). */
    [[nodiscard]] const std::string &scheme() const { return scheme_; }

    /** @brief Returns the authority component (may be empty). */
    [[nodiscard]] const std::string &authority() const { return authority_; }

    /**
     * @brief Returns the normalized path component.
     *
     * The path has no trailing slash. The root path is `/` (or `/C:` for a
     * Windows drive root).
     */
    [[nodiscard]] const std::string &path() const { return path_; }

    /** @brief Returns true when the URL has no scheme (an empty URL). */
    [[nodiscard]] bool empty() const { return scheme_.empty(); }

    /** @brief Returns true when the URL has a scheme. */
    [[nodiscard]] bool valid() const { return !scheme_.empty(); }

    /** @brief Returns the canonical string form `scheme://authority/path` (UTF-8 encoded). */
    [[nodiscard]] std::string to_string() const;

    /** @brief Returns true when all three components are equal. */
    bool operator==(const Url &other) const;

    /** @brief Returns true when the URLs differ. */
    bool operator!=(const Url &other) const { return !(*this == other); }

    /** @brief Orders URLs lexicographically by scheme, authority, then path. */
    bool operator<(const Url &other) const;

    /**
     * @brief Returns the native path for a `local` URL.
     *
     * Windows drive URLs (`/C:/dir`) become `C:/dir`; POSIX paths are returned
     * unchanged. Returns an empty string for non-local schemes. The returned
     * path is UTF-8 encoded; the platform layer converts it to the native
     * representation (for example UTF-16 on Windows) when calling native APIs.
     */
    [[nodiscard]] std::string to_local_path() const;

    /**
     * @brief Returns the last path segment, percent-decoded.
     *
     * This is the display-name candidate (the file name); returns an empty
     * string for the root path. The returned name is UTF-8 encoded.
     */
    [[nodiscard]] std::string file_name() const;

    /** @brief Returns the parent URL, or the same URL when already at the root. */
    [[nodiscard]] Url parent() const;

    /**
     * @brief Returns a URL with the last path segment replaced by `newName`.
     * @param newName New final segment (UTF-8 encoded, percent-encoded as needed).
     */
    [[nodiscard]] Url with_name(const std::string &newName) const;

    /**
     * @brief Returns a URL with `newName` appended as a child segment.
     * @param newName Name of the child entry, UTF-8 encoded.
     */
    [[nodiscard]] Url child(const std::string &newName) const;

    /** @brief Returns true when both URLs share the same scheme and authority. */
    [[nodiscard]] bool same_provider(const Url &other) const;

    /**
     * @brief Returns true when `other` equals this URL or lies under it.
     *
     * Containment is segment-aware: `/C:/work` contains `/C:/work/a` but not
     * `/C:/workshop`.
     */
    [[nodiscard]] bool contains(const Url &other) const;

    /**
     * @brief Percent-decodes a URL path component.
     * @param text Encoded text, UTF-8; each `%XX` octet is a UTF-8 byte and
     *             malformed sequences are left unchanged.
     * @return The decoded UTF-8 text.
     */
    static std::string decode(const std::string &text);

    /**
     * @brief Percent-encodes a path segment for URL use.
     * @param text Segment text, UTF-8 encoded; unreserved characters are kept
     *             literal and other bytes are escaped per RFC 3986.
     * @return The percent-encoded text (ASCII).
     */
    static std::string encode(const std::string &text);

  private:
    static std::string normalize_path(const std::string &rawPath, const std::string &scheme);
    static std::vector<std::string> split_segments(const std::string &path);

    std::string scheme_;
    std::string authority_;
    std::string path_;
};

} // namespace fileforge::vfs

#endif // FILEFORGE_VFS_URL_HPP

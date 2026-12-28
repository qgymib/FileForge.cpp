#include "url.hpp"

#include <algorithm>
#include <cctype>
#include <ranges>
#include <string_view>

namespace fileforge::vfs {

namespace {

constexpr std::string_view kHexDigits = "0123456789ABCDEF";

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

bool is_drive_root(const std::string &path) {
    return path.size() == 3 && path[0] == '/' &&
           std::isalpha(static_cast<unsigned char>(path[1])) != 0 && path[2] == ':';
}

bool starts_with_drive_segment(const std::string &path) {
    return path.size() >= 2 && std::isalpha(static_cast<unsigned char>(path[0])) != 0 &&
           path[1] == ':';
}

std::string to_lower_ascii(std::string text) {
    std::ranges::transform(text, text.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

} // namespace

std::string Url::encode(const std::string &text) {
    std::string result;
    result.reserve(text.size());
    for (unsigned char ch : text) {
        const bool unreserved = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                                (ch >= '0' && ch <= '9') || ch == '-' || ch == '.' || ch == '_' ||
                                ch == '~';
        if (unreserved) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(kHexDigits[ch >> 4]);
            result.push_back(kHexDigits[ch & 0x0F]);
        }
    }
    return result;
}

std::string Url::decode(const std::string &text) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const int high = hex_value(text[i + 1]);
            const int low = hex_value(text[i + 2]);
            if (high >= 0 && low >= 0) {
                result.push_back(static_cast<char>((high << 4) | low));
                i += 2;
                continue;
            }
        }
        result.push_back(text[i]);
    }
    return result;
}

std::vector<std::string> Url::split_segments(const std::string &path) {
    std::vector<std::string> segments;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find('/', start);
        const std::size_t length = (end == std::string::npos) ? path.size() - start : end - start;
        if (length > 0)
            segments.push_back(path.substr(start, length));
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    return segments;
}

std::string Url::normalize_path(const std::string &rawPath, const std::string &scheme) {
    std::string path = rawPath;
    std::ranges::replace(path, '\\', '/');

    // A Windows drive path may arrive without a leading slash ("C:/work").
    if (starts_with_drive_segment(path) && scheme == "local")
        path.insert(path.begin(), '/');

    std::vector<std::string> segments;
    for (const std::string &rawSegment : split_segments(path)) {
        const std::string segment = decode(rawSegment);
        if (segment == ".")
            continue;
        if (segment == "..") {
            if (!segments.empty())
                segments.pop_back();
            continue;
        }
        segments.push_back(segment);
    }

    if (segments.empty())
        return "/";

    std::string result;
    for (const std::string &segment : segments) {
        result.push_back('/');
        // Drive segments ("C:") stay literal so that local paths round-trip.
        const bool isDriveSegment = segment.size() == 2 &&
                                    std::isalpha(static_cast<unsigned char>(segment[0])) != 0 &&
                                    segment[1] == ':';
        result += isDriveSegment ? segment : encode(segment);
    }
    return result;
}

Url Url::build(const std::string &scheme, const std::string &authority, const std::string &path) {
    Url url;
    url.scheme_ = to_lower_ascii(scheme);
    url.authority_ = authority;
    url.path_ = normalize_path(path, url.scheme_);
    return url;
}

Url Url::parse(const std::string &text) {
    const std::size_t schemeEnd = text.find("://");
    if (schemeEnd == std::string::npos)
        return from_local_path(text);

    const std::string scheme = text.substr(0, schemeEnd);
    const std::string rest = text.substr(schemeEnd + 3);
    const std::size_t slashPos = rest.find('/');
    const std::string authority = (slashPos == std::string::npos) ? rest : rest.substr(0, slashPos);
    const std::string path = (slashPos == std::string::npos) ? "/" : rest.substr(slashPos);
    return build(scheme, authority, path);
}

Url Url::from_local_path(const std::string &nativePath) {
    std::string path = nativePath;
    std::ranges::replace(path, '\\', '/');
    if (path.empty())
        return Url{};
    if (path[0] != '/')
        path.insert(path.begin(), '/');
    return build("local", "", path);
}

std::string Url::to_string() const {
    if (scheme_.empty())
        return {};
    return scheme_ + "://" + authority_ + path_;
}

bool Url::operator==(const Url &other) const {
    return scheme_ == other.scheme_ && authority_ == other.authority_ && path_ == other.path_;
}

bool Url::operator<(const Url &other) const {
    if (scheme_ != other.scheme_)
        return scheme_ < other.scheme_;
    if (authority_ != other.authority_)
        return authority_ < other.authority_;
    return path_ < other.path_;
}

std::string Url::to_local_path() const {
    if (scheme_ != "local")
        return {};
    std::string path = path_;
    // "/C:" or "/C:/dir" -> "C:" or "C:/dir"
    if (path.size() >= 3 && path[0] == '/' &&
        std::isalpha(static_cast<unsigned char>(path[1])) != 0 && path[2] == ':') {
        path.erase(path.begin());
    }
    // "/home/alice" -> "/home/alice" (already a POSIX path)
    return path;
}

std::string Url::file_name() const {
    if (path_ == "/")
        return {};
    const std::vector<std::string> segments = split_segments(path_);
    if (segments.empty())
        return {};
    const std::string &last = segments.back();
    const bool isDriveSegment = last.size() == 2 &&
                                std::isalpha(static_cast<unsigned char>(last[0])) != 0 &&
                                last[1] == ':';
    return isDriveSegment ? last : decode(last);
}

Url Url::parent() const {
    if (path_ == "/")
        return *this;
    const std::vector<std::string> segments = split_segments(path_);
    if (segments.size() <= 1)
        return build(scheme_, authority_, "/");
    std::string result;
    for (std::size_t i = 0; i + 1 < segments.size(); ++i)
        result += "/" + segments[i];
    return build(scheme_, authority_, result);
}

Url Url::with_name(const std::string &newName) const {
    if (path_ == "/")
        return child(newName);
    const std::vector<std::string> segments = split_segments(path_);
    std::string result;
    for (std::size_t i = 0; i + 1 < segments.size(); ++i)
        result += "/" + segments[i];
    result += "/" + encode(newName);
    return build(scheme_, authority_, result);
}

Url Url::child(const std::string &newName) const {
    if (path_ == "/")
        return build(scheme_, authority_, "/" + encode(newName));
    return build(scheme_, authority_, path_ + "/" + encode(newName));
}

bool Url::same_provider(const Url &other) const {
    return scheme_ == other.scheme_ && authority_ == other.authority_;
}

bool Url::contains(const Url &other) const {
    if (!same_provider(other))
        return false;
    if (path_ == "/")
        return true;
    if (path_ == other.path_)
        return true;
    const bool prefixMatch = other.path_.size() > path_.size() && other.path_.starts_with(path_) &&
                             other.path_[path_.size()] == '/';
    // "/C:" contains both "/C:/dir" and "/C:/" (path boundary is the colon).
    if (is_drive_root(path_) && other.path_.size() >= path_.size() + 1 &&
        other.path_[path_.size()] == ':')
        return true;
    return prefixMatch;
}

} // namespace fileforge::vfs

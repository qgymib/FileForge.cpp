#include "registry.hpp"

#include <algorithm>
#include <cctype>
#include <ranges>

namespace fileforge::vfs {

namespace {

std::string normalize_scheme(const std::string &scheme) {
    std::string result = scheme;
    std::ranges::transform(result, result.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return result;
}

} // namespace

Registry::Registry() = default;

Registry::~Registry() = default;

void Registry::register_scheme(const std::string &scheme, ProviderFactory factory) {
    ProviderEntry entry;
    entry.factory = std::move(factory);
    providers_[normalize_scheme(scheme)] = std::move(entry);
}

std::optional<std::reference_wrapper<FileSystem>> Registry::provider(const std::string &scheme) {
    const std::string key = normalize_scheme(scheme);
    auto it = providers_.find(key);
    if (it == providers_.end())
        return std::nullopt;
    ProviderEntry &entry = it->second;
    if (!entry.instance && entry.factory) {
        entry.instance = entry.factory();
        if (entry.instance)
            entry.instance->init(credentials_);
    }
    if (!entry.instance)
        return std::nullopt;
    return std::reference_wrapper<FileSystem>(*entry.instance);
}

std::optional<std::reference_wrapper<FileSystem>> Registry::resolve(const Url &url) const {
    const std::string key = normalize_scheme(url.scheme());
    auto it = providers_.find(key);
    if (it == providers_.end())
        return std::nullopt;
    // resolve() is logically const; the instance is created on first access.
    ProviderEntry &entry = const_cast<Registry *>(this)->providers_[key];
    if (!entry.instance && entry.factory) {
        entry.instance = entry.factory();
        if (entry.instance)
            entry.instance->init(credentials_);
    }
    if (!entry.instance)
        return std::nullopt;
    return std::reference_wrapper<FileSystem>(*entry.instance);
}

std::vector<Entry> Registry::tree_root() const {
    std::vector<Entry> result;
    for (const auto &pair : providers_) {
        ProviderEntry &entry = const_cast<Registry *>(this)->providers_[pair.first];
        if (!entry.instance && entry.factory) {
            entry.instance = entry.factory();
            if (entry.instance)
                entry.instance->init(credentials_);
        }
        if (!entry.instance)
            continue;
        const std::vector<Entry> roots = entry.instance->root_header();
        result.insert(result.end(), roots.begin(), roots.end());
    }
    return result;
}

void Registry::set_credential_store(std::optional<std::reference_wrapper<CredentialStore>> store) {
    credentials_ = store;
}

const std::optional<std::reference_wrapper<CredentialStore>> &Registry::credential_store() const {
    return credentials_;
}

} // namespace fileforge::vfs

#ifndef FILEFORGE_VFS_REGISTRY_HPP
#define FILEFORGE_VFS_REGISTRY_HPP

#include "filesystem.hpp"
#include "types.hpp"
#include "url.hpp"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fileforge::vfs {

/**
 * @brief Routing layer that owns providers and maps a `Url` to its provider.
 *
 * Providers are created lazily on first use through registered factories and
 * keyed by scheme. All registry methods are synchronous.
 */
class Registry {
  public:
    /** @brief Factory creating a provider instance for a scheme. */
    using ProviderFactory = std::function<std::unique_ptr<FileSystem>()>;

    Registry();
    ~Registry();

    /**
     * @brief Registers a provider factory for a scheme.
     * @param scheme Scheme name (normalized to lowercase), UTF-8 encoded.
     * @param factory Factory invoked once to create the provider instance.
     */
    void register_scheme(const std::string &scheme, ProviderFactory factory);

    /**
     * @brief Selects the provider for a URL by its scheme.
     * @param url URL whose scheme is looked up.
     * @return A reference to the provider, or nullopt when the scheme is
     *         unregistered.
     */
    [[nodiscard]] std::optional<std::reference_wrapper<FileSystem>> resolve(const Url &url) const;

    /**
     * @brief Merges `root_header()` across all registered providers.
     *
     * Which roots appear on which platform is decided by each provider, not by
     * the UI (see docs/vfs-design.md section 5).
     */
    [[nodiscard]] std::vector<Entry> tree_root() const;

    /**
     * @brief Returns the lazily created provider for a scheme.
     * @param scheme Scheme name, UTF-8 encoded.
     * @return A reference to the provider, or nullopt when the scheme is
     *         unregistered.
     */
    std::optional<std::reference_wrapper<FileSystem>> provider(const std::string &scheme);

    /**
     * @brief Sets the credential store passed to providers on initialization.
     * @param store Optional reference to the store; not owned. Pass nullopt to
     *        clear the current store.
     */
    void set_credential_store(std::optional<std::reference_wrapper<CredentialStore>> store);

    /** @brief Returns the credential store passed to providers, if one was set. */
    [[nodiscard]] const std::optional<std::reference_wrapper<CredentialStore>> &
    credential_store() const;

  private:
    struct ProviderEntry {
        ProviderFactory factory;
        std::unique_ptr<FileSystem> instance;
    };

    std::map<std::string, ProviderEntry> providers_;
    std::optional<std::reference_wrapper<CredentialStore>> credentials_;
};

} // namespace fileforge::vfs

#endif // FILEFORGE_VFS_REGISTRY_HPP

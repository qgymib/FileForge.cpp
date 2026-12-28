#include "vfs/filesystem.hpp"
#include "vfs/registry.hpp"
#include "vfs/url.hpp"
#include "vfs/windows/local_windows_filesystem.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

using namespace fileforge::vfs;

#ifdef _WIN32

class TempDir {
  public:
    TempDir() {
        std::array<wchar_t, MAX_PATH> buffer = {};
        const DWORD size = GetTempPathW(MAX_PATH, buffer.data());
        std::wstring base(buffer.data(), size);
        base += L"fileforge_vfs_test_";
        base += std::to_wstring(GetCurrentProcessId());
        base += L"_";
        base += std::to_wstring(GetTickCount64());
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(base), ec);
        path_ = base;
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(std::filesystem::path(path_), ec);
    }

    [[nodiscard]] std::wstring path() const { return path_; }

    [[nodiscard]] std::wstring child(const std::wstring &name) const {
        return path_ + L"\\" + name;
    }

    [[nodiscard]] Url url(const std::wstring &name) const { return from_native(child(name)); }

    [[nodiscard]] Url root_url() const { return from_native(path_); }

  private:
    static Url from_native(const std::wstring &path) {
        std::string utf8;
        const int size = WideCharToMultiByte(CP_UTF8, 0, path.data(), static_cast<int>(path.size()),
                                             nullptr, 0, nullptr, nullptr);
        if (size > 0) {
            utf8.resize(static_cast<std::size_t>(size));
            WideCharToMultiByte(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), utf8.data(),
                                size, nullptr, nullptr);
        }
        return Url::from_local_path(utf8);
    }

    std::wstring path_;
};

std::string read_all(ReadStreamPtr &stream) {
    std::string result;
    std::optional<UInt64> total = stream->size();
    if (!total.has_value())
        return result;
    while (result.size() < *total) {
        std::string chunk;
        const UInt64 remaining = *total - result.size();
        const std::size_t want = static_cast<std::size_t>(std::min<UInt64>(remaining, 1024));
        if (!stream->read(result.size(), want, chunk).ok())
            break;
        if (chunk.empty())
            break;
        result += chunk;
    }
    return result;
}

#endif

} // namespace

TEST(Url, ParsesCanonicalComponents) {
    const Url url = Url::parse("local:///C:/Users/Alice/Documents");
    EXPECT_EQ(url.scheme(), "local");
    EXPECT_TRUE(url.authority().empty());
    EXPECT_EQ(url.path(), "/C:/Users/Alice/Documents");
    EXPECT_EQ(url.to_string(), "local:///C:/Users/Alice/Documents");
}

TEST(Url, NormalizesDuplicateSeparatorsAndDotSegments) {
    const Url url = Url::parse("local:///C:/a//b/./c/../d");
    EXPECT_EQ(url.path(), "/C:/a/b/d");
    EXPECT_EQ(url.to_string(), "local:///C:/a/b/d");
}

TEST(Url, ConvertsNativeWindowsPath) {
    const Url url = Url::from_local_path(R"(C:\work\notes\a.txt)");
    EXPECT_EQ(url.scheme(), "local");
    EXPECT_EQ(url.to_string(), "local:///C:/work/notes/a.txt");
    EXPECT_EQ(url.to_local_path(), "C:/work/notes/a.txt");
}

TEST(Url, ParentAndChild) {
    const Url url = Url::parse("local:///C:/a/b");
    EXPECT_EQ(url.parent().to_string(), "local:///C:/a");
    EXPECT_EQ(url.child("c").to_string(), "local:///C:/a/b/c");
    EXPECT_EQ(url.with_name("x").to_string(), "local:///C:/a/x");
    EXPECT_EQ(url.file_name(), "b");
}

TEST(Url, EncodesAndDecodesNames) {
    const Url url = Url::parse("local:///C:/a/b");
    const Url child = url.child("hello world.txt");
    EXPECT_EQ(child.to_string(), "local:///C:/a/b/hello%20world.txt");
    EXPECT_EQ(child.file_name(), "hello world.txt");
}

TEST(Url, ContainsIsSegmentAware) {
    const Url root = Url::parse("local:///C:/");
    const Url dir = Url::parse("local:///C:/work");
    const Url other = Url::parse("local:///C:/workshop");
    EXPECT_TRUE(root.contains(dir));
    EXPECT_TRUE(dir.contains(dir));
    EXPECT_FALSE(dir.contains(other));
    EXPECT_FALSE(dir.contains(root));
}

TEST(Registry, RegistersUnknownSchemeReturnsNull) {
    Registry registry;
    EXPECT_FALSE(registry.resolve(Url::parse("nope:///x")).has_value());
}

TEST(Registry, ResolvesRegisteredProvider) {
    Registry registry;
    registry.register_scheme("local", []() { return std::make_unique<LocalWindowsFileSystem>(); });
    const auto provider = registry.resolve(Url::parse("local:///C:/"));
    ASSERT_TRUE(provider.has_value());
    FileSystem &fs = provider.value(); // NOLINT(bugprone-unchecked-optional-access)
    EXPECT_TRUE(fs.capabilities().list);
    EXPECT_TRUE(fs.capabilities().read);
    EXPECT_TRUE(fs.capabilities().createFile);
}

#ifdef _WIN32

class LocalWindowsFileSystemTest : public ::testing::Test {
  protected:
    void SetUp() override {
        ASSERT_TRUE(fs_.init(std::nullopt).ok());
        ASSERT_TRUE(fs_.create(dir_.root_url().child("work"), CreateKind::Directory).ok());
    }

    TempDir dir_;
    LocalWindowsFileSystem fs_;
};

TEST_F(LocalWindowsFileSystemTest, RootHeaderHasComputerDrivesAndHome) {
    const std::vector<Entry> roots = fs_.root_header();
    ASSERT_FALSE(roots.empty());

    bool sawComputer = false;
    bool sawHome = false;
    bool sawDrive = false;
    for (const Entry &entry : roots) {
        if (entry.category == IconCategory::Computer)
            sawComputer = true;
        if (entry.category == IconCategory::Home)
            sawHome = true;
        if (entry.category == IconCategory::Drive && entry.driveKind != DriveKind::Unknown)
            sawDrive = true;
    }
    EXPECT_TRUE(sawComputer);
    EXPECT_TRUE(sawHome);
    EXPECT_TRUE(sawDrive);
}

TEST_F(LocalWindowsFileSystemTest, ListReturnsUniformEntries) {
    ASSERT_TRUE(fs_.create(dir_.root_url().child("work").child("a.txt"), CreateKind::File).ok());
    ASSERT_TRUE(fs_.create(dir_.root_url().child("work").child("sub"), CreateKind::Directory).ok());

    std::vector<Entry> entries;
    ASSERT_TRUE(fs_.list(dir_.root_url().child("work"), ListOptions{}, entries).ok());
    ASSERT_EQ(entries.size(), 2U);

    std::ranges::sort(entries, [](const Entry &a, const Entry &b) { return a.name < b.name; });
    EXPECT_EQ(entries[0].name, "a.txt");
    EXPECT_FALSE(entries[0].isContainer);
    EXPECT_EQ(entries[0].category, IconCategory::File);
    EXPECT_EQ(entries[1].name, "sub");
    EXPECT_TRUE(entries[1].isContainer);
    EXPECT_EQ(entries[1].category, IconCategory::Folder);
}

TEST_F(LocalWindowsFileSystemTest, CreateRenameDeleteRoundTrip) {
    const Url file = dir_.root_url().child("work").child("rename_me.txt");
    ASSERT_TRUE(fs_.create(file, CreateKind::File).ok());

    Entry entry;
    ASSERT_TRUE(fs_.stat(file, entry).ok());
    EXPECT_FALSE(entry.isContainer);

    ASSERT_TRUE(fs_.rename(file, "renamed.txt", RenameOptions::FailIfExists).ok());
    EXPECT_FALSE(fs_.stat(file, entry).ok());

    const Url renamed = dir_.root_url().child("work").child("renamed.txt");
    ASSERT_TRUE(fs_.stat(renamed, entry).ok());

    ASSERT_TRUE(fs_.remove(renamed, DeleteOptions{}).ok());
    EXPECT_FALSE(fs_.stat(renamed, entry).ok());
}

TEST_F(LocalWindowsFileSystemTest, ReadWriteStreamRoundTrip) {
    const Url file = dir_.root_url().child("work").child("content.bin");
    {
        WriteStreamPtr stream;
        ASSERT_TRUE(fs_.open_write(file, WriteMode::Create, stream).ok());
        const std::string payload = "hello vfs";
        std::size_t written = 0;
        ASSERT_TRUE(stream->write(payload.data(), payload.size(), written).ok());
        EXPECT_EQ(written, payload.size());
        ASSERT_TRUE(stream->flush().ok());
        stream->close();
    }
    {
        ReadStreamPtr stream;
        ASSERT_TRUE(fs_.open_read(file, stream).ok());
        ASSERT_TRUE(stream->size().has_value());
        EXPECT_EQ(*stream->size(), 9U);
        EXPECT_EQ(read_all(stream), "hello vfs");
        // Random access by offset.
        std::string chunk;
        ASSERT_TRUE(stream->read(6, 3, chunk).ok());
        EXPECT_EQ(chunk, "vfs");
    }
}

TEST_F(LocalWindowsFileSystemTest, CopyAndMove) {
    const Url source = dir_.root_url().child("work").child("source.txt");
    {
        WriteStreamPtr stream;
        ASSERT_TRUE(fs_.open_write(source, WriteMode::Create, stream).ok());
        const std::string payload = "copy me";
        std::size_t written = 0;
        ASSERT_TRUE(stream->write(payload.data(), payload.size(), written).ok());
    }

    const Url copyTarget = dir_.root_url().child("work").child("copy.txt");
    ASSERT_TRUE(fs_.copy(source, copyTarget, CopyOptions{}).ok());
    Entry entry;
    ASSERT_TRUE(fs_.stat(source, entry).ok());
    ASSERT_TRUE(fs_.stat(copyTarget, entry).ok());

    // Conflict policy Fail when the destination exists.
    EXPECT_EQ(fs_.copy(source, copyTarget, CopyOptions{ConflictPolicy::Fail}).code(),
              ErrorCode::AlreadyExists);

    const Url moveTarget = dir_.root_url().child("work").child("moved.txt");
    ASSERT_TRUE(fs_.move(copyTarget, moveTarget, MoveOptions{}).ok());
    EXPECT_FALSE(fs_.stat(copyTarget, entry).ok());
    ASSERT_TRUE(fs_.stat(moveTarget, entry).ok());
}

TEST_F(LocalWindowsFileSystemTest, DeleteNonEmptyDirectoryRequiresRecursive) {
    const Url folder = dir_.root_url().child("work").child("folder");
    ASSERT_TRUE(fs_.create(folder, CreateKind::Directory).ok());
    ASSERT_TRUE(fs_.create(folder.child("inner.txt"), CreateKind::File).ok());

    const Result nonRecursive = fs_.remove(folder, DeleteOptions{});
    EXPECT_EQ(nonRecursive.code(), ErrorCode::NotEmpty);

    ASSERT_TRUE(fs_.remove(folder, DeleteOptions{true, false}).ok());
    Entry entry;
    EXPECT_FALSE(fs_.stat(folder, entry).ok());
}

TEST_F(LocalWindowsFileSystemTest, IconReturnsSemanticDescriptor) {
    const Url text = dir_.root_url().child("work").child("notes.txt");
    ASSERT_TRUE(fs_.create(text, CreateKind::File).ok());

    IconDescriptor descriptor;
    ASSERT_TRUE(fs_.icon(text, descriptor).ok());
    EXPECT_EQ(descriptor.category, IconCategory::File);
    EXPECT_TRUE(descriptor.mimeType.has_value());
    EXPECT_EQ(*descriptor.mimeType, "text/plain");

    const Url folder = dir_.root_url().child("work").child("icons");
    ASSERT_TRUE(fs_.create(folder, CreateKind::Directory).ok());
    ASSERT_TRUE(fs_.icon(folder, descriptor).ok());
    EXPECT_EQ(descriptor.category, IconCategory::Folder);
}

TEST_F(LocalWindowsFileSystemTest, PreviewClassifiesContent) {
    const Url text = dir_.root_url().child("work").child("preview.txt");
    {
        WriteStreamPtr stream;
        ASSERT_TRUE(fs_.open_write(text, WriteMode::Create, stream).ok());
        const std::string payload = "line one\nline two\n";
        std::size_t written = 0;
        ASSERT_TRUE(stream->write(payload.data(), payload.size(), written).ok());
    }

    const PreviewResult preview = fs_.preview(text, PreviewOptions{});
    ASSERT_TRUE(preview.result.ok());
    ASSERT_FALSE(preview.kinds.empty());
    EXPECT_EQ(preview.kinds.front(), PreviewKind::Text);
    EXPECT_TRUE(preview.size.has_value());
}

TEST_F(LocalWindowsFileSystemTest, SetMetaUpdatesReadOnly) {
    const Url file = dir_.root_url().child("work").child("meta.txt");
    ASSERT_TRUE(fs_.create(file, CreateKind::File).ok());

    Meta changes;
    changes.readOnly = true;
    Meta out;
    ASSERT_TRUE(fs_.set_meta(file, changes, MetaMask::ReadOnly, out).ok());
    ASSERT_TRUE(out.readOnly.has_value());
    EXPECT_TRUE(*out.readOnly);

    changes.readOnly = false;
    ASSERT_TRUE(fs_.set_meta(file, changes, MetaMask::ReadOnly, out).ok());
    ASSERT_TRUE(out.readOnly.has_value());
    EXPECT_FALSE(*out.readOnly);
}

#endif // _WIN32

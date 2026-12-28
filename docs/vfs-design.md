# Virtual File System (VFS) Interface Design

This document defines the Virtual File System (VFS) interface for FileForge, a
cross-platform dual-pane file manager. It is the single contract between the
file management logic above the VFS and the platform-specific implementations
below it. No code is implemented by this document; it fixes the architecture,
data model, interface semantics, and platform mapping rules that the future
implementation must respect.

## 1. Goals and Non-Goals

### 1.1 Goals

1. **One abstraction for every file system.** Local file systems (Windows,
   Linux), network shares (SMB/Samba), and remote servers (FTP) are all
   exposed through the same interface and data model.
2. **Platform neutrality above the VFS.** Everything above the VFS boundary
   (dual-pane views, directory tree, operations, preview, search) must contain
   no platform-specific APIs, no conditional compilation on the platform, and
   no platform-specific types or names.
3. **Unified URI model.** Every resource is identified by a single `Url`
   that explicitly carries the file-system scheme and authority. Credentials
   are never embedded in the URL string.
4. **Directory tree support.** The VFS implementation defines the tree root
   for its platform (for example, on Windows the root is "My Computer", with
   drives and the "Home" folder as child nodes, comparable to Windows
   Explorer). The tree above the VFS is built lazily from the same listing
   calls used by the panes.
5. **Full file operations.** Create (directory and file), rename, delete,
   modify (content and metadata), copy, and move. Moving between different
   file systems is a first-class operation with a defined fallback.
6. **Content preview and icons.** Preview and icon information are requested
   through the same provider-neutral interface. Icons are represented as
   semantic descriptors; the actual bitmap is produced by a platform icon
   layer above the descriptor.
7. **Explicit capabilities.** Each provider and each entry advertises what it
   supports, so the UI can enable, disable, or adapt actions without probing
   with failed operations.

### 1.2 Non-Goals

- Not defining complete implementations of SMB, FTP, or local I/O in this
  document. Section 9 states the required behavior and constraints for each
  provider.
- Not defining the UI layout, theming, or visual styling of the file manager.
- Not defining cloud storage APIs (S3, WebDAV, etc.) in the initial scope.
  They can be added as future providers without interface changes.

### 1.3 Terminology

| Term | Meaning |
|------|---------|
| VFS | Virtual File System: the layer defined in this document. |
| Provider | A concrete `FileSystem` implementation for one scheme (e.g. `local`, `smb`, `ftp`). |
| `Url` | The canonical, platform-independent identifier of a resource. |
| Entry | One item returned by listing or stat (a file, directory, virtual node, network resource). |
| Virtual node | A non-filesystem node in the directory tree, such as "My Computer", a drive, or a network location. |
| Mount | A root location provided by a provider (a drive, a share, a server listing). |
| Capability | A flag describing which operations are supported for a provider, entry, or URL. |
| Task | The asynchronous wrapper the layer above the VFS uses to run a synchronous VFS call; it supports progress, cancellation, and completion. Not part of the VFS interface. |
| Job | A long-running operation (bulk copy, move, delete) orchestrated by the layer above the VFS from synchronous VFS calls, tracked for progress, cancellation, and reporting. |
| `IconDescriptor` | A platform-neutral description of an icon (semantic category + MIME type + optional canonical name), not a bitmap. |

## 2. URL Model (`Url`)

### 2.1 Structure

Every resource is addressed by a `Url` with three parts:

```
scheme://authority/path
```

- **scheme** selects the provider (for example `local`, `smb`, `ftp`, and the
  reserved `vfs` for the tree-root container).
- **authority** identifies the endpoint inside the scheme. For local file
  systems it is empty; for network providers it is the server or user-plus-host.
- **path** is a normalized absolute path inside that endpoint, using `/` as the
  separator regardless of platform.

`Url` is an opaque value type provided by the platform-neutral VFS core. Its
string form is canonical and stable: the same resource always produces the same
string, and string equality means URL equality. Constructors and helpers accept
segments and return normalized URLs. Components are percent-encoded only where
required to keep the string unambiguous; the decoded form is the identity used
for comparison and display.

Percent-encoding follows RFC 3986: a percent-encoded octet always represents
one byte of the UTF-8 encoding of the character. Decoding therefore yields
UTF-8 byte sequences, and encoding must first convert the text to UTF-8 and
then escape bytes that are not unreserved. All `Url` string parameters,
return values, and path components are UTF-8 encoded (see section 3.0).

### 2.2 Credentials

Credentials (user name, password, domain, key) are **never** part of the URL
string, never persisted in logs, and never displayed. They are passed as a
separate `Credential` value supplied by the credential store when the provider
opens a connection. The authority carries only routing information that is safe
to display (for example host and share name).

### 2.3 Examples

| Scheme | Example URL | Meaning |
|--------|-------------|---------|
| `vfs` | `vfs:///` | Tree root container ("My Computer" family). |
| `local` | `local:///C:/Users/Alice/Documents` | Local path on Windows. |
| `local` | `local:///home/alice/Documents` | Local path on Linux. |
| `smb` | `smb://fileserver/share1/reports` | SMB share directory. |
| `smb` | `smb://fileserver/` | Share enumeration on a host. |
| `ftp` | `ftp://fileserver/pub/readme.txt` | FTP resource. |

Directory URLs are allowed to end with or without a trailing `/`; the canonical
form omits it except for the root path `/`.

### 2.4 Path Normalization Rules

- The separator is always `/` in `Url`, regardless of the underlying file
  system.
- `.` and `..` segments are resolved when a URL is constructed.
- Users may type or paste platform-native paths (for example `C:\work`). The
  VFS offers a parsing helper that converts such input into a `Url` using
  platform-aware rules. This helper is part of the VFS boundary; code above the
  VFS never converts paths itself.
- Display names (the user-visible name of an entry) are separate from URL
  segments. A virtual node may have a display name that differs from its URL
  segment.

## 3. Data Model

### 3.0 Character Encoding Convention (Normative)

All strings that cross the VFS interface are **UTF-8** encoded. This is a
mandatory part of the contract:

- Every `std::string` parameter, return value, and struct field in the VFS
  headers (`url.hpp`, `types.hpp`, `stream.hpp`, `filesystem.hpp`,
  `registry.hpp`) holds UTF-8 encoded text: URL components, file and display
  names, diagnostic messages, metadata strings (owner, group, MIME type), and
  credential fields.
- Providers convert between UTF-8 and native representations at the boundary.
  On Windows, the platform layer (`src/vfs/windows/`) converts between UTF-8
  and wide-character (`wchar_t`, UTF-16) Win32 APIs; on POSIX systems native
  paths are already byte strings treated as UTF-8. Providers must never leak
  native encodings (ANSI code pages, locale-dependent encodings) across the
  interface.
- Diagnostics in `Result::message()` are human-readable English text encoded
  as UTF-8 and must be locale-independent.
- Stream content (`ReadStream::read` / `WriteStream::write`) is **raw binary**:
  the bytes are opaque and carry no text-encoding semantics. Interpreting
  file content as text (and in which encoding) is the responsibility of the
  layer above the VFS, never of a provider.

All structures below are platform-neutral. They may only reference the VFS
types and standard C++/Qt types, never platform handle types, native error
codes, or icon theme names.

### 3.1 `Capabilities`

A bitmask describing which operations are supported. The same set is used in
three places: at provider level (what the provider can do at all), at entry
level (what is possible for this entry), and when the UI decides which actions
to enable.

```text
Capabilities (bit flags):
  List          - can enumerate directory contents
  Stat          - can return metadata
  Read          - can open and read content
  Write         - can create and overwrite content
  CreateDir     - can create directories
  CreateFile    - can create files
  Rename        - can rename
  Delete        - can delete
  Copy          - can copy within the provider
  Move          - can move/rename within the provider
  SetMeta       - can change metadata (times, permissions, attributes)
  Preview       - supports content preview
  TreeExpand    - directory can be lazily expanded in the tree
  Resolve       - supports resolving aliases (symlinks, shortcuts)
```

### 3.2 `IconCategory`

The semantic category of a node or entry. This is the only cross-platform icon
representation in the VFS layer. It is defined in Section 6.

```text
Invalid, Folder, FolderOpen, File, Executable, Archive,
Drive (with a drive-kind hint: fixed/removable/optical/network),
NetworkHost, NetworkShare, NetworkWorkspace,
Home, Desktop, Documents, Downloads, Music, Pictures, Videos,
Trash, Computer, SpecialVirtual, GenericFile
```

### 3.3 `Entry`

The item returned by `List`. It is the minimal data needed to display an entry
in a pane or tree node.

| Field | Type | Meaning |
|-------|------|---------|
| `url` | `Url` | Canonical identifier of the entry. |
| `name` | string | Display name (file name for real entries, label for virtual nodes). |
| `isContainer` | bool | True for directories and expandable virtual nodes. |
| `category` | `IconCategory` | Semantic category for icon and classification. |
| `size` | optional uint64 | Size in bytes, when known. |
| `modified` | optional time point | Last modification time, when known. |
| `capabilities` | `Capabilities` | Operations supported for this entry. |

### 3.4 `Node`

A richer node used by tree views and operations, extending the entry with
parent and child hints.

| Field | Type | Meaning |
|-------|------|---------|
| `entry` | `Entry` | Entry data. |
| `parent` | optional `Url` | Parent in the logical tree, if meaningful. |
| `hasChildrenHint` | optional bool | Provider's hint whether expansion is worth asking for; may be unknown. |

### 3.5 `Meta`

Full metadata returned by `Stat` or used by `SetMeta`. Fields are optional and
filled when the provider knows them; missing fields are explicitly "unknown",
never fabricated.

| Field | Type | Meaning |
|-------|------|---------|
| `size` | optional uint64 | Size in bytes. |
| `modified` / `accessed` / `created` | optional time point | Timestamps. |
| `readOnly` | optional bool | Read-only attribute. |
| `permissions` | optional set of flags | Platform-neutral permission bits (read, write, execute for owner/group/other, or a coarse capability summary when the file system has no POSIX permissions). |
| `owner` / `group` | optional string | Owner identity, when meaningful. |
| `mimeType` | optional string | MIME type when detected. |
| `capabilities` | `Capabilities` | Supported operations. |

`SetMeta` receives a `Meta` plus a mask of fields to change, so providers can
ignore unsupported fields and report the resulting capabilities.

### 3.6 `Result` (Error Model)

Every operation completes with a `Result`:

```text
Result {
  ErrorCode code;      // platform-independent error code
  string       message;   // human-readable, locale-independent diagnostics
  optional<int> systemCode; // optional native code for diagnostics only
}
```

`ErrorCode` is a closed set independent of platform error codes. Examples:
`Ok`, `NotFound`, `AccessDenied`, `AlreadyExists`, `NotSupported`,
`InvalidArgument`, `Cancelled`, `Timeout`, `IoError`, `ConnectionFailed`,
`AuthenticationRequired`, `AuthenticationFailed`, `ReadOnly`, `NotEmpty`,
`Busy`, `QuotaExceeded`, `NetworkUnavailable`, `Unknown`.

`systemCode` may carry a native error code for logging, but code above the VFS
must never branch on it. Provider mappings from native codes to `ErrorCode`
are part of the provider contract (Section 9).

### 3.7 Streams

```text
ReadStream  { read(offset, length) -> Buffer | Result; size() -> optional<uint64>; close(); }
WriteStream { write(Buffer) -> size | Result; flush(); close(); }
```

- `ReadStream` supports random access by offset. Providers that cannot seek
  natively must emulate it or report a capability limitation.
- Streams are move-only, owned by the caller, and release resources on close or
  destruction (RAII). Underlying native handles are never exposed.
- Streams are synchronous like the rest of the VFS interface (each `read`/`write`
  blocks until it completes). The upper-layer task executor calls them on a
  worker thread and interrupts them between chunks; callers never block the UI
  thread.

### 3.8 `IconDescriptor`

The platform-neutral icon output. This is the key design point that keeps icon
handling out of the platform-specific layer below the VFS (see Section 6).

| Field | Type | Meaning |
|-------|------|---------|
| `category` | `IconCategory` | Semantic category of the icon. |
| `mimeType` | optional string | MIME type, when known. |
| `iconName` | optional string | A canonical (not platform-specific) icon name, only when the source provides one. |

The descriptor never contains a bitmap, a resource ID, or a platform icon
handle. It is data that any platform icon layer can translate.

### 3.9 Execution Model: Synchronous VFS, Asynchronous Upper Layer

**The VFS interface is synchronous (blocking).** Each `FileSystem` method performs
its work and returns a result or a `Result` error. The interface expresses
*file semantics* only; it does not carry a concurrency model.

Concurrency, progress, and cancellation are the responsibility of the layer
above the VFS:

- **Task<T>** (upper layer): wraps a synchronous VFS call and dispatches it to a
  worker thread (thread pool, `std::async`, or an application-owned executor).
  The UI never calls a `FileSystem` method directly. `Task<T>` carries progress,
  supports cancellation, and resolves to either a value `T` or a `Result`
  error. It is not part of the VFS interface and providers do not see it.
- **Progress** (upper layer): derived from chunked operations — the provider
  only has to expose offset-based `ReadStream`/`WriteStream`; the upper layer
  reports bytes processed versus total.
- **Cancellation** (upper layer): a cancellation flag checked between chunks;
  the upper layer stops feeding chunks and closes the stream. A cancelled
  operation returns `ErrorCode::Cancelled` from the upper-layer task. The
  provider itself needs no cancellation parameter.
- **Job** (upper layer): a named long-running operation (bulk copy, move, or
  delete) composed from synchronous VFS calls. It exposes progress,
  cancellation, item-level results, and a completion summary. `Job` is not a
  VFS method; see Section 8.3 for how the upper layer composes it.

Provider threading rule: a provider instance is **not required to be
reentrant**. The upper layer either serializes calls per provider/URL or gives
each concurrent operation its own session. Providers must make chunked reads
and writes interruptible between calls and release native handles via RAII on
close, error, or cancellation.

## 4. Core Interfaces

### 4.1 `FileSystem` (abstract provider)

Every provider implements the same interface. **All methods are synchronous
(blocking).** All paths are `Url`; all results use the data model above.
The VFS expresses file semantics only; asynchronous dispatch, progress, and
cancellation are provided by the layer above (Section 3.9).

```text
class FileSystem:
  // Lifecycle
  Result                Init(CredentialStore)  // prepare provider, verify connection when needed
  Capabilities          Capabilities()         // provider-level capabilities

  // Tree roots and listing
  vector<Entry>         RootHeader()           // top-level tree nodes for this provider/platform
  vector<Entry>         List(Url dir, ListOptions options)
  Entry                 Stat(Url target)
  Url                   Resolve(Url target) // canonicalize aliases (symlinks, shortcuts)

  // Content
  ReadStream               OpenRead(Url target)
  WriteStream              OpenWrite(Url target, WriteMode mode)
  PreviewResult            Preview(Url target, PreviewOptions options)

  // Icons
  IconDescriptor           Icon(Url target)

  // Mutations
  Result                Create(Url target, CreateKind kind)   // directory or file
  Result                Rename(Url target, string newName, RenameOptions options)
  Result                Delete(Url target, DeleteOptions options)
  Result                Copy(Url source, Url destination, CopyOptions options)
  Result                Move(Url source, Url destination, MoveOptions options)
  Meta                  SetMeta(Url target, Meta changes, MetaMask mask)
```

Notes:

- `Copy` and `Move` are **single-item synchronous operations** at the VFS level.
  Bulk operations, progress, cancellation, resume, and conflict prompts are
  composed by the upper layer as a `Job` (Section 8.3).
- `CopyOptions` and `MoveOptions` carry the `ConflictPolicy` and whether the
  provider may overwrite; see Section 8.4.
- The upper layer runs every call on a worker, never on the UI thread.

Supporting types:

```text
enum ListOptions      { IncludeHidden, Recursive, WithStats, Sort }
enum WriteMode        { Create, Overwrite, Append, Truncate }
enum CreateKind       { Directory, File }
enum RenameOptions    { Overwrite, FailIfExists }
enum DeleteOptions    { Recursive, MoveToTrash }
enum ConflictPolicy   { Fail, Overwrite, Skip, Rename }
struct CopyOptions    { ConflictPolicy conflict; }
struct MoveOptions    { ConflictPolicy conflict; }
```

`JobKind` is an upper-layer concept (Section 3.9) and is not part of the VFS
interface.

### 4.2 `Registry`

`Registry` is the routing layer above providers and below the rest of the
application. It owns the providers and maps a `Url` to the provider that
handles its scheme. All registry methods are synchronous like the provider
methods.

```text
class Registry:
  Register(scheme, Factory)               // provider factory for a scheme
  FileSystem* Resolve(Url)             // select provider by scheme + authority
  vector<Entry> TreeRoot()             // merged RootHeader across providers for the platform
  CredentialStore                         // resolves credentials for an authority
```

- The scheme determines the provider. The authority and credential store let
  the provider establish a connection (for example, an SMB server or an FTP
  host).
- `TreeRoot` merges the roots that the registered providers report for the
  current platform. Which roots appear on which platform is decided by the
  provider, not by the UI (see Section 5).
- Unknown schemes resolve to a "not supported" result rather than failing to
  compile or crashing.
- **Threading**: providers are not required to be reentrant. The upper layer
  (the task executor, Section 3.9) serializes calls per provider/URL or gives
  concurrent operations their own session. `Resolve` itself is safe to call
  from the upper layer's scheduler thread.

### 4.3 `VfsTreeModel` (above the VFS)

The tree model is a `QAbstractItemModel` built entirely on `Registry` and the
interfaces above. It loads a node's children by calling `List` on demand (lazy
loading) and expands virtual nodes with the same call. Because `List` is
synchronous, the model dispatches it through the upper-layer task executor
(Section 3.9) and never calls the provider on the UI thread. It contains no
platform logic and no icon theme logic; icons are requested as `IconDescriptor`
values and forwarded to the platform icon layer.

## 5. Directory Tree and `RootHeader`

### 5.1 Principle

The shape of the root of the directory tree differs between platforms. Rather
than hardcoding per-platform branches in the UI, each provider reports its own
top-level entries via `RootHeader`. The tree above the VFS treats every
returned entry uniformly: it may be shown, expanded, or selected.

### 5.2 `RootHeader` semantics

- `RootHeader` returns entries for the top level of the tree as this provider
  sees it for the current platform.
- Each returned entry is a virtual node or a mount point, described with the
  same `Entry` structure used for real files and directories.
- Entries are ordered as the provider prefers; the UI may sort by category
  (for example, "My Computer" first, then "Home", then network locations).

### 5.3 Example: Windows

On Windows, the top of the tree mirrors Explorer's model: "My Computer" is the
root, containing the drives and the user's "Home" and special folders.

```text
vfs:///                                   "My Computer"        (Computer)
├── local:///C:/                          "Local Disk (C:)"    (Drive, fixed)
├── local:///D:/                          "Data (D:)"          (Drive, fixed)
├── local:///E:/                          "USB Drive (E:)"     (Drive, removable)
├── vfs:///home                           "Home"               (Home)
│   ├── local:///.../Desktop              "Desktop"            (Desktop)
│   ├── local:///.../Documents            "Documents"          (Documents)
│   ├── local:///.../Downloads            "Downloads"          (Downloads)
│   ├── local:///.../Pictures             "Pictures"           (Pictures)
│   ├── local:///.../Music                "Music"              (Music)
│   └── local:///.../Videos               "Videos"             (Videos)
├── smb://                                "Network"            (NetworkWorkspace)
└── local:///$Trash                       "Recycle Bin"        (Trash)
```

Notes:

- On Windows 11, the known folders (Desktop, Documents, Downloads, Pictures,
  Music, Videos) live under "Home" rather than under "This PC"; the tree above
  the VFS does not care which layout the provider reports, because it renders
  whatever `RootHeader` returns.
- The "Home" node is a virtual node. Its children can be mounted known folders
  or real directories, both expressed as `Entry`.

### 5.4 Example: Linux

On Linux, the root is the filesystem root, with the home directory and mounted
volumes as distinguished nodes.

```text
vfs:///                         "Computer"       (Computer)
├── local:///                   "/"              (Drive)
├── local:///home/alice         "Home"           (Home)
├── local:///mnt/data           "data"           (Drive, mount)
├── smb://                      "Network"        (NetworkWorkspace)
└── local:///$Trash             "Trash"          (Trash)
```

### 5.5 Lazy loading rules

- `RootHeader` returns only the top level. It must not recursively scan the
  file system.
- Children of a node are fetched on first expansion via `List`. The provider
  may set `hasChildrenHint` to let the tree show an expand control without
  listing first.
- Virtual nodes that aggregate other providers (such as "Network") expand to
  their provider's listing (for example, hosts, then shares, then directories).
- `List` must return the same structure for real directories, virtual nodes,
  and network resources. The tree code above the VFS must not need to know
  which kind a node is to display and expand it.

## 6. Icon Presentation

### 6.1 Problem

Icon handling is the place where platform differences are most visible:

- **Windows** obtains icons from the Shell: `SHGetFileInfo` with a full PIDL
  (or a path with `SHGFI_ICON`), `SHGetKnownFolderIDList` with `SHGFI_PIDL` for
  special folders, and `SHGFI_USEFILEATTRIBUTES` to get a type icon from an
  extension without touching the disk. Handles are `HICON` and must be released
  with `DestroyIcon`.
- **Linux/XDG** resolves icons by freedesktop icon theme names (Icon Theme and
  Icon Naming specifications), often combined with a MIME type from
  `QMimeDatabase` (for example `text-x-generic`, `image-x-generic`, `folder`,
  `drive-harddisk`, `network-server`, `user-trash`).
- **Remote entries** (SMB, FTP) have no local Shell entry at all.

If the VFS returned bitmaps, it would leak platform icon handles, platform
names, and platform lookup behavior into every caller above it.

### 6.2 Decision

**The VFS returns a semantic `IconDescriptor`, never a bitmap.**

- `FileSystem::Icon(url)` returns `IconDescriptor` with a platform-neutral
  `IconCategory`, an optional MIME type, and an optional canonical icon name.
  It does not return `HICON`, `QIcon`, `QPixmap`, resource IDs, or
  theme-resolved bitmaps.
- A platform `IconProvider` (above the descriptor, in the platform integration
  layer) converts `IconDescriptor` to a native icon (a `QIcon` in Qt terms) for
  display. The conversion rules are the only part that differs by platform
  (see 6.4).
- `IconProvider` caches results by key
  `(category, mimeType, iconName, requestedSize)` and by icon source
  (theme vs. shell), so repeated requests are cheap.

### 6.3 `IconDescriptor` contract

```text
IconDescriptor {
  IconCategory category;     // required semantic category
  string       mimeType;     // optional; improves specificity when known
  string       iconName;     // optional; canonical name only, never a platform path
}
```

Rules for providers:

- A provider must be able to produce a meaningful descriptor without accessing
  the network and without the file being readable on disk. For remote entries
  use the file name extension and MIME detection, not a remote lookup.
- A provider must not return platform icon names or handles.
- When a category is insufficiently specific, `mimeType` (and `iconName`, when
  the source supplies a canonical name) refines it.

### 6.4 Platform mapping

The platform `IconProvider` maps `IconDescriptor` to a native icon.

| Platform | Input | Mapping |
|----------|-------|---------|
| Windows | Category + (extension/MIME) | Shell `SHGetFileInfo`: known folders via `SHGetKnownFolderIDList` + `SHGFI_PIDL`; drives via Shell drive PIDLs; ordinary files via extension or `SHGFI_USEFILEATTRIBUTES` (no disk access) |
| Linux/XDG | Category + MIME | `QIcon::fromTheme` with the freedesktop icon name selected from the category table (below); fall back to `QMimeDatabase::iconNameForType(mimeType)`; final fallback is a generic file/folder icon |
| macOS (future) | Category + type | `NSWorkspace::iconForFileType` or `iconForFile` |

Freedesktop icon-name selection (Linux) for the categories:

| `IconCategory` | freedesktop icon name |
|----------------|-----------------------|
| `Folder` / `FolderOpen` | `folder` (or `folder-open`) |
| `File` | MIME-derived name, else `text-x-generic` |
| `Executable` | `application-x-executable` |
| `Archive` | `package-x-generic` |
| `Drive` (fixed) | `drive-harddisk` |
| `Drive` (removable) | `drive-removable-media` |
| `Drive` (optical) | `drive-optical` |
| `Drive` (network) | `folder-remote` |
| `NetworkHost` | `network-server` |
| `NetworkShare` | `folder-remote` |
| `NetworkWorkspace` | `network-workgroup` |
| `Home` | `user-home` |
| `Desktop` | `user-desktop` |
| `Documents` | `folder-documents` |
| `Downloads` | `folder-download` |
| `Music` | `folder-music` |
| `Pictures` | `folder-pictures` |
| `Videos` | `folder-videos` |
| `Trash` | `user-trash` |
| `Computer` | `computer` |
| `SpecialVirtual` | `folder` |
| `GenericFile` | `text-x-generic` |

If a derived `IconDescriptor` has no matching theme entry, the platform icon
layer falls back to a generic file or folder icon; the VFS never needs to know
about this fallback.

### 6.5 Remote and inaccessible paths

- Icon resolution must not hit the network. For a file on an SMB share or an FTP
  server, the icon is derived from the entry's `category` and its name
  extension/MIME type.
- Windows icon acquisition for such entries uses `SHGFI_USEFILEATTRIBUTES` with
  a synthetic extension and `FILE_ATTRIBUTE_NORMAL`, so no disk or network
  access occurs.
- The VFS `Icon` call returns a descriptor; the platform layer decides whether
  to consult the Windows Shell or the freedesktop theme. This keeps the
  distinction out of the VFS interface.

### 6.6 Why this removes platform dependence

- No VFS interface signature mentions `HICON`, `QIcon`, `pidl`, a theme name,
  or a resource ID.
- The only cross-platform icon representation is the semantic category (plus
  MIME/name), which is identical on every platform and cacheable.
- Adding a new remote protocol only requires implementing `Icon` to return a
  category and MIME; platform icon code does not change.

## 7. Preview

Preview is content-driven and must not depend on the platform.

```text
PreviewResult {
  vector<PreviewKind> kinds;   // Text, Image, Hex, MetadataOnly
  optional<size_t>    size;
  optional<string>    mimeType;
  // content is read through a ReadStream; the UI renders it by kind
}
```

- `Preview` returns a description of how the content can be previewed plus a
  `ReadStream` (or the provider advertises `Preview` capability and the caller
  reads through `OpenRead`).
- Text and image detection use the MIME type inferred from the entry name and
  content; it is not platform-specific.
- Provider `Preview` capabilities tell the UI whether previewing is supported
  for a URL without opening it; `Preview` for an unsupported entry returns
  `NotSupported`.

## 8. File Operations Semantics

### 8.1 Unified model

All operations are expressed with `Url` source and target values and are
routed through `Registry` to the appropriate provider(s). The VFS decides
how to execute them; callers do not branch by platform.

### 8.2 Operations

| Operation | Contract |
|-----------|----------|
| `Create` | Create a directory or an empty file at the target URL. Fails with `AlreadyExists` unless the provider allows overwrite. |
| `Rename` | Change the entry's name within its directory. Fails with `AlreadyExists` unless `Overwrite` is requested. |
| `Delete` | Remove a file or (with `Recursive`) a directory tree. `MoveToTrash` is used when the platform/provider supports it; otherwise the operation reports `NotSupported`. |
| `SetMeta` | Apply the fields in the mask; unsupported fields are skipped and reported through the returned capabilities. |
| `Copy` | Copy one source item to a destination with a `ConflictPolicy` (synchronous). |
| `Move` | Move one source item to a destination (synchronous); see 8.3. |

All of these are synchronous single-item calls. The upper layer runs them on a
worker and composes them into jobs for bulk operations, progress, and
cancellation (Section 3.9).

### 8.3 Move, including cross-file-system move

`Move(source, destination)` is a synchronous single-item call. The VFS applies
the following rule:

1. If source and destination resolve to the same provider and the same mount,
   and the provider supports rename, use a rename-style move.
2. Otherwise, copy the source to the destination as a stream, then delete the
   source only after the copy succeeds. This is the cross-file-system path
   (for example `local://` to `smb://`, or between two different shares).
3. Partial failure is reported with a `Result`; no "half-deleted" source
   remains if the copy failed.

Bulk moves (multiple items) are composed by the upper layer as a `Job`: it
repeats the synchronous `Move` per item, reports progress, and checks a
cancellation flag between items. The VFS never sees `Job`, progress, or
cancellation. Callers never need to know whether a move was a rename or a
copy-then-delete.

### 8.4 Conflict policy

When the destination exists, the provider applies the caller's `ConflictPolicy`
(`Fail`, `Overwrite`, `Skip`, `Rename`). The default is `Fail`; the UI may
prompt the user and reissue with a chosen policy.

## 9. Provider Requirements

Each provider implements `FileSystem` and advertises `Capabilities()`. The
provider is responsible for mapping native errors to `ErrorCode` and native
path/casing rules to the `Url` model.

### 9.1 Local Windows (`local`)

- Backed by Win32 file APIs (enumerating, opening, creating, renaming, deleting,
  moving, attributes/timestamps).
- Casing and reserved names follow Windows rules; the provider normalizes them
  into the common model.
- Tree roots include "My Computer" with drives and "Home" with special folders
  as described in Section 5.3.

### 9.2 Local Linux (`local`)

- Backed by POSIX file APIs.
- Tree roots follow Section 5.4.
- Permission checks map to `AccessDenied` where possible; unsupported metadata
  fields are reported as unknown.

### 9.3 SMB (`smb`)

- SMB2/3 client. A user-space SMB2/3 client library (such as `libsmb2`) is the
  preferred approach because it is small, has minimal dependencies, and builds
  on multiple platforms; the Samba `libsmbclient` may be considered as an
  alternative subject to license and dependency review.
- Supports connection to a host, share enumeration, directory listing, read,
  write, rename, delete, create, and metadata where the protocol allows.
- Credentials are supplied via `CredentialStore`; they are never placed in the
  URL or logs.
- Icons for entries are derived from name/MIME, not from the server.

### 9.4 FTP (`ftp`)

- Implemented over a control channel with explicit data connections.
- Directory listing uses `MLSD` when the server supports it (structured
  listing), falling back to `LIST` parsing otherwise.
- Do not rely on Qt's built-in FTP support: in Qt 6 the
  `QNetworkAccessManager` FTP feature is disabled by default (`-feature-ftp`,
  Task QTBUG-80339).
- Supports listing, download, upload, create directory, rename, and delete;
  capabilities reflect what a given server exposes.

### 9.5 Provider contract

- All I/O is synchronous (blocking) and expresses file semantics only; the
  provider carries no concurrency model. Asynchronous dispatch, progress, and
  cancellation belong to the upper layer (Section 3.9).
- A provider instance is not required to be reentrant; concurrency is managed
  by the upper-layer scheduler.
- Every native handle is released via RAII on close, error, or cancellation;
  chunked reads and writes must be interruptible between calls.
- Native error codes are never exposed except as optional diagnostics
  (`Result::systemCode`).
- `List`, `Stat`, and `OpenRead` must not return platform-specific data in any
  field other than the documented `systemCode`.

## 10. Acceptance Criteria

A change is considered compliant with this design when all of the following
hold:

1. **No platform dependence above the VFS.** Code above the VFS boundary
   (views, tree model, operations orchestration, preview UI) contains no
   `#ifdef` on the platform, no platform API calls, and no platform types.
   Platform differences live only inside providers and the platform
   `IconProvider`.
2. **Icon neutrality.** The VFS interface never returns or accepts `HICON`,
   `QIcon`, `QPixmap`, `pidl`, resource IDs, or icon theme names. Icon needs are
   expressed only as `IconDescriptor`.
3. **Uniform listing.** `List` returns the same `Entry` structure for real
   directories, virtual nodes, and network resources.
4. **Tree root defined by providers.** The tree above the VFS contains no
   hardcoded platform branch; it renders exactly what `RootHeader` reports for
   the current platform, and loads children lazily.
5. **Complete operation set.** Create, rename, delete, modify, copy, move, and
   cross-file-system move are all available through the interface and use the
   conflict policy.
6. **Synchronous VFS, asynchronous upper layer.** `FileSystem` methods are
   synchronous; `Task<T>`, progress, cancellation, and `Job` live strictly
   above the VFS; the UI never calls a provider directly.
7. **Error neutrality.** Callers handle only `ErrorCode`; `systemCode` is
   never used for branching.
8. **Resource safety.** No handle or native icon leaks; credentials never
   appear in URLs or logs.
9. **Icon performance.** Icon lookup for remote or unreadable entries performs
   no network or disk presence check; icon results are cached.

## 11. Future Extensions

The interface is designed so new file systems can be added without breaking
the contract:

- **`archive://`** (zip, 7z): a read-only or read/write provider over archive
  containers.
- **`sftp://`**: SSH-based remote provider.
- **`s3://` / `webdav://`**: cloud storage providers.
- **`search://`**: virtual search results as a directory listing.
- **Icon themes**: a user-selectable icon theme layer above the VFS; the
  `IconDescriptor` contract stays unchanged.
- **Resumable jobs**: `Job` persistence for interrupted large transfers.

Adding a provider requires: implementing `FileSystem`, registering its scheme
and factory with `Registry`, declaring `Capabilities()`, mapping its tree
roots via `RootHeader`, and returning `IconDescriptor` values from `Icon`.
No code above the VFS changes.

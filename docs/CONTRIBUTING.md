# Contributing to FileForge

Thank you for contributing to FileForge, a cross-platform dual-pane file manager written in C++.

## Commit Message Convention

We follow the [Conventional Commits](https://www.conventionalcommits.org/) style.

**IMPORTANT**: The full commit message template — including the format, the allowed types, optional scopes, and all writing rules (imperative subject, 72-character wrap, footer conventions) — is defined in `.gitmessage` at the repository root. You **must read and strictly follow** the constraints defined in that template file for every commit.

### Enabling the Commit Template

Enable the template locally with:

```bash
git config commit.template .gitmessage
```

After this, `git commit` (without `-m`) will preload the template into your editor.

## Naming Conventions

The project enforces identifier naming with `readability-identifier-naming`
(configured in `.clang-tidy`); violations fail the lint step.

- **Classes, structs, type aliases, enums**: `CamelCase` (e.g. `Url`,
  `FileSystem`, `ErrorCode`).
- **Functions and methods**: `snake_case` (e.g. `parse`, `open_read`,
  `set_meta`). This includes static factory functions (e.g. `Result::success`,
  `Url::from_local_path`) and free functions.
- **Data members**: trailing underscore (e.g. `scheme_`).
- Local variables and parameters use `snake_case` by convention but are not
  currently enforced by clang-tidy.

## Code Formatting and Linting

The repository keeps C++ formatting and static analysis consistent with two tools:

- [clang-format](https://clang.llvm.org/docs/ClangFormat.html) for formatting, configured by `.clang-format`.
- [clang-tidy](https://clang.llvm.org/extra/clang-tidy/) for linting, configured by `.clang-tidy`.

Both tools are provided with LLVM or the "C++ Clang tools for Windows" component of Visual Studio. If they are not on your `PATH`, set the `CLANG_FORMAT` and `CLANG_TIDY` environment variables to their full paths.

### Running the Checks

Formatting and linting are run directly from the helper scripts:

```bash
python tools/format.py            # rewrite sources in place
python tools/format.py --check    # verify formatting, read-only
python tools/lint.py              # run clang-tidy
```

The lint script requires `build/compile_commands.json`, which is produced by a CMake configure step with `CMAKE_EXPORT_COMPILE_COMMANDS` enabled:

```bash
cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
```

Pass file or directory paths as positional arguments to limit the scope of either script. Exit codes are `0` for clean, `1` for violations, `2` for invalid arguments, and `3` when the required tool or compile database is unavailable.

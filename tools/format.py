#!/usr/bin/env python3
"""Format and format-check the FileForge C++ sources with clang-format.

The script discovers the repository's C++ sources, resolves a clang-format
executable and either rewrites the files in place or verifies that they are
already formatted.

Exit codes:
    0 - clean (all files are correctly formatted)
    1 - formatting violations were found (or fixed in --check mode)
    2 - invalid command line arguments
    3 - clang-format could not be located or is not executable
"""

from __future__ import annotations

import argparse
import glob
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent

CXX_SUFFIXES = frozenset({".hpp", ".h", ".cpp", ".cc", ".cxx", ".hxx", ".hh"})
IGNORED_DIRS = frozenset({"build", ".codebuddy", ".git", "vcpkg", "_deps", "CMakeFiles"})


def find_source_files(paths: list[str]) -> list[Path]:
    """Return sorted C++ source files under paths, or under the repo root."""
    roots = [Path(p).resolve() for p in paths] if paths else [REPO_ROOT]
    files: list[Path] = []
    for root in roots:
        if root.is_file():
            files.append(root)
            continue
        if not root.is_dir():
            continue
        for path in root.rglob("*"):
            if not path.is_file():
                continue
            if path.suffix.lower() not in CXX_SUFFIXES:
                continue
            if any(part in IGNORED_DIRS for part in path.relative_to(REPO_ROOT).parts):
                continue
            files.append(path)
    return sorted(set(files))


def find_vs_clang_format() -> str | None:
    """Search Visual Studio LLVM toolchain folders for clang-format."""
    pattern = (
        r"C:\Program Files\Microsoft Visual Studio\*\*\VC\Tools\Llvm\x64\bin\clang-format.exe"
    )
    for candidate in glob.glob(pattern):
        if Path(candidate).is_file():
            return candidate
    return None


def resolve_clang_format(explicit: str | None) -> str | None:
    """Resolve clang-format: --clang-format > CLANG_FORMAT env > PATH > VS."""
    if explicit:
        return explicit
    env_value = os.environ.get("CLANG_FORMAT")
    if env_value:
        return env_value
    on_path = shutil.which("clang-format")
    if on_path:
        return on_path
    return find_vs_clang_format()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Format FileForge C++ sources with clang-format.")
    parser.add_argument("--check", action="store_true", help="Check formatting without editing files.")
    parser.add_argument("--clang-format", metavar="PATH", help="Path to the clang-format executable.")
    parser.add_argument("--verbose", action="store_true", help="Print the executed commands.")
    parser.add_argument("paths", nargs="*", help="Optional files or directories to format.")
    args = parser.parse_args(argv)

    executable = resolve_clang_format(args.clang_format)
    if executable is None or not Path(executable).is_file():
        print(
            "error: clang-format not found. Install LLVM or the Visual Studio LLVM "
            "component, or set the CLANG_FORMAT environment variable.",
            file=sys.stderr,
        )
        return 3

    files = find_source_files(args.paths)
    if not files:
        print("No C++ source files found")
        return 0

    command = [executable, "--style=file"]
    if args.check:
        command.extend(["--dry-run", "--Werror"])
    else:
        command.append("-i")
    command.extend(str(f) for f in files)

    if args.verbose:
        print(f"[format] {' '.join(command)}")

    result = subprocess.run(command, capture_output=True, text=True, errors="replace")

    if result.stdout:
        print(result.stdout, end="")
    if result.stderr:
        print(result.stderr, end="", file=sys.stderr)

    if result.returncode != 0:
        print(f"[format] {len(files)} file(s) checked, formatting violations found.")
        return 1

    print(f"[format] {len(files)} file(s) checked, all clean.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

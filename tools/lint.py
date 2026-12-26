#!/usr/bin/env python3
"""Run clang-tidy over the FileForge C++ sources.

The script requires a compile database (``build/compile_commands.json``) that
is produced by a CMake configure step with ``CMAKE_EXPORT_COMPILE_COMMANDS``
enabled. Each source file is checked with the repository ``.clang-tidy``.

Exit codes:
    0 - no diagnostics
    1 - one or more diagnostics were reported
    2 - invalid command line arguments
    3 - clang-tidy or the compile database could not be found
"""

from __future__ import annotations

import argparse
import glob
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent

CXX_SUFFIXES = frozenset({".hpp", ".h", ".cpp", ".cc", ".cxx", ".hxx", ".hh"})
IGNORED_DIRS = frozenset({"build", ".codebuddy", ".git", "vcpkg", "_deps", "CMakeFiles"})
DIAGNOSTIC_PREFIXES = ("error:", "warning:")
NOTE_PREFIX = "note:"
MAX_OUTPUT_LINES = 40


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


def find_vs_clang_tidy() -> str | None:
    """Search Visual Studio LLVM toolchain folders for clang-tidy."""
    pattern = (
        r"C:\Program Files\Microsoft Visual Studio\*\*\VC\Tools\Llvm\x64\bin\clang-tidy.exe"
    )
    for candidate in glob.glob(pattern):
        if Path(candidate).is_file():
            return candidate
    return None


def resolve_clang_tidy(explicit: str | None) -> str | None:
    """Resolve clang-tidy: --clang-tidy > CLANG_TIDY env > PATH > VS."""
    if explicit:
        return explicit
    env_value = os.environ.get("CLANG_TIDY")
    if env_value:
        return env_value
    on_path = shutil.which("clang-tidy")
    if on_path:
        return on_path
    return find_vs_clang_tidy()


def find_compile_commands(explicit: str | None) -> Path | None:
    """Locate the compile database directory, defaulting to ``build``."""
    if explicit:
        candidate = Path(explicit)
        if candidate.is_dir():
            candidate = candidate / "compile_commands.json"
        return candidate if candidate.is_file() else None
    for build_dir in (REPO_ROOT / "build", Path.cwd() / "build"):
        candidate = build_dir / "compile_commands.json"
        if candidate.is_file():
            return candidate
    return None


def count_diagnostics(output: str) -> int:
    """Count diagnostic lines reported by clang-tidy."""
    return sum(1 for line in output.splitlines() if line.startswith(DIAGNOSTIC_PREFIXES))


def filter_output(output: str) -> list[str]:
    """Drop the ``note:`` context lines, keeping diagnostics and their source lines."""
    lines = [line for line in output.splitlines() if not line.startswith(NOTE_PREFIX)]
    return lines


def print_output(lines: list[str], verbose: bool) -> None:
    """Print the filtered clang-tidy output, truncating large blocks by default."""
    if verbose or len(lines) <= MAX_OUTPUT_LINES:
        for line in lines:
            print(line)
        return
    for line in lines[:MAX_OUTPUT_LINES]:
        print(line)
    print(f"... {len(lines) - MAX_OUTPUT_LINES} more line(s) omitted; use --verbose to see all.")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Run clang-tidy over FileForge C++ sources.")
    parser.add_argument("--build-dir", metavar="DIR", help="Directory containing compile_commands.json.")
    parser.add_argument("--clang-tidy", metavar="PATH", help="Path to the clang-tidy executable.")
    parser.add_argument("--verbose", action="store_true", help="Print the executed commands.")
    parser.add_argument("paths", nargs="*", help="Optional files or directories to check.")
    args = parser.parse_args(argv)

    executable = resolve_clang_tidy(args.clang_tidy)
    if executable is None or not Path(executable).is_file():
        print(
            "error: clang-tidy not found. Install LLVM or the Visual Studio LLVM "
            "component, or set the CLANG_TIDY environment variable.",
            file=sys.stderr,
        )
        return 3

    compile_commands = find_compile_commands(args.build_dir)
    if compile_commands is None:
        print(
            "error: compile_commands.json not found. Configure the project with "
            "CMAKE_EXPORT_COMPILE_COMMANDS enabled or pass --build-dir.",
            file=sys.stderr,
        )
        return 3

    files = find_source_files(args.paths)
    if not files:
        print("No C++ source files found")
        return 0

    build_dir = compile_commands.parent
    total_diagnostics = 0
    total_errors = 0

    for source in files:
        command = [executable, "-p", str(build_dir), str(source)]
        if args.verbose:
            print(f"[lint] {' '.join(command)}")

        started = time.perf_counter()
        result = subprocess.run(command, capture_output=True, text=True, errors="replace")
        elapsed = time.perf_counter() - started

        output = result.stdout + result.stderr
        count = count_diagnostics(output)
        total_diagnostics += count

        lines = filter_output(output)
        try:
            relative = source.relative_to(REPO_ROOT)
        except ValueError:
            relative = source

        if result.returncode != 0:
            total_errors += 1
            print(f"[lint] {relative}: failed (exit {result.returncode})")
            print_output(lines, args.verbose)
        elif count:
            print(f"[lint] {relative}: {count} warning(s) in {elapsed:.2f}s")
            print_output(lines, args.verbose)
        else:
            print(f"[lint] {relative}: clean ({elapsed:.2f}s)")

    if total_diagnostics or total_errors:
        print(
            f"[lint] {len(files)} file(s) checked, "
            f"{total_diagnostics} diagnostic(s), {total_errors} failure(s)."
        )
        return 1

    print(f"[lint] {len(files)} file(s) checked, all clean.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

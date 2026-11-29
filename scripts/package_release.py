#!/usr/bin/env python3
"""Build and stage canonical BC Awake release assets for a version or git ref."""

from __future__ import annotations

import argparse
import hashlib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_SLUG = "ffosilva/bc-awake"

# Mapping from PlatformIO environment name to release filename target alias.
TARGETS: tuple[tuple[str, str], ...] = (
    ("esp32dev", "esp32dev"),
    ("esp32cam", "esp32cam"),
    ("esp32cam-carrier", "esp32cam-carrier"),
    ("esp32-c3-devkitm-1", "esp32c3"),
)

HARDWARE_ASSETS: tuple[str, ...] = (
    "hardware/kicad/esp32cam-carrier/esp32cam-carrier.pdf",
    "hardware/kicad/esp32cam-carrier/esp32cam-carrier-bom.csv",
)

VERSION_RE = re.compile(r'^\s*#define\s+FW_VERSION\s+"([^"]+)"', re.MULTILINE)


def normalize_version(raw: str) -> str:
    """Strip a leading 'v' prefix from a version or tag string."""
    return raw[1:] if raw.startswith("v") else raw


def parse_fw_version(version_header: Path) -> str:
    """Read FW_VERSION from include/version.h."""
    if not version_header.is_file():
        raise FileNotFoundError(f"Version header not found: {version_header}")
    text = version_header.read_text(encoding="utf-8")
    match = VERSION_RE.search(text)
    if not match:
        raise ValueError(f"Could not parse FW_VERSION from {version_header}")
    return match.group(1)


def sha256_file(path: Path) -> str:
    """Return the hex SHA-256 digest for a file."""
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def run_cmd(cmd: list[str], cwd: Path) -> None:
    """Execute a subprocess command and raise on non-zero exit."""
    print(f"+ {' '.join(cmd)} (cwd={cwd})")
    subprocess.run(cmd, cwd=str(cwd), check=True)


def validate_requested_versions(
    fw_version: str, expected_version: str | None, expected_tag: str | None
) -> None:
    """Verify --version and --tag arguments match FW_VERSION."""
    checks = [
        ("--version", expected_version),
        ("--tag", expected_tag),
    ]
    for flag, value in checks:
        if value is not None and normalize_version(value) != fw_version:
            raise ValueError(
                f"{flag} '{value}' does not match FW_VERSION '{fw_version}' in include/version.h"
            )


def stage_assets(build_root: Path, out_dir: Path, fw_version: str) -> list[Path]:
    """Copy built firmware binaries and carrier hardware assets into out_dir."""
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    staged: list[Path] = []

    for pio_env, alias in TARGETS:
        src_bin = build_root / ".pio" / "build" / pio_env / "firmware.bin"
        if not src_bin.is_file():
            raise FileNotFoundError(f"Expected firmware binary not found: {src_bin}")
        dst_bin = out_dir / f"bc-awake-{alias}-v{fw_version}.bin"
        shutil.copy2(src_bin, dst_bin)
        staged.append(dst_bin)

    for rel_asset in HARDWARE_ASSETS:
        src_asset = build_root / rel_asset
        if not src_asset.is_file():
            raise FileNotFoundError(f"Expected hardware asset not found: {src_asset}")
        dst_asset = out_dir / src_asset.name
        shutil.copy2(src_asset, dst_asset)
        staged.append(dst_asset)

    expected_count = len(TARGETS) + len(HARDWARE_ASSETS)
    if len(staged) != expected_count:
        raise RuntimeError(f"Expected {expected_count} staged files, got {len(staged)}")

    for path in staged:
        if not path.is_file() or path.stat().st_size <= 0:
            raise RuntimeError(f"Staged asset is missing or empty: {path}")

    return staged


def print_summary(staged: list[Path], out_dir: Path, fw_version: str) -> None:
    """Print staged asset sizes, SHA-256 checksums, and gh release commands."""
    tag = f"v{fw_version}"
    print("\nStaged release assets:")
    print(f"{'Asset':<42} {'Size (bytes)':>12}  {'SHA-256'}")
    print("-" * 122)
    for path in staged:
        size = path.stat().st_size
        digest = sha256_file(path)
        print(f"{path.name:<42} {size:>12}  {digest}")

    try:
        display_dir = out_dir.relative_to(Path.cwd())
    except ValueError:
        display_dir = out_dir

    print("\nReady-to-run GitHub release commands:")
    print(
        f"  gh release create {tag} {display_dir}/* -R {REPO_SLUG} "
        f'--title "Release {tag}: <Short Summary>" --notes-file <notes.md>'
    )
    print(
        f"  gh release upload {tag} {display_dir}/* -R {REPO_SLUG} --clobber"
    )


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    """Parse CLI arguments."""
    parser = argparse.ArgumentParser(
        description="Build all BC Awake targets and stage canonical GitHub release assets."
    )
    parser.add_argument(
        "--ref",
        help="Optional git ref/tag/commit to build in an isolated temporary git worktree.",
    )
    parser.add_argument(
        "--version",
        help="Optional version assertion (X.Y.Z or vX.Y.Z) checked against include/version.h.",
    )
    parser.add_argument(
        "--tag",
        help="Optional release tag assertion (vX.Y.Z or X.Y.Z) checked against include/version.h.",
    )
    parser.add_argument(
        "--out-dir",
        type=Path,
        help="Output staging directory (defaults to dist/v<FW_VERSION>).",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    """Build all targets and stage canonical release assets."""
    args = parse_args(argv)

    pio_bin = shutil.which("pio") or shutil.which("platformio")
    if not pio_bin:
        print("Error: PlatformIO CLI ('pio' or 'platformio') not found on PATH.", file=sys.stderr)
        return 1

    repo_root = Path(__file__).resolve().parent.parent
    tmp_parent: str | None = None
    wt_dir: Path | None = None

    try:
        if args.ref:
            tmp_parent = tempfile.mkdtemp(prefix="bc-awake-rel-")
            wt_dir = Path(tmp_parent) / "worktree"
            run_cmd(["git", "worktree", "add", "--detach", str(wt_dir), args.ref], cwd=repo_root)
            build_root = wt_dir
        else:
            build_root = repo_root

        fw_version = parse_fw_version(build_root / "include" / "version.h")
        validate_requested_versions(fw_version, args.version, args.tag)

        out_dir = args.out_dir if args.out_dir else repo_root / "dist" / f"v{fw_version}"

        for pio_env, _ in TARGETS:
            run_cmd([pio_bin, "run", "-e", pio_env], cwd=build_root)

        staged = stage_assets(build_root, out_dir, fw_version)
        print_summary(staged, out_dir, fw_version)
        return 0
    except (FileNotFoundError, ValueError, RuntimeError, subprocess.CalledProcessError) as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1
    finally:
        if wt_dir is not None:
            subprocess.run(
                ["git", "worktree", "remove", "--force", str(wt_dir)],
                cwd=str(repo_root),
                check=False,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            subprocess.run(
                ["git", "worktree", "prune"],
                cwd=str(repo_root),
                check=False,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
        if tmp_parent is not None:
            shutil.rmtree(tmp_parent, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())

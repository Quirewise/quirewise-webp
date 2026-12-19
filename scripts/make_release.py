#!/usr/bin/env python3
"""Build, test, package and checksum a Quirewise WebP release.

Outputs into --dist (default: <repo>/dist):
  quirewise-webp-<version>-src.tar.gz
  quirewise-webp-<version>-<platform>-static.tar.gz / .zip
  quirewise-webp-<version>-<platform>-shared.tar.gz / .zip
  SHA256SUMS

The static and shared libraries are configured, built, tested and installed
into separate clean prefixes. The source archive comes from `git archive HEAD`
and requires a clean working tree (use --allow-dirty only for local drafts).

Verification / tamper detection:
  python scripts/make_release.py --verify <dist-dir>

Requirements: Python 3 standard library, CMake >= 3.21, a C11 compiler and
either Ninja or a platform generator. No external libraries are needed.
"""

import argparse
import hashlib
import os
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
MANAGED_PREFIX = "quirewise-webp-"


def run(command, cwd=None):
    print("+", " ".join(str(part) for part in command), flush=True)
    subprocess.run([str(part) for part in command], cwd=cwd, check=True)


def read_version(repo):
    text = (repo / "CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(r"project\s*\(\s*QuirewiseWebp\s+VERSION\s+([0-9.]+)", text)
    if not match:
        raise SystemExit("cannot determine project version from CMakeLists.txt")
    return match.group(1)


def platform_tag():
    if sys.platform.startswith("win"):
        os_name = "windows"
    elif sys.platform == "darwin":
        os_name = "macos"
    elif sys.platform.startswith("linux"):
        os_name = "linux"
    else:
        os_name = sys.platform
    machine = platform.machine().lower()
    if machine in ("x86_64", "amd64"):
        arch = "x64"
    elif machine in ("aarch64", "arm64"):
        arch = "arm64"
    else:
        arch = machine or "unknown"
    return "%s-%s" % (os_name, arch)


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def archive_tree(source_dir, base_name, dist_dir):
    """Write <base_name>.tar.gz and <base_name>.zip from an install prefix."""
    files = sorted(path for path in source_dir.rglob("*") if path.is_file())
    if not files:
        raise SystemExit("install prefix is empty: %s" % source_dir)
    tar_path = dist_dir / (base_name + ".tar.gz")
    with tarfile.open(tar_path, "w:gz") as archive:
        for path in files:
            archive.add(path, arcname=path.relative_to(source_dir).as_posix())
    zip_path = dist_dir / (base_name + ".zip")
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as archive:
        for path in files:
            archive.write(path, arcname=path.relative_to(source_dir).as_posix())
    print("archived %s (%d files)" % (base_name, len(files)))
    return [tar_path, zip_path]


def archive_source(repo, version, dist_dir, allow_dirty):
    git = shutil.which("git")
    has_git = (repo / ".git").exists()
    tar_path = dist_dir / ("%s%s-src.tar.gz" % (MANAGED_PREFIX, version))
    if has_git and git:
        status = subprocess.run([git, "-C", str(repo), "status", "--porcelain"],
                                capture_output=True, text=True, check=True)
        if status.stdout.strip() and not allow_dirty:
            raise SystemExit("working tree is dirty; commit before packaging "
                             "(or pass --allow-dirty for a local draft)")
        commit = subprocess.run([git, "-C", str(repo), "rev-parse", "HEAD"],
                                capture_output=True, text=True, check=True).stdout.strip()
        partial_path = dist_dir / (tar_path.name + ".partial")
        run([git, "-C", str(repo), "archive", "--format=tar.gz",
             "--prefix=%s%s/" % (MANAGED_PREFIX, version), "-o", partial_path, "HEAD"])
        os.replace(partial_path, tar_path)
        print("source archive from git commit %s" % commit)
        return [tar_path]
    # Fallback for an unpacked source tree without git metadata.
    exclude = {".git", "build", "dist", "_work", "__pycache__"}
    with tarfile.open(tar_path, "w:gz") as archive:
        for path in sorted(repo.rglob("*")):
            rel = path.relative_to(repo)
            if any(part in exclude for part in rel.parts):
                continue
            if path.is_file():
                archive.add(path,
                            arcname="%s%s/%s" % (MANAGED_PREFIX, version,
                                                 rel.as_posix()))
    print("source archive from working tree (no git metadata)")
    return [tar_path]


def write_checksums(dist_dir, files):
    lines = []
    for path in sorted(files, key=lambda p: p.name):
        lines.append("%s  %s" % (sha256_file(path), path.name))
    checksum_path = dist_dir / "SHA256SUMS"
    checksum_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("wrote %s (%d entries)" % (checksum_path, len(lines)))
    return checksum_path


def verify_dist(dist_dir):
    checksum_path = dist_dir / "SHA256SUMS"
    if not checksum_path.is_file():
        print("missing %s" % checksum_path, file=sys.stderr)
        return 1
    expected = {}
    for line in checksum_path.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        parts = line.split(None, 1)
        if len(parts) != 2 or len(parts[0]) != 64:
            print("malformed checksum line: %r" % line, file=sys.stderr)
            return 1
        expected[parts[1].strip()] = parts[0]
    actual = {path.name for path in dist_dir.iterdir()
              if path.is_file() and path.name != "SHA256SUMS"}
    missing = sorted(set(expected) - actual)
    unexpected = sorted(actual - set(expected))
    if missing:
        print("missing files: %s" % ", ".join(missing), file=sys.stderr)
        return 1
    if unexpected:
        print("unexpected files: %s" % ", ".join(unexpected), file=sys.stderr)
        return 1
    failed = False
    for name in sorted(expected):
        actual_hash = sha256_file(dist_dir / name)
        if actual_hash != expected[name]:
            print("CHECKSUM MISMATCH: %s (expected %s, got %s)" %
                  (name, expected[name], actual_hash), file=sys.stderr)
            failed = True
        else:
            print("OK %s" % name)
    return 1 if failed else 0


def build_and_package(args):
    repo = Path(args.repo).resolve()
    work = Path(args.work).resolve()
    dist = Path(args.dist).resolve()
    version = args.version or read_version(repo)
    tag = args.platform or platform_tag()
    work.mkdir(parents=True, exist_ok=True)
    dist.mkdir(parents=True, exist_ok=True)

    # Clean only managed artifacts from the output directory.
    for entry in dist.iterdir():
        if entry.name.startswith(MANAGED_PREFIX) or entry.name == "SHA256SUMS":
            if entry.is_dir():
                shutil.rmtree(entry)
            else:
                entry.unlink()

    cmake = shutil.which("cmake")
    ctest = shutil.which("ctest")
    if not cmake or not ctest:
        raise SystemExit("cmake and ctest must be on PATH")

    produced = []
    for linkage in ("static", "shared"):
        shared = "ON" if linkage == "shared" else "OFF"
        build_dir = work / ("build-" + linkage)
        install_dir = work / ("install-" + linkage)
        if build_dir.exists():
            shutil.rmtree(build_dir)
        if install_dir.exists():
            shutil.rmtree(install_dir)
        configure = [cmake, "-S", repo, "-B", build_dir]
        if args.generator:
            configure += ["-G", args.generator]
        configure += [
            "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_INSTALL_PREFIX=" + str(install_dir),
            "-DBUILD_TESTING=ON",
            "-DQUIREWISE_WEBP_BUILD_SHARED=" + shared,
        ]
        if args.cc:
            configure.append("-DCMAKE_C_COMPILER=" + args.cc)
        run(configure)
        run([cmake, "--build", build_dir, "--config", "Release", "--parallel"])
        run([ctest, "--test-dir", build_dir, "-C", "Release",
             "--output-on-failure", "--no-tests=error"])
        run([cmake, "--install", build_dir, "--config", "Release"])
        base = "%s%s-%s-%s" % (MANAGED_PREFIX, version, tag, linkage)
        produced += archive_tree(install_dir, base, dist)

    produced += archive_source(repo, version, dist, args.allow_dirty)
    checksum_path = write_checksums(dist, produced)
    print("release complete: %s" % checksum_path)
    if not args.no_verify:
        status = verify_dist(dist)
        if status != 0:
            raise SystemExit("self-verification of the generated release failed")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--repo", default=str(REPO))
    parser.add_argument("--work", default=str(REPO / "build" / "release"))
    parser.add_argument("--dist", default=str(REPO / "dist"))
    parser.add_argument("--version", default=None)
    parser.add_argument("--platform", default=None,
                        help="platform tag (default: <os>-<arch>)")
    parser.add_argument("--generator", default=None,
                        help="CMake generator, e.g. Ninja (default: platform default)")
    parser.add_argument("--cc", default=None, help="C compiler for CMake")
    parser.add_argument("--allow-dirty", action="store_true",
                        help="allow packaging with uncommitted changes (draft only)")
    parser.add_argument("--no-verify", action="store_true",
                        help="skip self-verification after checksum creation")
    parser.add_argument("--verify", metavar="DIST_DIR", default=None,
                        help="verify an existing release directory and exit")
    args = parser.parse_args()
    if args.verify:
        if not (args.generator or args.cc or args.work or args.dist or args.version):
            pass
        return verify_dist(Path(args.verify).resolve())
    return build_and_package(args)


if __name__ == "__main__":
    sys.exit(main())


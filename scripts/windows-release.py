#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Validate, package and publish a tag-built Windows x64 instrument."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import re
import runpy
import subprocess
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT/"build/windows-x64"
BINARY = "MARBLS.vst3/Contents/x86_64-win/MARBLS.vst3"
NUMBER = r"(?:0|[1-9][0-9]*)"


def parse(tag):
    match = re.fullmatch(rf"({NUMBER}\.{NUMBER}\.{NUMBER})(-PRE\.[1-9][0-9]*)?", tag)
    if not match:
        raise ValueError("Expected X.Y.Z or X.Y.Z-PRE.N with N starting at 1")
    return match[1], bool(match[2])


def validate(tag):
    version, _ = parse(tag)
    patterns = {
        ".cz.toml": (r'^version = "([^"]+)"$', 1),
        "CMakeLists.txt": (r"project\(MARBLS VERSION ([^ ]+)", 1),
        "cmake/PluginInfo.plist.in": (r"CFBundle(?:ShortVersionString|Version)</key><string>([^<]+)", 2),
        "src/plugin/PluginFactory.cpp": (r'"([^"]+)",kVstVersionString', 2),
    }
    for name, (pattern, count) in patterns.items():
        if re.findall(pattern, (ROOT/name).read_text(encoding="utf8"), re.M) != [version]*count:
            raise ValueError(f"{name} disagrees with {version}")


def names(tag):
    parse(tag)
    return [f"MARBLS-Windows-{tag}.zip", f"MARBLS-Source-{tag}.tar.gz",
            f"MARBLS-Build-{tag}.json", f"MARBLS-SHA256-{tag}.txt"]


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def command(*args):
    return subprocess.check_output(args, cwd=ROOT).decode("utf8").strip()


def sources(path):
    # Apply the same private-media exclusions as the Mac package. Restore
    # executable bits from Git even when packaging on a Windows checkout.
    include = runpy.run_path(str(ROOT/"scripts/package-source.py"))["include"]
    with (path.open("xb") as dest, gzip.GzipFile(filename="", mode="wb", fileobj=dest, mtime=0) as gz,
          tarfile.open(mode="w", fileobj=gz) as archive):
        for entry in command("git", "ls-files", "--stage", "-z").split("\0"):
            if not entry:
                continue
            meta, name = entry.split("\t", 1)
            if not include(Path(name)) and name not in (".cz.toml", ".github/workflows/windows-release.yml"):
                continue
            file = ROOT/name
            mode, oid, stage = meta.split()
            if mode not in ("100644", "100755") or stage != "0" or file.is_symlink():
                raise ValueError(f"Unexpected source {name}")
            info = archive.gettarinfo(str(file), arcname=name)
            info.mode = int(mode, 8) & 0o777
            info.uid = info.gid = 0
            info.mtime = 946684800  # 2000-01-01, representable in ZIP and tar
            info.uname = info.gname = ""
            with file.open("rb") as stream:
                archive.addfile(info, stream)


def package(tag, out):
    validate(tag)
    commit = command("git", "rev-parse", "HEAD")
    if commit != command("git", "rev-parse", "--verify", f"refs/tags/{tag}^{{commit}}"):
        raise ValueError("Tag does not identify this build")
    if command("git", "status", "--porcelain", "--untracked-files=normal"):
        raise ValueError("Build from a clean tagged checkout")
    binary = BUILD/BINARY
    data = binary.read_bytes()
    offset = int.from_bytes(data[60:64], "little")
    if data[:2] != b"MZ" or data[offset:offset+6] != b"PE\0\0\x64\x86":
        raise ValueError("Expected an AMD64 PE module")
    out.mkdir(parents=True, exist_ok=False)
    bundle, source, manifest, sums = [out/n for n in names(tag)]
    sources(source)
    with zipfile.ZipFile(bundle, "x", zipfile.ZIP_DEFLATED) as archive:
        def add(name, contents):
            entry = zipfile.ZipInfo(name, date_time=(2000, 1, 1, 0, 0, 0))
            entry.external_attr = 0o100644 << 16
            archive.writestr(entry, contents, compress_type=zipfile.ZIP_DEFLATED)

        add(BINARY, data)
        add("LICENSE", (ROOT/"LICENSE").read_bytes())
        add("README.md", (ROOT/"docs/WINDOWS.md").read_bytes())
        for path in sorted((ROOT/"licenses").rglob("*")):
            if path.is_file():
                add(path.relative_to(ROOT).as_posix(), path.read_bytes())
    with zipfile.ZipFile(bundle) as archive:
        if archive.testzip() or archive.read(BINARY) != data or not {"LICENSE", "licenses/THIRD_PARTY_NOTICES.md"} <= set(archive.namelist()):
            raise ValueError("ZIP verification failed")
    record = dict(tag=tag, commit=commit, platform="Windows 11 x64", module=BINARY,
                  module_sha256=digest(binary), dependencies_sha256=digest(ROOT/"docs/source-manifest.json"),
                  source_sha256=digest(source), package_sha256=digest(bundle),
                  compiler=command("clang-cl", "--version"), cmake=command("cmake", "--version").splitlines()[0],
                  ninja=command("ninja", "--version"))
    manifest.write_text(json.dumps(record, indent=2)+"\n", encoding="utf8", newline="\n")
    sums.write_text("".join(f"{digest(p)}  {p.name}\n" for p in (bundle, source, manifest)),
                    encoding="ascii", newline="\n")


def publish(tag, out, listing, create, finalize):
    _, pre = parse(tag)
    paths = [out/name for name in names(tag)]
    expected = {p.name: "sha256:"+digest(p) for p in paths}
    matches = [r for r in listing() if r["tag_name"] == tag]
    if not matches:
        create(tag, pre, paths)
        matches = [r for r in listing() if r["tag_name"] == tag]
    if len(matches) != 1:
        raise ValueError("Missing or ambiguous GitHub release")
    release = matches[0]
    assets = {a["name"]: a.get("digest") for a in release["assets"]}
    if assets != expected or len(release["assets"]) != len(expected):
        raise ValueError("Incomplete or different release assets. No files overwritten.")
    if pre and not release["draft"]:
        raise ValueError("The PRE release has already been published")
    if not pre and release["draft"]:
        finalize(release["id"])


def github(tag, out):
    validate(tag)
    manifest = json.loads((out/names(tag)[2]).read_text(encoding="utf8"))
    if manifest["tag"] != tag or manifest["commit"] != command("git", "rev-parse", "HEAD"):
        raise ValueError("Release artifact does not match the checkout")
    base = "repos/{owner}/{repo}/releases"

    def listing():
        pages = json.loads(command("gh", "api", "--paginate", "--slurp", base+"?per_page=100"))
        return [entry for page in pages for entry in page]

    def create(version, pre, paths):
        command("gh", "release", "create", version, "--verify-tag", "--draft",
                "--title", "MARBLS "+version, "--notes", "Windows 11 x64 VST3 for Live 12.",
                *(["--prerelease"] if pre else []), *paths)

    def finalize(identifier):
        result = json.loads(command("gh", "api", "--method", "PATCH", f"{base}/{identifier}", "-F", "draft=false"))
        if result["draft"] or result["tag_name"] != tag:
            raise ValueError("Final release publication could not be verified")

    publish(tag, out, listing, create, finalize)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("step", choices=("check", "package", "publish"))
    parser.add_argument("tag")
    args = parser.parse_args()
    validate(args.tag)
    if args.step != "check":
        (package if args.step == "package" else github)(args.tag, ROOT/"dist/windows")

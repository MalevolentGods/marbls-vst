#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Validate, package and publish tag-built Windows x64 and macOS arm64 instruments."""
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
MAC_BUILD = ROOT/"build/release"
MAC_BINARY = "MARBLS.vst3/Contents/MacOS/MARBLS"
MAC_FILES = (MAC_BINARY, "MARBLS.vst3/Contents/Info.plist", "MARBLS.vst3/Contents/PkgInfo",
             "MARBLS.vst3/Contents/_CodeSignature/CodeResources")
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


def mac_names(tag):
    parse(tag)
    return [f"MARBLS-macOS-arm64-{tag}.zip", f"MARBLS-Build-macOS-arm64-{tag}.json"]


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


def checked_commit(tag):
    validate(tag)
    commit = command("git", "rev-parse", "HEAD")
    if commit != command("git", "rev-parse", "--verify", f"refs/tags/{tag}^{{commit}}"):
        raise ValueError("Tag does not identify this build")
    if command("git", "status", "--porcelain", "--untracked-files=normal"):
        raise ValueError("Build from a clean tagged checkout")
    return commit


def package(tag, out):
    commit = checked_commit(tag)
    binary = BUILD/BINARY
    data = binary.read_bytes()
    offset = int.from_bytes(data[60:64], "little")
    if data[:2] != b"MZ" or data[offset:offset+6] != b"PE\0\0\x64\x86":
        raise ValueError("Expected an AMD64 PE module")
    out.mkdir(parents=True, exist_ok=False)
    bundle, source, manifest, sums = [out/n for n in names(tag)]
    sources(source)
    write_bundle(bundle, BUILD, (BINARY,), "WINDOWS.md")
    record = dict(tag=tag, commit=commit, platform="Windows 11 x64", module=BINARY,
                  module_sha256=digest(binary), dependencies_sha256=digest(ROOT/"docs/source-manifest.json"),
                  source_sha256=digest(source), package_sha256=digest(bundle),
                  compiler=command("clang-cl", "--version"), cmake=command("cmake", "--version").splitlines()[0],
                  ninja=command("ninja", "--version"))
    manifest.write_text(json.dumps(record, indent=2)+"\n", encoding="utf8", newline="\n")
    sums.write_text("".join(f"{digest(p)}  {p.name}\n" for p in (bundle, source, manifest)),
                    encoding="ascii", newline="\n")


def write_bundle(bundle, build, files, guide):
    with zipfile.ZipFile(bundle, "x", zipfile.ZIP_DEFLATED) as archive:
        def add(name, contents, mode=0o100644):
            entry = zipfile.ZipInfo(name, date_time=(2000, 1, 1, 0, 0, 0))
            entry.create_system = 3
            entry.external_attr = mode << 16
            archive.writestr(entry, contents, compress_type=zipfile.ZIP_DEFLATED)

        for name in files:
            add(name, (build/name).read_bytes(), 0o100755 if name == MAC_BINARY else 0o100644)
        add("LICENSE", (ROOT/"LICENSE").read_bytes())
        add("README.md", (ROOT/"docs"/guide).read_bytes())
        for path in sorted((ROOT/"licenses").rglob("*")):
            if path.is_file():
                add(path.relative_to(ROOT).as_posix(), path.read_bytes())
    with zipfile.ZipFile(bundle) as archive:
        if (archive.testzip() or any(archive.read(n) != (build/n).read_bytes() for n in files)
                or not {"LICENSE", "licenses/THIRD_PARTY_NOTICES.md"} <= set(archive.namelist())):
            raise ValueError("ZIP verification failed")


def package_mac(tag, out):
    commit = checked_commit(tag)
    plugin = MAC_BUILD/"MARBLS.vst3"
    binary = MAC_BUILD/MAC_BINARY
    if command("lipo", "-archs", binary) != "arm64":
        raise ValueError("Expected a native arm64 module")
    command("codesign", "--verify", "--deep", "--strict", plugin)
    entries = list(plugin.rglob("*"))
    if any(p.is_symlink() for p in entries) or {
            p.relative_to(MAC_BUILD).as_posix() for p in entries if p.is_file()} != set(MAC_FILES):
        raise ValueError("Unexpected macOS bundle contents")
    out.mkdir(parents=True, exist_ok=False)
    bundle, manifest = [out/name for name in mac_names(tag)]
    write_bundle(bundle, MAC_BUILD, MAC_FILES, "MACOS.md")
    record = dict(tag=tag, commit=commit, platform="macOS arm64", module=MAC_BINARY,
                  module_sha256=digest(binary), dependencies_sha256=digest(ROOT/"docs/source-manifest.json"),
                  package_sha256=digest(bundle), compiler=command("xcrun", "clang++", "--version"),
                  sdk=command("xcrun", "--show-sdk-build-version"), cmake=command("cmake", "--version").splitlines()[0])
    manifest.write_text(json.dumps(record, indent=2)+"\n", encoding="utf8", newline="\n")


def verify_package(tag, commit, bundle, manifest, module):
    record = json.loads(manifest.read_text(encoding="utf8"))
    if (record["tag"] != tag or record["commit"] != commit or record["module"] != module
            or record["package_sha256"] != digest(bundle)):
        raise ValueError("Release artifact does not match the checkout or manifest")
    with zipfile.ZipFile(bundle) as archive:
        if hashlib.sha256(archive.read(module)).hexdigest() != record["module_sha256"]:
            raise ValueError("Module digest mismatch")
    return record


def publish(tag, out, listing, create, finalize):
    _, pre = parse(tag)
    paths = [out/name for name in names(tag) + mac_names(tag)]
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
    commit = checked_commit(tag)
    windows, source, manifest, sums = [out/name for name in names(tag)]
    mac, mac_manifest = [out/name for name in mac_names(tag)]
    record = verify_package(tag, commit, windows, manifest, BINARY)
    verify_package(tag, commit, mac, mac_manifest, MAC_BINARY)
    if digest(source) != record["source_sha256"]:
        raise ValueError("Source archive digest mismatch")
    sums.write_text("".join(f"{digest(p)}  {p.name}\n" for p in (windows, source, manifest, mac, mac_manifest)),
                    encoding="ascii", newline="\n")
    base = "repos/{owner}/{repo}/releases"

    def listing():
        pages = json.loads(command("gh", "api", "--paginate", "--slurp", base+"?per_page=100"))
        return [entry for page in pages for entry in page]

    def create(version, pre, paths):
        command("gh", "release", "create", version, "--verify-tag", "--draft",
                "--title", "MARBLS "+version, "--notes", "VST3 for Windows 11 x64 and macOS 26+ Apple Silicon (ad hoc signed, not notarized).",
                *(["--prerelease"] if pre else []), *paths)

    def finalize(identifier):
        result = json.loads(command("gh", "api", "--method", "PATCH", f"{base}/{identifier}", "-F", "draft=false"))
        if result["draft"] or result["tag_name"] != tag:
            raise ValueError("Final release publication could not be verified")

    publish(tag, out, listing, create, finalize)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("step", choices=("check", "package", "package-mac", "publish"))
    parser.add_argument("tag")
    args = parser.parse_args()
    validate(args.tag)
    if args.step == "package":
        package(args.tag, ROOT/"dist/windows")
    elif args.step == "package-mac":
        package_mac(args.tag, ROOT/"dist/macos")
    elif args.step == "publish":
        github(args.tag, ROOT/"dist/release")

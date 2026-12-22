"""Package a native emulator build from this release checkout."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile


ROOT = Path(__file__).resolve().parent


def build_info(target, files):
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    changes = subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT, text=True)
    dependencies = ["zlib"]
    if "WOLFSSL-LICENSE.txt" in files:
        dependencies.append("wolfssl")
    if "CURL-LICENSE.txt" in files:
        dependencies.append("curl")
    if "SBEMU-LICENSE.txt" in files:
        dependencies.append("sbemu")
    pins = []
    for dependency in dependencies:
        pin = subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=ROOT / "third_party" / dependency, text=True).strip()
        pins.append(f"{dependency} revision: {pin}\n")
    dependency_info = "".join(pins)
    return (
        f"Source revision: {revision}\n"
        f"Working tree changes included: {'yes' if changes else 'no'}\n"
        f"{dependency_info}"
        f"Target: {target}\n"
    )


def package(target, output):
    release = json.loads((ROOT / "release-files.json").read_text(encoding="utf-8"))
    version = release.get("target_versions", {}).get(target, release["version"])
    if os.environ.get("GITHUB_REF_TYPE") == "tag" and os.environ.get("GITHUB_REF_NAME") != f"v{version}":
        raise SystemExit(f"Expected release tag v{version}")
    base = f"{release['name']}-v{version}-{target}"
    files = {**release["docs"], **release["targets"][target]}
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp) / base
        folder.mkdir()
        (folder / "BUILD-INFO.txt").write_text(build_info(target, files), encoding="utf-8")
        for asset, source in files.items():
            dest = folder / asset
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / source, dest)
        if target.startswith("windows") or target == "dos-x86":
            archive = Path(shutil.make_archive(str(output / base), "zip", temp, base))
        else:
            archive = output / f"{base}.tar.gz"
            executables = {f"{base}/{asset}" for asset in files if asset.endswith("-linux")}

            def linux_modes(member):
                if member.name in executables:
                    member.mode = 0o755
                return member

            with tarfile.open(archive, "w:gz") as stream:
                stream.add(folder, arcname=base, filter=linux_modes)
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    archive.with_name(archive.name + ".sha256").write_bytes(
        f"{digest}  {archive.name}\n".encode("ascii"))
    print(archive)


if __name__ == "__main__":
    manifest = json.loads((ROOT / "release-files.json").read_text(encoding="utf-8"))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=manifest["targets"])
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    default_output = ROOT / ("build/dos-packages" if args.target == "dos-x86" else "dist")
    package(args.target, (args.output or default_output).resolve())

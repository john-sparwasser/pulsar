"""Export local AddmusicK sources independently. Keep no song data or SPCs."""
import argparse
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import tempfile
import zipfile
import zlib

GROUPS = "Addmusic_sample groups.txt"
TARGET = re.compile(rb"#(?:amk|amm|am4)\b", re.I)


# Some authors put a complete group definition inside a readme.
GROUP_BLOCK = re.compile(rb'(?im)^[ \t]*#[\w-]+\s*\{[^{}]*?\.brr"[^{}]*\}')


def export(tool, root, source):
    with tempfile.TemporaryDirectory() as folder:
        output = Path(folder) / "test.spc"
        try:
            result = subprocess.run(
                [tool, "--project", root, "--spc", source.resolve(), output],
                capture_output=True, text=True, errors="replace", timeout=30,
            )
        except subprocess.TimeoutExpired:
            return "timeout after 30 seconds"
        if result.returncode == 0 and output.is_file() and output.stat().st_size == 0x10200:
            return None
        return result.stderr.strip() or f"invalid output (exit {result.returncode})"


def unpack(archive, folder):
    # Create regular files only. Never unpack executables, symlinks or the supplied SPC.
    sources, groups, samples = [], [], []
    with zipfile.ZipFile(archive) as package:
        budget = 64 * 1024 * 1024
        if len(package.infolist()) > 4096:
            raise ValueError("too many archive entries")
        for entry in package.infolist():
            path = PurePosixPath(entry.filename.replace("\\", "/"))
            ext = path.suffix.lower()
            if entry.is_dir() or ext not in (".txt", ".mml", ".brr"):
                continue
            if "__MACOSX" in path.parts or path.name.startswith("._"):
                continue
            if path.is_absolute() or ".." in path.parts or ":" in str(path):
                raise ValueError("unsafe archive path")
            if entry.file_size > min(budget, 16 * 1024 * 1024):
                raise ValueError("archive exceeds extraction limits")
            budget -= entry.file_size
            target = folder / path
            if ext == ".brr":
                samples.append((target, entry))
                continue
            data = package.read(entry)
            filename = path.name.lower().replace(" ", "")
            if filename in ("addmusic_samplegroups.txt", "samplegroup.txt", "samplegroups.txt"):
                groups.append(data)
                continue
            if ext == ".txt" and not TARGET.search(data):
                if "readme" in path.stem.lower().replace(" ", ""):
                    groups.extend(GROUP_BLOCK.findall(data))
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            with target.open("xb") as output:
                output.write(data)
            sources.append(target)
        if sources:
            for target, entry in samples:
                target.parent.mkdir(parents=True, exist_ok=True)
                with target.open("xb") as output:
                    output.write(package.read(entry))
    return sources, groups


def check_zip(tool, project, archive):
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp) / "songs"
        sources, groups = unpack(archive, folder)
        if not sources:
            return []
        # An archive may supplement the project's stock groups or supply samples/.
        root = project
        if groups or (folder / "samples").is_dir():
            root = Path(tmp) / "project"
            root.mkdir()
            for base in (project, folder):
                if (base / "samples").is_dir():
                    shutil.copytree(base / "samples", root / "samples", dirs_exist_ok=True)
            # Custom groups can refer to a BRR folder next to the song.
            if groups:
                for sample in folder.rglob("*"):
                    if sample.suffix.lower() == ".brr" and sample.is_file():
                        dest = root / "samples" / sample.relative_to(folder)
                        dest.parent.mkdir(parents=True, exist_ok=True)
                        if not dest.exists():
                            shutil.copyfile(sample, dest)
            if (project / GROUPS).is_file():
                groups.insert(0, (project / GROUPS).read_bytes())
            definitions = (g[3:] if g.startswith(b"\xef\xbb\xbf") else g for g in groups)
            (root / GROUPS).write_bytes(b"\n".join(definitions))
        return [(source.relative_to(folder), export(tool, root, source)) for source in sources]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pulsar", type=Path, help="path to the Pulsar executable")
    parser.add_argument("project", type=Path, help="folder with sample groups and samples/")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--songs", type=Path, help="song folder (default: PROJECT/music)")
    mode.add_argument("--zips", type=Path, help="folder of ZIP downloads (top level only)")
    args = parser.parse_args()
    tool = args.pulsar.resolve()
    root = args.project.resolve()
    songs = args.zips or args.songs or root / "music"
    if not tool.is_file() or not root.is_dir() or not songs.is_dir():
        parser.error("check the executable, project folder and song folder")
    results = []
    errors = skipped = tested = 0
    if args.zips:
        for archive in sorted(songs.iterdir()):
            if archive.suffix.lower() != ".zip" or archive.is_symlink() or not archive.is_file():
                continue
            try:
                tracks = check_zip(tool, root, archive)
            except (OSError, EOFError, ValueError, RuntimeError, zipfile.BadZipFile, zlib.error) as exc:
                print(f"{archive.name}: {exc}")
                errors += 1
                continue
            if not tracks:
                skipped += 1
                continue
            tested += 1
            results.extend((f"{archive.name}/{name}", error) for name, error in tracks)
        print(f"{tested} song ZIPs, {skipped} without source, {errors} archive errors")
    else:
        for source in sorted(songs.rglob("*")):
            if source.suffix.lower() in (".txt", ".mml") and source.is_file():
                results.append((source.relative_to(songs), export(tool, root, source)))
    failures = 0
    for name, error in results:
        if error:
            print(f"{name}: {error}")
            failures += 1
    print(f"{len(results) - failures}/{len(results)} SPC exports passed")
    return int(bool(errors or failures or not results))


if __name__ == "__main__":
    raise SystemExit(main())

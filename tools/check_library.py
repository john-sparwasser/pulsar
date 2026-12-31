"""Export local AddmusicK sources independently. Keep no song data or SPCs."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pulsar", type=Path, help="path to the Pulsar executable")
    parser.add_argument("project", type=Path, help="folder with sample groups and samples/")
    parser.add_argument("--songs", type=Path, help="song folder (default: PROJECT/music)")
    args = parser.parse_args()
    tool = args.pulsar.resolve()
    root = args.project.resolve()
    songs = args.songs or root / "music"
    if not tool.is_file() or not root.is_dir() or not songs.is_dir():
        parser.error("check the executable, project folder and song folder")
    sources = sorted(p for p in songs.rglob("*") if p.suffix.lower() in (".txt", ".mml") and p.is_file())
    if not sources:
        parser.error("no .txt or .mml files found")
    failures = 0
    for source in sources:
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / "test.spc"
            try:
                result = subprocess.run(
                    [tool, "--project", root, "--spc", source.resolve(), output],
                    capture_output=True, text=True, errors="replace", timeout=30,
                )
                if result.returncode == 0 and output.is_file() and output.stat().st_size == 0x10200:
                    continue
                error = result.stderr.strip() or f"invalid output (exit {result.returncode})"
            except subprocess.TimeoutExpired:
                error = "timeout after 30 seconds"
            failures += 1
            print(f"{source.relative_to(songs)}: {error}")
    print(f"{len(sources) - failures}/{len(sources)} SPC exports passed")
    return int(failures != 0)


if __name__ == "__main__":
    raise SystemExit(main())

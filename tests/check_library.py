"""Exercise ZIP import using only synthetic MML and samples."""
from pathlib import Path
import subprocess
import sys
import tempfile
from zipfile import ZipFile

from fixture import brr

checker = Path(__file__).resolve().parents[1] / "tools/check_library.py"
tool = Path(sys.argv[1]).resolve()


def check(ok):
    result = subprocess.run([sys.executable, checker, tool, project, "--zips", downloads],
                            capture_output=True, text=True, timeout=30)
    assert result.returncode == (0 if ok else 1), (result.stdout, result.stderr)
    return result.stdout


with tempfile.TemporaryDirectory() as tmp:
    downloads = Path(tmp) / "Downloads"
    downloads.mkdir()
    project = Path(tmp) / "project"
    (project / "samples").mkdir(parents=True)
    (project / "samples/EMPTY.brr").write_bytes(b"")
    (project / "samples/tone.brr").write_bytes(brr)
    groups = project / "Addmusic_sample groups.txt"
    groups.write_text('#default { "tone.brr" }')
    source = ('#amk 4\n#path "kit"\n#samples { #default #my-kit "../EMPTY.brr" }\n'
              '#instruments { "other.brr" $FF $E0 $00 $03 $00 }\n#0 @30 r4')
    with ZipFile(downloads / "demo.ZIP", "w") as pack:
        pack.writestr("README.txt", "Sample group instructions\n#my-kit { \"kit/other.brr\" }")
        pack.writestr("kit/other.brr", brr)
        pack.writestr("first.txt", source)
        pack.writestr("second.mml", "#amk 2\n#0 r4")
        pack.writestr("demo.spc", b"ignored")
    with ZipFile(downloads / "other.zip", "w") as pack:
        pack.writestr("notes.txt", "No MML here")
    with ZipFile(downloads / "nested.zip", "w") as pack:
        pack.writestr("sub/SAMPLEGROUP.txt", '#kit-2 { "tone.brr" }')
        pack.writestr("sub/test.txt", '#amk 4\n#samples { #kit-2 "test.brr" }\n#0 r4')
        pack.writestr("sub/test.brr", brr)
    before = {p.name: p.read_bytes() for p in downloads.iterdir()}
    result = check(True)
    assert "2 song ZIPs, 1 without source" in result and "3/3 SPC exports passed" in result, result
    assert before == {p.name: p.read_bytes() for p in downloads.iterdir()}
    assert groups.read_text() == '#default { "tone.brr" }'
    assert not (project / "samples/kit").exists()
    with ZipFile(downloads / "unsafe.zip", "w") as pack:
        pack.writestr("..\\escape.txt", "#amk 4\n#0 r4")
    with ZipFile(downloads / "invalid.zip", "w") as pack:
        pack.writestr("test.txt", '#amk 4\n#path "kit"\n#samples { "../../outside.brr" }\n#0 r4')
    (downloads / "broken.zip").write_bytes(b"broken")
    result = check(False)
    assert "unsafe archive path" in result and "2 archive errors" in result, result
    assert "invalid resource path" in result and "3/4 SPC exports passed" in result, result

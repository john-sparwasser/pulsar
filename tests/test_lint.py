import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from lint_driver import lint_snes, lint_spc


class DriverLintTests(unittest.TestCase):
    def test_unsafe_dsp_writes(self):
        source = """NextPhrase:
            call EchoReset
            %dspi($6C, $20)
            %dsp($4C)
        KeyOn:
            mov $F2, #$4C
        """
        self.assertEqual([n for n, _ in lint_spc(source)], [2, 3, 4, 6])

    def test_direct_page_truncation(self):
        source = """!pan = $0380
            mov !pan+x,y
            mov !pan+x,a
            mov $80+x,y
            mov $380+y,x
        """
        self.assertEqual([n for n, _ in lint_spc(source)], [2, 5])

    def test_missing_upload_guards(self):
        source = """Boot:
            JSR Upload
            STZ $2140
        Nmi:
            JSR Upload
        """
        self.assertEqual([n for n, _ in lint_snes(source)], [2, 2, 2, 5])

    def test_safe_writes_and_comments(self):
        source = """InitDsp:
            %dspi($6C, $20)
        StartSong:
            call EchoReset
        KeyOn:
            mov $F2,#$5C
            mov $F3,#$00
            mov $F2,#$4C
            ; %dspi($6C, $00)
        """
        self.assertEqual(list(lint_spc(source)), [])


if __name__ == "__main__":
    unittest.main()

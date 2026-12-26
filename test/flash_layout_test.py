"""Regression: unnamed flash is not necessarily unused flash."""
from pathlib import Path
import importlib.util
import os
import runpy
import tempfile
import shutil
import unittest
ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('layout',ROOT/'tools/check_flash_layout.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
class Layout(unittest.TestCase):
    def changed(self,old,new):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d);(p/'src').mkdir();(p/'config/partitions').mkdir(parents=True)
            shutil.copy2(ROOT/'src/blackbox.cpp',p/'src/blackbox.cpp')
            s=(ROOT/'config/partitions/cyd.csv').read_text()
            self.assertIn(old,s)
            (p/'config/partitions/cyd.csv').write_text(s.replace(old,new))
            with self.assertRaises(ValueError):m.check(p)
    def test_missing_journal(self):self.changed('duress,   data, 0x40,    0x3FF000, 0x1000,','')
    def test_wrong_journal_type(self):self.changed('duress,   data, 0x40,','duress,   data, 0x41,')
    def test_current(self):self.assertEqual(m.check(ROOT),1966080)
    def test_proposed_reclaim_rejected(self):
        self.changed('0x1F0000, 0x1E0000','0x1F0000, 0x200000')
    def test_evenly_enlarged_slots_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d);(p/'src').mkdir();(p/'config/partitions').mkdir(parents=True);shutil.copy2(ROOT/'src/blackbox.cpp',p/'src/blackbox.cpp')
            s=(ROOT/'config/partitions/cyd.csv').read_text().replace('0x10000,  0x1E0000,','0x10000,  0x1F0000,').replace('0x1F0000, 0x1E0000,','0x200000, 0x1F0000,')
            (p/'config/partitions/cyd.csv').write_text(s)
            with self.assertRaisesRegex(ValueError,'BlackBox'):m.check(p)
    def test_overlapping_apps(self):self.changed('0x1F0000, 0x1E0000','0x1E0000, 0x1E0000')
    def test_unaligned_app(self):self.changed('0x1F0000, 0x1E0000','0x1F1000, 0x1E0000')
    def test_beyond_flash(self):self.changed('0x3F0000, 0xF000','0x3F0000, 0x20000')

class RendererLayout(unittest.TestCase):
    def setUp(self):
        self.layout = runpy.run_path(str(ROOT / "tools/render_layout.py"))

    def test_reject_unknown_script(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            (root / "ld").mkdir()
            (root / "ld/sections.ld").write_text(self.layout["ANCHOR"])
            with self.assertRaises(RuntimeError):
                self.layout["render_script"](root, root)
            self.assertFalse((root / "render-sections.ld").exists())

    def test_only_reorder_flash_code(self):
        for base in (ROOT.parent / "platformio",
                     Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))):
            sdk = base / "packages/framework-arduinoespressif32/tools/sdk/esp32"
            if (sdk / "ld/sections.ld").exists():
                break
        else:
            self.skipTest("ESP32 SDK unavailable")
        source = sdk / "ld/sections.ld"
        original = source.read_text()
        with tempfile.TemporaryDirectory() as d:
            result = self.layout["render_script"](sdk, Path(d))
            self.assertEqual(result.parent, Path(d))
            text = result.read_text()
            order = self.layout["ORDER"]
            self.assertEqual(text.count(order), 1)
            self.assertEqual(text.replace(order, ""), original)
            self.assertEqual(source.read_text(), original)
            self.assertIn(order, text.split(".flash.text :", 1)[1].split(">default_code_seg", 1)[0])
            for line in order.splitlines():
                for word in line.replace("(", " ").replace(")", " ").split():
                    if word.startswith("."):
                        self.assertTrue(word.startswith((".text", ".literal")), word)


if __name__=='__main__':unittest.main()

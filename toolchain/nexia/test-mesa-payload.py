"""Regression checks for the single-package Xbox graphics runtime."""
from pathlib import Path
import tempfile
import unittest
import mesa_payload


class RuntimeChecks(unittest.TestCase):
    def test_static_runtime(self):
        core = ["api-ms-win-core-synch-l1-2-0.dll"]
        mesa_payload.verify_imports("osmesa.dll", core)
        mesa_payload.verify_imports("nexiagl.dll", core + ["OSMesa.dll"])
        for external in ("VCRUNTIME140_APP.dll", "MSVCP140_APP.dll", "VCRUNTIME140_1.dll",
                         "api-ms-win-crt-runtime-l1-1-0.dll", "other.dll"):
            with self.subTest(external=external), self.assertRaises(ValueError):
                mesa_payload.verify_imports("osmesa.dll", core + [external])
        for missing in ([], core):
            with self.assertRaises(ValueError):
                mesa_payload.verify_imports("nexiagl.dll", missing)

    def test_archive_must_be_pinned(self):
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            archive = work / "test.tar.xz"
            archive.write_bytes(b"substituted source")
            with self.assertRaisesRegex(ValueError, "Unexpected Mesa source"):
                mesa_payload.extract(archive, work)
            self.assertFalse((work / "source").exists())


if __name__ == "__main__":
    unittest.main()

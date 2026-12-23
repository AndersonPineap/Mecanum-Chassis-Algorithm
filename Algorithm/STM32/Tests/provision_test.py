"""Exercise header creation without retaining or printing any working credential."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys
import unittest

TOOL = Path(__file__).resolve().parents[1] / "tools" / "provision.py"


class ProvisionTest(unittest.TestCase):
    def test_files(self):
        with TemporaryDirectory() as tmp:
            src = Path(tmp) / "car key.pcb3key"
            dst = Path(tmp) / "vehicle_key.hpp"

            def invoke(*args, success=True):
                result = subprocess.run([sys.executable, "-B", TOOL, *args], capture_output=True)
                self.assertEqual(result.returncode == 0, success)
                self.assertFalse(result.stdout)
                if src.is_file():
                    self.assertNotIn(src.read_bytes().strip(), result.stderr)

            invoke("--header", dst)
            self.assertIn("hasVehicleKey=false", dst.read_text())
            invoke("--new", src)
            self.assertEqual(len(bytes.fromhex(src.read_text())), 16)
            original = src.read_bytes()
            invoke("--new", src, success=False)
            self.assertTrue(src.read_bytes() == original)
            invoke("--header", dst, "--from-file", src)
            material = bytes.fromhex(src.read_text())
            self.assertTrue("vehicleKey{" + ",".join(map(str, material)) + "}" in dst.read_text())
            invoke("--header", dst)
            self.assertIn("hasVehicleKey=false", dst.read_text())
            for bad in (bytes(range(16)).hex(), "0"*32, "zz"*16, "123"):
                src.write_text(bad)
                invoke("--header", dst, "--from-file", src, success=False)


if __name__ == "__main__":
    unittest.main()

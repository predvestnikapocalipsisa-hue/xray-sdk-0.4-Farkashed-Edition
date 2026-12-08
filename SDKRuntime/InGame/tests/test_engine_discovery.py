"""Regression checks against supplied real binaries; no game/PDB execution."""
import copy
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
import discover_engine as discovery


FIXTURES = {
    "3.444": {
        "sha256": "f052a52d5fd931422b3b69e4fc1b1b8775b5c17c9497218b5a6b72434ed3db7c",
        "entries": {"level_load": "0x23ac0", "renderer_load": "0x212c50",
                    "spawn_parse": "0x69d5a0", "fs_r_open": "0xb37d0", "fs_rs_open": "0xb2f40"}},
    "3.515": {
        "sha256": "a91d62877f2a5e0280aaaaed12d74b4af5495e3e813abb95287e04122966fca5",
        "entries": {"level_load": "0x22340", "renderer_load": "0x207b10",
                    "spawn_parse": "0x646040", "spawn_by_name": "0x645ca0",
                    "spawn_from_save": "0x645740", "collision_load": "0x47e00",
                    "fs_r_open": "0xa9e10", "fs_rs_open": "0xa9b20"}},
}


class DiscoveryRegression(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.profiles = {}
        for version, fixture in FIXTURES.items():
            path = Path("E:/OGSR " + version + "/bin_x64/xrEngine.exe")
            if path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == fixture["sha256"]:
                cls.profiles[version] = discovery.scan(path)

    def profile(self, version):
        if version not in self.profiles:
            self.skipTest("Matching local binary unavailable: " + version)
        return self.profiles[version]

    def test_known_entries_and_fingerprints(self):
        for version, fixture in FIXTURES.items():
            with self.subTest(version=version):
                profile = self.profile(version)
                self.assertFalse(profile["hook_installation_allowed"])
                for role, rva in fixture["entries"].items():
                    result = profile["roles"][role]
                    self.assertEqual(result["status"], "single_candidate", role)
                    item, = result["candidates"]
                    self.assertEqual(item["rva"], rva, role)
                    self.assertFalse(item["abi_verified"])
                    self.assertFalse(item["runtime_validated"])
                    signature = item["entry_signature"]
                    self.assertIn(rva, signature["executable_matches"])

    def test_modified_build_keeps_inlined_overloads_ambiguous(self):
        roles = self.profile("3.444")["roles"]
        self.assertEqual(roles["spawn_by_name"]["status"], "ambiguous")
        self.assertEqual(roles["spawn_from_save"]["status"], "ambiguous")
        for role in ["spawn_by_name", "spawn_from_save", "collision_load"]:
            self.assertTrue(all(c["warnings"] for c in roles[role]["candidates"]), role)

    def test_verify_rejects_different_binary_and_tampered_addresses(self):
        profile = self.profile("3.515")
        path = profile["image"]["path"]
        good = discovery.verify(profile, path)
        self.assertTrue(good["verified"])
        self.assertFalse(good["hook_installation_allowed"])
        wrong_hash = copy.deepcopy(profile)
        wrong_hash["image"]["sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "SHA256"):
            discovery.verify(wrong_hash, path)
        tampered = copy.deepcopy(profile)
        tampered["roles"]["spawn_parse"]["candidates"][0]["rva"] = "0x646041"
        with self.assertRaisesRegex(ValueError, "evidence"):
            discovery.verify(tampered, path)
        tampered["hook_installation_allowed"] = True
        with self.assertRaisesRegex(ValueError, "must not authorize"):
            discovery.verify(tampered, path)

    def test_cli_does_not_overwrite_input(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "engine.exe"
            original = b"fixture: must not be overwritten"
            path.write_bytes(original)
            result = subprocess.run([sys.executable, str(TOOLS / "discover_engine.py"),
                                     "scan", str(path), "--output", str(path)], capture_output=True)
            self.assertEqual(result.returncode, 1)
            self.assertIn(b"cannot replace", result.stderr)
            self.assertEqual(path.read_bytes(), original)


if __name__ == "__main__":
    unittest.main()

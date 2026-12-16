import hashlib
import shutil
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

from tools import sign_windows_update as signing


class WindowsUpdateSigningTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.setup = self.root / "unsigned.exe"
        self.setup.write_bytes(b"MZhi")

    def test_wire_format_and_bounds(self):
        expected = b"Zitter-Windows-x64-Update-v1\n0.3.0\n4\n"
        expected += hashlib.sha256(b"MZhi").hexdigest().encode() + b"\n"
        self.assertEqual(signing.manifest_body(self.setup, "0.3.0"), expected)
        for version in ("v1.2.3", "01.2.3", "1.2.3.4", "4294967296.0.0", "1.2.3\n"):
            with self.assertRaises(ValueError):
                signing.manifest_body(self.setup, version)
        self.setup.write_bytes(b"")
        with self.assertRaises(ValueError):
            signing.manifest_body(self.setup, "0.3.0")

    @unittest.skipUnless(shutil.which("openssl"), "requires OpenSSL")
    def test_signing_requires_matching_key_and_checked_final_payload(self):
        secret = self.root / "test.pem"
        signing.run("openssl", "genpkey", "-algorithm", "Ed25519", "-out", secret)
        public = signing.run("openssl", "pkey", "-in", secret, "-pubout", "-outform", "DER")
        with self.assertRaises(ValueError):
            signing.signed_manifest(b"test", secret, bytes(32), self.root)
        with zipfile.ZipFile(self.setup, "a") as archive:
            archive.writestr("zitter.exe", b"test")
        calls = []
        real_run = signing.run

        def fake_certificate(*args):
            if args[0] != "signtool":
                return real_run(*args)
            calls.append(args[1])
            if args[1] == "sign":
                with args[-1].open("ab") as file:
                    file.write(b"test certificate")

        with mock.patch.object(signing, "pinned_key", return_value=public[-32:]), \
                mock.patch.object(signing, "run", side_effect=fake_certificate):
            exe, sidecar = signing.sign_release(self.setup, self.root / "release", "1.2.3",
                                                "a" * 40, "https://timestamp.invalid", secret)
            self.assertEqual(calls, ["sign", "verify"])
            self.assertEqual(sidecar.name, "Zitter-v1.2.3-windows-x64-setup.exe.update-signature")
            self.assertEqual(sidecar.read_bytes()[:-128], signing.manifest_body(exe, "1.2.3"))
            self.assertNotEqual(sidecar.read_bytes()[:-128], signing.manifest_body(self.setup, "1.2.3"))
            exe2, sidecar2 = signing.sign_release(self.setup, self.root / "ed25519", "1.2.3",
                                                  None, None, secret)
            self.assertEqual(calls, ["sign", "verify"])
            self.assertEqual(exe2.read_bytes(), self.setup.read_bytes())
            self.assertEqual(sidecar2.read_bytes()[:-128], signing.manifest_body(exe2, "1.2.3"))
            for certificate, timestamp in [(None, "https://timestamp.invalid"), ("a" * 40, None)]:
                with self.assertRaises(ValueError):
                    signing.sign_release(self.setup, self.root / "partial", "1.2.3",
                                         certificate, timestamp, secret)
            with self.assertRaises(FileExistsError):
                signing.sign_release(self.setup, exe.parent, "1.2.3", "a" * 40,
                                     "https://timestamp.invalid", secret)

#!/usr/bin/env python3
"""Sign the final self-extracting installer and its Windows update manifest."""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
PIN_HEADER = ROOT / "chromium/app/updater_win.h"
ED25519_SPKI = bytes.fromhex("302a300506032b6570032100")
NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)


def pinned_key():
    match = re.search(r'^inline constexpr char kUpdatePublicKeyHex\[\] = "([0-9a-fA-F]{64})";$',
                      PIN_HEADER.read_text(encoding="utf-8"), re.MULTILINE)
    if not match or not int(match[1], 16):
        raise ValueError("Provision the Ed25519 public key in updater_win.h before building")
    return bytes.fromhex(match[1])


def manifest_body(path, version):
    if not re.fullmatch(r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}", version) or any(
            int(part) > 0xffffffff for part in version.split(".")):
        raise ValueError("Expected a canonical three-component release version")
    size = path.stat().st_size
    if not 0 < size <= 600 * 1024 * 1024:
        raise ValueError("Installer outside the Windows updater size limit")
    with path.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    return f"Zitter-Windows-x64-Update-v1\n{version}\n{size}\n{digest}\n".encode("ascii")


def run(*args):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, stdin=subprocess.DEVNULL,
                          creationflags=NO_WINDOW).stdout


def signed_manifest(body, key, public_key, scratch):
    if key.suffix == ".dpapi":
        import win32crypt
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey

        # Decrypt only in the publisher's process. Never stage a plaintext key.
        seed = win32crypt.CryptUnprotectData(key.read_bytes(), None, None, None, 1)[1]
        private = Ed25519PrivateKey.from_private_bytes(seed)
        if private.public_key().public_bytes_raw() != public_key:
            raise ValueError("Signing key does not match the compiled Windows update key")
        signature = private.sign(body)
        Ed25519PublicKey.from_public_bytes(public_key).verify(signature, body)
        return body + signature.hex().encode("ascii")

    # OpenSSL Ed25519 uses one-shot signing and needs a seekable input.
    message = scratch / "message"
    signature = scratch / "signature"
    public = scratch / "public.der"
    message.write_bytes(body)
    public.write_bytes(ED25519_SPKI + public_key)
    if run("openssl", "pkey", "-in", key, "-pubout", "-outform", "DER") != public.read_bytes():
        raise ValueError("Signing key does not match the compiled Windows update key")
    run("openssl", "pkeyutl", "-sign", "-rawin", "-inkey", key,
        "-in", message, "-out", signature)
    run("openssl", "pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
        "-inkey", public, "-in", message, "-sigfile", signature)
    data = signature.read_bytes()
    if len(data) != 64:
        raise ValueError("Unexpected Ed25519 signature size")
    return body + data.hex().encode("ascii")


def sign_release(source, destination, version, certificate, timestamp, key):
    if (certificate or timestamp) and (
            not re.fullmatch("[0-9a-fA-F]{40}", certificate or "") or
            not (timestamp or "").startswith("https://")):
        raise ValueError("Expected a certificate thumbprint and HTTPS timestamp URL")
    public = pinned_key()
    destination.mkdir(parents=True, exist_ok=True)
    installer = destination / f"Zitter-v{version}-windows-x64-setup.exe"
    sidecar = installer.with_suffix(".exe.update-signature")
    if installer.exists() or sidecar.exists():
        raise FileExistsError("Use a fresh release directory for signing")
    with tempfile.TemporaryDirectory(dir=destination) as folder:
        scratch = Path(folder)
        staged = scratch / "setup.exe"
        shutil.copyfile(source, staged)
        if certificate:
            run("signtool", "sign", "/sha1", certificate, "/fd", "SHA256",
                "/tr", timestamp, "/td", "SHA256", staged)
            run("signtool", "verify", "/pa", "/all", staged)
        # A certificate table after the ZIP must leave its directory readable.
        with zipfile.ZipFile(staged) as archive:
            if "zitter.exe" not in archive.namelist() or archive.testzip() is not None:
                raise ValueError("Signed installer payload is invalid")
        body = manifest_body(staged, version)
        manifest = signed_manifest(body, key, public, scratch)
        if manifest_body(staged, version) != body:
            raise ValueError("Installer changed during signing")
        (scratch / "manifest").write_bytes(manifest)
        staged.rename(installer)
        (scratch / "manifest").rename(sidecar)
    return installer, sidecar


if __name__ == "__main__":
    from package_win import version

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("setup", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--certificate", help="certificate store SHA-1 thumbprint")
    parser.add_argument("--timestamp", help="RFC 3161 HTTPS endpoint")
    parser.add_argument("--key", required=True, type=Path, help="external Ed25519 PEM or DPAPI file")
    args = parser.parse_args()
    print(*sign_release(args.setup, args.destination, version(), args.certificate,
                        args.timestamp, args.key), sep="\n")

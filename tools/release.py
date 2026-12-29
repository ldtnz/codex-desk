"""Prepare and package an externally signed Codex Desk application using ESP-IDF 5.5."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import rsa
from esptool.bin_image import ESP32C6FirmwareImage
from intelhex import IntelHex

sys.path.append(str(Path(os.environ["IDF_PATH"]) / "components/partition_table"))
from gen_esp32part import PartitionTable

BUILD = Path("build")
DIST = Path("dist")
TO_SIGN = Path(".work/to-sign.bin")
SECTOR = 0x1000
SLOT = 0x270000
LAYOUT = [
    ("nvs",       1, 0x02, 0x009000, 0x006000),
    ("phy_init",  1, 0x01, 0x00F000, 0x001000),
    ("factory",   0, 0x00, 0x010000, 0x300000),
    ("otadata",   1, 0x00, 0x311000, 0x002000),
    ("ota_0",     0, 0x10, 0x320000, SLOT),
    ("ota_1",     0, 0x11, 0x590000, SLOT),
]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def check_image(data):
    image = ESP32C6FirmwareImage(io.BytesIO(data))
    require(image.chip_id == image.ROM_LOADER.IMAGE_CHIP_ID and
            image.flash_mode == 2 and image.flash_size_freq == 0x30,
            "Expected ESP32-C6, DIO, 8 MB, 80 MHz")
    require(image.append_digest and image.data_length + 32 == len(data) and
            image.calc_digest == image.stored_digest and image.calculate_checksum() == image.checksum,
            "Invalid ESP image checksum, digest or length")


def payload():
    config = json.loads((BUILD / "config/sdkconfig.json").read_text())
    required = {"IDF_TARGET": "esp32c6", "ESPTOOLPY_FLASHSIZE": "8MB",
                "BOOTLOADER_APP_ROLLBACK_ENABLE": True, "SECURE_SIGNED_ON_UPDATE": True,
                "SECURE_SIGNED_APPS_NO_SECURE_BOOT": True, "SECURE_SIGNED_APPS_RSA_SCHEME": True,
                "SECURE_BOOT": False, "SECURE_BOOT_BUILD_SIGNED_BINARIES": False,
                "SECURE_FLASH_ENC_ENABLED": False}
    for key, value in required.items():
        require(config.get(key) == value, f"Unexpected configuration of {key}")
    version = json.loads((BUILD / "project_description.json").read_text())["project_version"]
    require(re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version) and len(version) < 32, "Invalid release version")
    app = (BUILD / "codex-desk.bin").read_bytes()
    check_image(app)
    # First segment begins with esp_app_desc_t, after the 24 + 8 byte ESP headers.
    require(app[32:36] == b"\x32\x54\xcd\xab" and app[48:80].rstrip(b"\0") == version.encode() and
            app[80:112].rstrip(b"\0") == b"codex-desk", "Wrong application or version")
    app += b"\xff" * (-len(app) % SECTOR)
    require(len(app) + SECTOR <= SLOT, "Signed application would exceed the OTA slot")
    return version, app


def stage_usb(path, signed):
    boot = (BUILD / "bootloader/bootloader.bin").read_bytes()
    table = (BUILD / "partition_table/partition-table.bin").read_bytes()
    ota = (BUILD / "ota_data_initial.bin").read_bytes()
    check_image(boot)
    require(len(boot) < 0x8000 and boot[32] == 80, "Unexpected bootloader")
    partitions = PartitionTable.from_binary(table)
    require([(p.name, p.type, p.subtype, p.offset, p.size) for p in partitions] == LAYOUT and
            all(not p.get_flags_list() for p in partitions) and partitions.to_binary() == table,
            "Unexpected partition layout")
    require(ota == b"\xff" * (2 * SECTOR), "Unexpected OTA initialization data")
    # Sparse HEX deliberately skips NVS, PHY, the reserved sector and both OTA applications.
    parts = {0: boot, 0x8000: table, 0x10000: signed, 0x311000: ota}
    firmware = IntelHex()
    for start, data in parts.items():
        firmware.puts(start, data)
    firmware.write_hex_file(str(path))
    del firmware
    verify = IntelHex(str(path))
    require(verify.segments() == [(a, a + len(b)) for a, b in parts.items()] and
            all(verify.tobinstr(start=a, size=len(b)) == b for a, b in parts.items()),
            "HEX verification failed")


def report(path):
    data = path.read_bytes()
    print(path, len(data), "bytes SHA-256", hashlib.sha256(data).hexdigest())


def finish(public, signature):
    version, app = payload()
    require(TO_SIGN.read_bytes() == app, "Build changed since preparation")
    key = serialization.load_der_public_key(public.read_bytes())
    require(isinstance(key, rsa.RSAPublicKey) and key.key_size == 3072 and
            signature.stat().st_size == 384, "Expected RSA-3072 public key and signature")
    DIST.mkdir(exist_ok=True)
    with TemporaryDirectory(dir=DIST) as folder:
        folder = Path(folder)
        pem = folder / "public.pem"
        pem.write_bytes(key.public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        ota = folder / f"Codex-Desk-{version}-OTA.bin"
        usb = folder / f"Codex-Desk-{version}-USB.hex"
        espsecure = [sys.executable, "-m", "espsecure"]
        subprocess.run([*espsecure, "sign_data", "--version", "2", "--pub-key", pem,
                        "--signature", signature, "--output", ota, TO_SIGN], check=True)
        subprocess.run([*espsecure, "verify_signature", "--version", "2", "--keyfile", pem, ota], check=True)
        signed = ota.read_bytes()
        require(len(signed) == len(app) + SECTOR and signed.startswith(app), "Unexpected signed payload")
        stage_usb(usb, signed)
        for path in (usb, ota):
            report(path.replace(DIST / path.name))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("prepare")
    package = commands.add_parser("finish")
    package.add_argument("public", type=Path)
    package.add_argument("signature", type=Path)
    args = parser.parse_args()
    if args.action == "prepare":
        _, app = payload()
        TO_SIGN.parent.mkdir(exist_ok=True)
        TO_SIGN.write_bytes(app)
        report(TO_SIGN)
    else:
        finish(args.public, args.signature)


if __name__ == "__main__":
    main()

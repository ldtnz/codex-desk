"""Exercise packaging with synthetic images. Run in the IDF Python environment."""
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa
from esptool.bin_image import ESP32C6FirmwareImage, ELFSection
from intelhex import IntelHex

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import release


def invoke(*args, ok=True):
    p = subprocess.run([sys.executable, "-B", ROOT / "tools/release.py", *args],
                       text=True, capture_output=True)
    if ok:
        assert p.returncode == 0, (p.stdout, p.stderr)
    else:
        assert p.returncode != 0


def test():
    # The test uses the configured build options, no cross-compile or board required.
    for path in ["build/config/sdkconfig.json", "build/project_description.json"]:
        Path(path).parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(ROOT / path, path)
    version = json.loads(Path("build/project_description.json").read_text())["project_version"]
    table_path = Path("build/partition_table/partition-table.bin")
    table_path.parent.mkdir()
    table = release.PartitionTable.from_csv((ROOT / "partitions.csv").read_text())
    table_path.write_bytes(table.to_binary())
    Path("build/ota_data_initial.bin").write_bytes(b"\xff" * 8192)
    Path("build/bootloader").mkdir()
    img = ESP32C6FirmwareImage()
    img.flash_mode = 2
    img.flash_size_freq = 0x30
    img.segments = [ELFSection(b".dram0.bootdesc", 0x40800000, b"P" + bytes(255))]
    img.save("build/bootloader/bootloader.bin")
    descriptor = struct.pack("<I12x32s32s176x", 0xABCD5432, version.encode(), b"codex-desk")
    img.segments = [ELFSection(b".flash.appdesc", 0x42000020, descriptor)]
    img.save("build/codex-desk.bin")
    invoke("prepare")
    data = release.TO_SIGN.read_bytes()
    assert data == Path("build/codex-desk.bin").read_bytes().ljust(4096, b"\xff")
    # IDF's normal --secure-pad-v2 path aligns the image to a full MMU page.
    img.secure_pad = "2"
    img.save("build/codex-desk.bin")
    invoke("prepare")
    data = release.TO_SIGN.read_bytes()
    assert len(data) == 65536 and data == Path("build/codex-desk.bin").read_bytes()

    # The ephemeral test key is never serialized or exported.
    key = rsa.generate_private_key(public_exponent=65537, key_size=3072)
    Path("public.der").write_bytes(key.public_key().public_bytes(
        serialization.Encoding.DER, serialization.PublicFormat.PKCS1))
    signature = key.sign(data, padding.PSS(mgf=padding.MGF1(hashes.SHA256()), salt_length=32),
                         hashes.SHA256())
    args = ("finish", "public.der", "signature.bin")
    Path("signature.bin").write_bytes(bytes(384))
    invoke(*args, ok=False)
    Path("signature.bin").write_bytes(signature)
    release.TO_SIGN.write_bytes(data + b"\0")
    invoke(*args, ok=False)
    release.TO_SIGN.write_bytes(data)
    assert not list(Path("dist").glob("Codex*"))
    invoke(*args)
    usb = Path(f"dist/Codex-Desk-{version}-USB.hex")
    ota = Path(f"dist/Codex-Desk-{version}-OTA.bin").read_bytes()
    assert len(ota) == len(data) + 4096 and ota.startswith(data)
    base = IntelHex(str(usb))
    assert base.tobinstr(start=0x10000, size=len(ota)) == ota
    assert [a for a, _ in base.segments()] == [0, 0x8000, 0x10000, 0x311000]
    # The browser must skip every sector reserved for device-specific data.
    for a, b in base.segments():
        assert b <= 0x9000 or a >= 0x10000
        assert b <= 0x310000 or a >= 0x311000
    assert base.tobinstr(start=0x311000, size=8192) == b"\xff" * 8192
    table["ota_0"].size -= 0x10000
    table_path.write_bytes(table.to_binary())
    invoke(*args, ok=False)
    table["ota_0"].size += 0x10000
    table_path.write_bytes(table.to_binary())
    Path("build/ota_data_initial.bin").write_bytes(bytes(8192))
    invoke(*args, ok=False)
    Path("build/codex-desk.bin").write_bytes(data[:-1] + bytes([data[-1] ^ 1]))
    invoke("prepare", ok=False)
    img.segments = [ELFSection(b".flash.appdesc", 0x42000020, descriptor + bytes(release.SLOT))]
    img.save("build/codex-desk.bin")
    invoke("prepare", ok=False)
    img.segments = [ELFSection(b".flash.appdesc", 0x42000020, descriptor.replace(b"codex-desk", b"other-desk"))]
    img.save("build/codex-desk.bin")
    invoke("prepare", ok=False)
    print("Release packaging tests passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        os.chdir(folder)
        try:
            test()
        finally:
            os.chdir(ROOT)

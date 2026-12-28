"""Assemble the Cardputer ADV installer from a release ZIP in a new directory.

Usage: python3 web-flasher/build_cardputer_site.py RELEASE_ZIP SITE_DIR
Verify the ZIP against its release checksum before running this script.
"""

import hashlib
import json
import shutil
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

import make_manifest
import stamp_modules

BOARD = "muse-m5stack-cardputer-adv"
NAME = "M5Stack Cardputer ADV"
APP = "muse-gadget.bin"
TABLE = "partition_table/partition-table.bin"
FLASH_FILES = {
    "0x0": "bootloader/bootloader.bin",
    "0x10000": TABLE,
    "0x1d000": "ota_data_initial.bin",
    "0x20000": APP,
}


def build(archive, site):
    source = Path(__file__).resolve().parent
    stamp = hashlib.sha256(archive.read_bytes()).hexdigest()[:16]
    site.mkdir()
    for path in [source / "index.html", *source.glob("*.js")]:
        shutil.copy2(path, site / path.name)
    shutil.copytree(source / "vendor/esp-web-tools", site / "vendor/esp-web-tools")
    (site / "boards.json").write_text(json.dumps([{"board": BOARD, "name": NAME}]) + "\n")
    (site / ".nojekyll").touch()

    with TemporaryDirectory() as directory, ZipFile(archive) as release:
        build_dir = Path(directory)
        checksums = dict(
            (name, digest) for digest, name in
            (line.split(maxsplit=1) for line in release.read("SHA256SUMS").decode().splitlines())
        )
        for name in FLASH_FILES.values():
            data = release.read(name)
            if hashlib.sha256(data).hexdigest() != checksums.get(name):
                raise ValueError(f"Release checksum mismatch for {name}")
            path = build_dir / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        args = {
            "app": {"file": APP},
            "partition-table": {"file": TABLE},
            "extra_esptool_args": {"chip": "esp32s3"},
            "flash_files": FLASH_FILES,
        }
        (build_dir / "flasher_args.json").write_text(json.dumps(args))
        sys.argv = [make_manifest.__file__, str(build_dir), str(site / "firmware" / BOARD), NAME]
        make_manifest.main()
    sys.argv = [stamp_modules.__file__, str(site), stamp]
    stamp_modules.main()
    (site / "build.json").write_text(json.dumps({"commit": stamp}) + "\n")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    build(Path(sys.argv[1]), Path(sys.argv[2]))

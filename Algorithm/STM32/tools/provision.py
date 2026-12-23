"""Offline per-vehicle key file generation and build header. No key on stdout or argv."""
import argparse
import os
from pathlib import Path
import re
import secrets


def create(path):
    fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    with os.fdopen(fd, "w", encoding="ascii") as f:
        f.write(secrets.token_hex(16) + "\n")


def header(dest, source=None):
    key = bytes(16)
    if source:
        value = source.read_bytes().strip()
        if not re.fullmatch(rb"[0-9A-Fa-f]{32}", value):
            raise SystemExit("Expected one 32-digit hexadecimal vehicle key")
        key = bytes.fromhex(value.decode("ascii"))
        if key == bytes(range(16)) or len(set(key)) == 1:
            raise SystemExit("Refusing test or constant key")
    content = ("#pragma once\n#include \"wire.hpp\"\nnamespace DriverBoard {\n"
               "constexpr bool hasVehicleKey=" + ("true" if source else "false") + ";\n"
               "constexpr Key vehicleKey{" + ",".join(map(str, key)) + "};\n}\n")
    if not dest.exists() or dest.read_bytes() != content.encode("ascii"):
        dest.write_bytes(content.encode("ascii"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--new", type=Path)
    group.add_argument("--header", type=Path)
    parser.add_argument("--from-file", type=Path)
    args = parser.parse_args()
    if args.new:
        create(args.new)
    else:
        header(args.header, args.from_file)

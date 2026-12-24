"""Verify the loadable image and write local SHA-256 records after both objcopies."""
from pathlib import Path
import hashlib
import sys

binary, hexfile = map(Path, sys.argv[1:3])
profile = sys.argv[3]
data = binary.read_bytes()
origin = 0x08000000
if len(data) < 8 or len(data)>512*1024 or int.from_bytes(data[:4], "little")!=0x20020000:
    raise SystemExit("Bad image bounds or initial stack pointer")
reset = int.from_bytes(data[4:8], "little")
if not (origin < reset < origin+len(data) and reset & 1):
    raise SystemExit("Bad reset vector")
image = bytearray(len(data))
base = 0
seen = set()
eof = False
for line in hexfile.read_text("ascii").splitlines():
    r = bytes.fromhex(line[1:])
    if eof or not line.startswith(":") or len(r)!=r[0]+5 or sum(r)%256:
        raise SystemExit("Malformed Intel HEX")
    kind, addr, payload = r[3], int.from_bytes(r[1:3],"big"), r[4:-1]
    if kind==0:
        pos=base+addr-origin
        end=pos+len(payload)
        if pos<0 or end>len(data) or seen.intersection(range(pos,end)):
            raise SystemExit("HEX address outside image or overlapping")
        seen.update(range(pos,end))
        image[pos:end]=payload
    elif kind==1:
        eof=True
    elif kind in (2,4):
        base=int.from_bytes(payload,"big") << (4 if kind==2 else 16)
    elif kind not in (3,5):
        raise SystemExit("Unknown record")
if not eof or image!=data or not set(range(8))<=seen:
    raise SystemExit("HEX/BIN mismatch")
records="".join(f"{hashlib.sha256(f.read_bytes()).hexdigest()}  {f.name}\n" for f in [binary,hexfile])
Path("SHA256SUMS").write_text(records,encoding="ascii")
print(f"PASS {profile} vectors and HEX/BIN ({len(data)} B)\n{records}")

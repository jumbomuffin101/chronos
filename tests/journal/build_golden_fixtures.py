"""Independently assemble CHRTXN01 from saved recorder evidence (not the C++ codec)."""
import hashlib
import pathlib
import struct
import sys

source, target = map(pathlib.Path, sys.argv[1:3])
target.mkdir(parents=True, exist_ok=True)
for index in range(1, 13):
    legacy = (source / f"{index}.legacy").read_bytes()
    state = (source / f"{index}.state").read_bytes()
    request = (source / f"{index}.request").read_bytes()
    assert legacy[:8] == b"CHROPR01" and request[:8] == b"CHRAUTH3"
    sequence, kind, outcome = struct.unpack_from(">QQQ", legacy, 8)
    assert sequence == index
    context = request[8:24]
    configuration = hashlib.sha256(request[24:64]).digest()
    initial = request[-96:-64]
    previous = request[72:104]
    resulting = hashlib.sha256(request).digest()
    total = 224 + len(legacy) + len(state) + len(request) + 32
    header = bytearray(224)
    header[:8] = b"CHRTXN01"
    struct.pack_into(">II", header, 8, 1, total)
    header[16:32], header[32:48] = context, bytes([2]) + bytes(15)
    header[48:80], header[80:112] = configuration, initial
    struct.pack_into(">QQQQ", header, 112, 1, sequence, kind, outcome)
    struct.pack_into(">IIII", header, 144, 1, len(legacy), len(state), len(request))
    header[160:192], header[192:224] = previous, resulting
    body = header + legacy + state + request
    digest = hashlib.sha256(body).digest()
    (target / f"{index:02}.bin").write_bytes(body + digest)
    print(index, kind, outcome, total, digest.hex())

import sys
import os
import struct
import hashlib

def _keystream(key: bytes, n: int) -> bytes:
    out = bytearray()
    ctr = 0
    while len(out) < n:
        out.extend(hashlib.sha256(key + struct.pack("<I", ctr)).digest())
        ctr += 1
    return bytes(out[:n])

def main():
    if len(sys.argv) != 3:
        print("Usage: embed_dll.py <input_dll> <output_header>")
        sys.exit(1)

    in_path, out_path = sys.argv[1], sys.argv[2]
    data = open(in_path, "rb").read()
    if len(data) < 64 or data[:2] != b"MZ":
        raise ValueError(f"Invalid DLL: {in_path}")

    key = os.urandom(32)
    enc = bytes(b ^ k for b, k in zip(data, _keystream(key, len(data))))

    digest = hashlib.sha256(data).digest()
    hmask = bytes(b ^ (0x5C ^ ((i * 0x6D + 0x2B) & 0xFF)) for i, b in enumerate(digest))

    with open(out_path, "w", encoding="utf-8") as f:
        f.write("#pragma once\n")
        f.write("#include <stddef.h>\n")
        f.write("#include <stdint.h>\n\n")
        f.write(f"static const size_t NEPTUNE_EMBEDDED_DLL_SIZE = {len(enc)}u;\n")
        f.write("static const unsigned char NEPTUNE_EMBEDDED_DLL_KEY[32] = {\n    "
                + ", ".join(f"0x{x:02X}" for x in key) + "\n};\n")
        f.write("static const unsigned char NEPTUNE_EMBEDDED_DLL[] = {\n")
        for off in range(0, len(enc), 16):
            chunk = enc[off:off + 16]
            f.write("    " + ", ".join(f"0x{x:02X}" for x in chunk) + ",\n")
        f.write("};\n")
        f.write("static const unsigned char NEPTUNE_EMBEDDED_DLL_HASH[32] = {\n    "
                + ", ".join(f"0x{x:02X}" for x in hmask) + "\n};\n")

    print(f"Embedded {len(data)} bytes from {os.path.basename(in_path)} -> {out_path}")

if __name__ == "__main__":
    main()

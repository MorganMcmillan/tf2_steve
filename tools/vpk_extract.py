"""Minimal VPK v1/v2 reader: vpk_extract.py <dir.vpk> <outdir> <substring> [...]
Extracts files whose path contains any given substring. Used to pull TF2's
own UI .res files so they can be copied into the mod and edited."""
import struct, sys, os

def read_cstr(f):
    b = bytearray()
    while True:
        c = f.read(1)
        if c == b"\0" or not c:
            return b.decode("utf-8", "replace")
        b += c

def main():
    path, out = sys.argv[1], sys.argv[2]
    pats = [p.lower() for p in sys.argv[3:]]
    base = path[:-len("_dir.vpk")]
    with open(path, "rb") as f:
        sig, ver = struct.unpack("<II", f.read(8))
        assert sig == 0x55AA1234
        tree_size = struct.unpack("<I", f.read(4))[0]
        hdr = 12 if ver == 1 else 28
        f.seek(hdr)
        entries = []
        while True:
            ext = read_cstr(f)
            if not ext: break
            while True:
                d = read_cstr(f)
                if not d: break
                while True:
                    n = read_cstr(f)
                    if not n: break
                    crc, pre, idx, off, ln = struct.unpack("<IHHII", f.read(16))
                    f.read(2)
                    pre_data = f.read(pre)
                    entries.append((("" if d == " " else d + "/") + n + "." + ext, idx, off, ln, pre_data))
        data_start = hdr + tree_size
        for name, idx, off, ln, pre in entries:
            if not any(p in name.lower() for p in pats): continue
            if idx == 0x7FFF:
                f.seek(data_start + off); body = f.read(ln)
            else:
                with open("%s_%03d.vpk" % (base, idx), "rb") as a:
                    a.seek(off); body = a.read(ln)
            dest = os.path.join(out, name)
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            open(dest, "wb").write(pre + body)
            print(name)
main()

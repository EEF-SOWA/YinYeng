#!/usr/bin/env python3
"""Compare two UI snapshots with a tolerance. No third-party deps.

Exit 0 = pass, 1 = visual difference over tolerance, 2 = cannot compare.
Reads 8-bit non-interlaced PNG (JUCE PNGImageFormat and screencapture output).
"""

import struct
import sys
import zlib


def read_png(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    idat = bytearray()
    header = None
    saw_iend = False
    pos = 8
    while pos + 8 <= len(data):
        length, ctype = struct.unpack(">I4s", data[pos:pos + 8])
        if pos + 12 + length > len(data):
            raise ValueError(f"{path}: truncated {ctype!r} chunk")
        body = data[pos + 8:pos + 8 + length]
        if ctype == b"IHDR":
            if length != 13:
                raise ValueError(f"{path}: invalid IHDR length {length}")
            header = struct.unpack(">IIBBBBB", body)
        elif ctype == b"IDAT":
            idat += body
        elif ctype == b"IEND":
            saw_iend = True
            break
        pos += 12 + length
    if not saw_iend:
        raise ValueError(f"{path}: missing IEND")
    if header is None:
        raise ValueError(f"{path}: missing IHDR")
    width, height, depth, color, _, _, interlace = header
    if depth != 8 or interlace != 0:
        raise ValueError(f"{path}: depth {depth} interlace {interlace} unsupported; "
                         "convert with: sips -s format png in.png --out out.png")
    channels = {0: 1, 2: 3, 4: 2, 6: 4}.get(color)
    if channels is None:
        raise ValueError(f"{path}: colour type {color} unsupported")

    try:
        raw = zlib.decompress(bytes(idat))
    except zlib.error as error:
        raise ValueError(f"{path}: corrupt IDAT stream ({error})") from error
    stride = width * channels
    expected_bytes = height * (1 + stride)
    if len(raw) != expected_bytes:
        raise ValueError(f"{path}: expected {expected_bytes} image bytes, got {len(raw)}")
    previous = bytearray(stride)
    rows = []
    pos = 0
    for _ in range(height):
        method = raw[pos]
        pos += 1
        line = bytearray(raw[pos:pos + stride])
        pos += stride
        if method == 1:
            for i in range(channels, stride):
                line[i] = (line[i] + line[i - channels]) & 255
        elif method == 2:
            for i in range(stride):
                line[i] = (line[i] + previous[i]) & 255
        elif method == 3:
            for i in range(stride):
                left = line[i - channels] if i >= channels else 0
                line[i] = (line[i] + ((left + previous[i]) >> 1)) & 255
        elif method == 4:
            for i in range(stride):
                a = line[i - channels] if i >= channels else 0
                b = previous[i]
                c = previous[i - channels] if i >= channels else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                if pa <= pb and pa <= pc:
                    pred = a
                elif pb <= pc:
                    pred = b
                else:
                    pred = c
                line[i] = (line[i] + pred) & 255
        elif method != 0:
            raise ValueError(f"{path}: bad row filter {method}")
        rows.append(bytes(line))
        previous = line
    return width, height, channels, b"".join(rows)


def to_rgba(image):
    width, height, channels, pixels = image
    out = bytearray(width * height * 4)
    for i in range(width * height):
        src = i * channels
        dst = i * 4
        if channels == 4:
            out[dst:dst + 4] = pixels[src:src + 4]
        elif channels == 3:
            out[dst:dst + 3] = pixels[src:src + 3]
            out[dst + 3] = 255
        elif channels == 1:
            grey = pixels[src]
            out[dst] = out[dst + 1] = out[dst + 2] = grey
            out[dst + 3] = 255
        else:
            grey, alpha = pixels[src], pixels[src + 1]
            out[dst] = out[dst + 1] = out[dst + 2] = grey
            out[dst + 3] = alpha
    return width, height, out


def write_png(path, width, height, rgba):
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        rows += rgba[y * width * 4:(y + 1) * width * 4]
    def chunk(ctype, body):
        return (struct.pack(">I", len(body)) + ctype + body
                + struct.pack(">I", zlib.crc32(ctype + body) & 0xFFFFFFFF))
    out = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(bytes(rows), 6))
           + chunk(b"IEND", b""))
    open(path, "wb").write(out)


def compare(base_path, current_path, max_delta, max_percent, diff_path=None):
    a = to_rgba(read_png(base_path))
    b = to_rgba(read_png(current_path))
    if a[:2] != b[:2]:
        raise ValueError(f"size mismatch: {a[0]}x{a[1]} vs {b[0]}x{b[1]}")
    width, height, pa = a
    _, _, pb = b
    total = width * height
    differing = 0
    worst = 0
    box = [width, height, -1, -1]
    diff = bytearray() if diff_path else None
    for y in range(height):
        for x in range(width):
            i = (y * width + x) * 4
            delta = max(abs(pa[i] - pb[i]), abs(pa[i + 1] - pb[i + 1]),
                        abs(pa[i + 2] - pb[i + 2]), abs(pa[i + 3] - pb[i + 3]))
            if delta > max_delta:
                differing += 1
                if x < box[0]:
                    box[0] = x
                if y < box[1]:
                    box[1] = y
                if x > box[2]:
                    box[2] = x
                if y > box[3]:
                    box[3] = y
            if delta > worst:
                worst = delta
            if diff is not None:
                if delta > max_delta:
                    diff += bytes((255, 0, 0, 255))
                else:
                    grey = (pa[i] * 299 + pa[i + 1] * 587 + pa[i + 2] * 114) // 1000
                    faded = 40 + grey // 3
                    diff += bytes((faded, faded, faded, 255))
    percent = 100.0 * differing / total if total else 0.0
    if diff is not None:
        write_png(diff_path, width, height, diff)
    return {
        "width": width, "height": height,
        "differing": differing, "total": total, "percent": percent,
        "worst_delta": worst, "box": box,
        "pass": percent <= max_percent,
    }


def selftest():
    width, height = 64, 32
    base = bytearray()
    for y in range(height):
        for x in range(width):
            base += bytes((x * 4 % 256, y * 8 % 256, (x + y) % 256, 255))
    import tempfile, os
    with tempfile.TemporaryDirectory() as directory:
        first = os.path.join(directory, "a.png")
        second = os.path.join(directory, "b.png")
        third = os.path.join(directory, "c.png")
        write_png(first, width, height, base)
        assert read_png(first)[:3] == (width, height, 4), "roundtrip header"
        assert compare(first, first, 3, 0.0)["differing"] == 0, "identical must pass"
        changed = bytearray(base)
        changed[(5 * width + 7) * 4] ^= 0xFF
        write_png(second, width, height, changed)
        edited = compare(first, second, 3, 0.0)
        assert not edited["pass"] and edited["differing"] == 1, "one pixel must fail"
        assert edited["box"] == [7, 5, 7, 5], f"bbox {edited['box']}"
        assert compare(first, second, 255, 0.0)["pass"], "max_delta 255 ignores all"
        diffed = compare(first, second, 3, 0.0, diff_path=third)
        assert not diffed["pass"], "diff run must report fail"
        assert os.path.exists(third), "diff image written"
        assert read_png(third)[:2] == (width, height), "diff image size"
        wider = bytearray(base) + bytes(width * 4)
        write_png(os.path.join(directory, "wide.png"), width, height + 1, wider)
        try:
            compare(first, os.path.join(directory, "wide.png"), 3, 0.0)
            raise AssertionError("size mismatch must raise")
        except ValueError as error:
            assert "size mismatch" in str(error), error
        truncated = os.path.join(directory, "truncated.png")
        open(truncated, "wb").write(open(first, "rb").read()[:-10])
        assert main(["golden_compare.py", first, truncated]) == 2, "truncated PNG exits 2"
        assert main(["golden_compare.py", "--help"]) == 0, "help exits 0"
        assert main(["golden_compare.py", "--unknown"]) == 2, "bare flag exits 2"
        assert main(["golden_compare.py", first, first, "--max_delta=5"]) == 2, "unknown --key=val exits 2"
    print("selftest OK")


def main(argv):
    if len(argv) == 2 and argv[1] == "--selftest":
        selftest()
        return 0
    if any(a in ("-h", "--help") for a in argv[1:]):
        print("usage: golden_compare.py <baseline.png> <current.png> "
              "[--max-delta=3] [--max-percent=0] [--diff=out.png]\n"
              "       golden_compare.py --selftest")
        return 0
    args = [a for a in argv[1:] if not a.startswith("-")]
    known_options = {"--max-delta", "--max-percent", "--diff"}
    options = {}
    for a in argv[1:]:
        if a.startswith("--"):
            if "=" not in a:
                print(f"ERROR option requires value: {a}", file=sys.stderr)
                return 2
            key, value = a.split("=", 1)
            if key not in known_options:
                print(f"ERROR unknown option: {key}", file=sys.stderr)
                return 2
            options[key] = value
        elif a.startswith("-"):
            print(f"ERROR unknown option: {a}", file=sys.stderr)
            return 2
    if len(args) != 2:
        print("usage: golden_compare.py <baseline.png> <current.png> "
              "[--max-delta=3] [--max-percent=0] [--diff=out.png]\n"
              "       golden_compare.py --selftest", file=sys.stderr)
        return 2
    max_delta = int(options.get("--max-delta", 3))
    max_percent = float(options.get("--max-percent", 0))
    try:
        result = compare(args[0], args[1], max_delta, max_percent,
                         options.get("--diff"))
    except (OSError, ValueError) as error:
        print(f"ERROR {error}", file=sys.stderr)
        return 2
    print(f"{'PASS' if result['pass'] else 'FAIL'} {args[1]} "
          f"{result['width']}x{result['height']} "
          f"differing={result['differing']}/{result['total']} "
          f"({result['percent']:.3f}%) worst_delta={result['worst_delta']} "
          f"box={result['box']} max_delta={max_delta} max_percent={max_percent}")
    return 0 if result["pass"] else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))

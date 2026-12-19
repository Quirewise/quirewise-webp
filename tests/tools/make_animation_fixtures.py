#!/usr/bin/env python3
"""Generate the self-made animated WebP fixtures used by the C tests.

OFFLINE DEVELOPMENT TOOL ONLY. The generated .webp and expected .rgba files
are committed to tests/data/webp/; building the library and running ctest do
not invoke this script and do not require libwebp or any other external tool.

The animation containers are produced by the independent libwebp tools
(cwebp + webpmux) from deterministic solid-colour RGBA frames, so the inputs
are not produced by Quirewise's own encoder. Expected composited canvases are
computed here directly from the WebP container specification (ANIM/ANMF
blend/dispose rules, exact integer rounding) and written as raw RGBA files.

Requirements when regenerating:
  - Python 3 (standard library only)
  - cwebp, webpmux and dwebp from libwebp on PATH

Usage:
  python tests/tools/make_animation_fixtures.py --out tests/data/webp
"""

import argparse
import os
import shutil
import struct
import subprocess
import sys
import zlib


def png_bytes(width, height, rgba):
    """Build a minimal 8-bit RGBA PNG from packed RGBA rows."""
    def chunk(tag, payload):
        body = tag + payload
        return (struct.pack(">I", len(payload)) + body +
                struct.pack(">I", zlib.crc32(body) & 0xffffffff))

    raw = b"".join(
        b"\x00" + bytes(rgba[y * width * 4:(y + 1) * width * 4])
        for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" +
            chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) +
            chunk(b"IEND", b""))


def solid(width, height, rgba):
    return list(rgba) * (width * height)


def blend_pixel(dst, src):
    """Spec alpha-blend with exact integer rounding (matches the library)."""
    sa = src[3]
    da = dst[3]
    alpha_numerator = sa * 255 + da * (255 - sa)
    if alpha_numerator == 0:
        return (0, 0, 0, 0)
    out = []
    for channel in range(3):
        numerator = src[channel] * sa * 255 + dst[channel] * da * (255 - sa)
        out.append((numerator + alpha_numerator // 2) // alpha_numerator)
    out.append((alpha_numerator + 127) // 255)
    return tuple(out)


def render_animation(canvas_w, canvas_h, background_argb, frames):
    """Reference compositor: returns one RGBA canvas per frame.

    frames: list of dicts with x, y, w, h, duration, blend (0=alpha,1=none),
    dispose (0=none,1=background), pixels (w*h*4 RGBA bytes).
    """
    bg = ((background_argb >> 16) & 0xff, (background_argb >> 8) & 0xff,
          background_argb & 0xff, (background_argb >> 24) & 0xff)
    canvas = [bg] * (canvas_w * canvas_h)
    out = []
    prev_dispose = 0
    prev_rect = None
    for index, frame in enumerate(frames):
        if index > 0 and prev_dispose == 1:
            px, py, pw, ph = prev_rect
            for y in range(py, py + ph):
                for x in range(px, px + pw):
                    canvas[y * canvas_w + x] = bg
        for y in range(frame["h"]):
            for x in range(frame["w"]):
                src = tuple(frame["pixels"][(y * frame["w"] + x) * 4:
                                            (y * frame["w"] + x) * 4 + 4])
                dst_index = (frame["y"] + y) * canvas_w + (frame["x"] + x)
                if frame["blend"] == 1:
                    canvas[dst_index] = src
                else:
                    canvas[dst_index] = blend_pixel(canvas[dst_index], src)
        out.append(bytes(v for pixel in canvas for v in pixel))
        prev_dispose = frame["dispose"]
        prev_rect = (frame["x"], frame["y"], frame["w"], frame["h"])
    return out


def run(tool, args):
    exe = shutil.which(tool)
    if not exe:
        raise SystemExit("%s not found on PATH; cannot regenerate fixtures" % tool)
    subprocess.run([exe] + args, check=True)


def make_sample(out_dir, name, canvas_w, canvas_h, background, loop, frames):
    work = os.path.join(out_dir, "_work_" + name)
    os.makedirs(work, exist_ok=True)
    frame_files = []
    for index, frame in enumerate(frames):
        png_path = os.path.join(work, "frame%d.png" % index)
        webp_path = os.path.join(work, "frame%d.webp" % index)
        with open(png_path, "wb") as handle:
            handle.write(png_bytes(frame["w"], frame["h"], frame["pixels"]))
        run("cwebp", ["-quiet", "-lossless", "-exact", png_path, "-o", webp_path])
        frame_files.append(webp_path)

    args = []
    for index, frame in enumerate(frames):
        blend_flag = "+b" if frame["blend"] == 0 else "-b"
        args += ["-frame", frame_files[index],
                 "+%d+%d+%d+%d%s" % (frame["duration"], frame["x"], frame["y"],
                                     frame["dispose"], blend_flag)]
    args += ["-loop", str(loop),
             "-bgcolor", "%d,%d,%d,%d" % (
                 (background >> 24) & 0xff, (background >> 16) & 0xff,
                 (background >> 8) & 0xff, background & 0xff),
             "-o", os.path.join(out_dir, name + ".webp")]
    run("webpmux", args)

    expected = render_animation(canvas_w, canvas_h, background, frames)
    expected_dir = os.path.join(out_dir, "expected")
    os.makedirs(expected_dir, exist_ok=True)
    for index, data in enumerate(expected):
        with open(os.path.join(expected_dir,
                               "%s.frame%d.rgba" % (name, index)), "wb") as handle:
            handle.write(data)
    print("generated %s.webp (%d frames, %dx%d)" %
          (name, len(frames), canvas_w, canvas_h))


def read_pam(path):
    """Read a color PAM (P7, RGB_ALPHA) written by dwebp -pam."""
    data = open(path, "rb").read()
    marker = b"ENDHDR\n"
    end = data.index(marker) + len(marker)
    header = data[:end].decode("ascii")
    fields = {}
    for line in header.splitlines():
        if " " in line:
            key, value = line.split(" ", 1)
            fields[key] = value
    width = int(fields["WIDTH"])
    height = int(fields["HEIGHT"])
    if int(fields["DEPTH"]) != 4 or int(fields["MAXVAL"]) != 255:
        raise SystemExit("unexpected PAM format from dwebp")
    return width, height, data[end:]


def make_vp8_alpha_sample(out_dir):
    """Lossy VP8 + ALPH animation; no-blend frames so libwebp dwebp output is
    the exact expected canvas (independent of Quirewise decoding)."""
    name = "anim_vp8_alpha"
    work = os.path.join(out_dir, "_work_" + name)
    os.makedirs(work, exist_ok=True)
    frames = [
        {"w": 2, "h": 2, "duration": 100,
         "pixels": [255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 0,
                    255, 255, 255, 255]},
        {"w": 2, "h": 2, "duration": 200,
         "pixels": [10, 20, 30, 0, 200, 100, 50, 255, 0, 128, 64, 64,
                    255, 255, 255, 128]},
    ]
    frame_files = []
    expected = []
    for index, frame in enumerate(frames):
        png_path = os.path.join(work, "frame%d.png" % index)
        webp_path = os.path.join(work, "frame%d.webp" % index)
        pam_path = os.path.join(work, "frame%d.pam" % index)
        with open(png_path, "wb") as handle:
            handle.write(png_bytes(frame["w"], frame["h"], frame["pixels"]))
        run("cwebp", ["-quiet", "-q", "100", "-alpha_q", "100", "-exact",
                      png_path, "-o", webp_path])
        run("dwebp", ["-quiet", webp_path, "-pam", "-o", pam_path])
        width, height, rgba = read_pam(pam_path)
        if (width, height) != (frame["w"], frame["h"]) or len(rgba) != width * height * 4:
            raise SystemExit("unexpected dwebp output for %s frame %d" % (name, index))
        expected.append(rgba)
        frame_files.append(webp_path)
    args = []
    for index, frame in enumerate(frames):
        args += ["-frame", frame_files[index],
                 "+%d+0+0+0-b" % frame["duration"]]
    args += ["-loop", "2", "-bgcolor", "0,0,0,0",
             "-o", os.path.join(out_dir, name + ".webp")]
    run("webpmux", args)
    expected_dir = os.path.join(out_dir, "expected")
    os.makedirs(expected_dir, exist_ok=True)
    for index, data in enumerate(expected):
        with open(os.path.join(expected_dir,
                               "%s.frame%d.rgba" % (name, index)), "wb") as handle:
            handle.write(data)
    print("generated %s.webp (2 VP8+ALPH frames, 2x2)" % name)


def make_metadata_sample(out_dir):
    """Extended still WebP with dummy ICC/EXIF/XMP chunks (presence tests)."""
    base = os.path.join(out_dir, "rgb_u1.webp")
    if not os.path.isfile(base):
        raise SystemExit("rgb_u1.webp must exist before generating still_metadata.webp")
    work = os.path.join(out_dir, "_work_metadata")
    os.makedirs(work, exist_ok=True)
    icc = os.path.join(work, "dummy.icc")
    exif = os.path.join(work, "dummy.exif")
    xmp = os.path.join(work, "dummy.xmp")
    with open(icc, "wb") as handle:
        handle.write(bytes(range(128)))
    with open(exif, "wb") as handle:
        handle.write(b"Exif\x00\x00" + bytes(range(32)))
    with open(xmp, "wb") as handle:
        handle.write(b'<x:xmpmeta xmlns:x="adobe:ns:meta/"></x:xmpmeta>')
    step1 = os.path.join(work, "step1.webp")
    step2 = os.path.join(work, "step2.webp")
    out = os.path.join(out_dir, "still_metadata.webp")
    run("webpmux", ["-set", "icc", icc, base, "-o", step1])
    run("webpmux", ["-set", "exif", exif, step1, "-o", step2])
    run("webpmux", ["-set", "xmp", xmp, step2, "-o", out])
    print("generated still_metadata.webp (VP8L + dummy ICC/EXIF/XMP)")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="tests/data/webp")
    args = parser.parse_args()
    out_dir = os.path.abspath(args.out)
    os.makedirs(out_dir, exist_ok=True)

    # Canvas 6x4, transparent background, loop 3. Frame rectangle 2x2 at even
    # offsets. Covers alpha-blend over opaque, blend over transparent, no-blend
    # overwrite, and dispose-to-background revealing the transparency.
    make_sample(out_dir, "anim_blend_dispose", 6, 4, 0x00000000, 3, [
        {"x": 0, "y": 0, "w": 2, "h": 2, "duration": 100, "blend": 0,
         "dispose": 0, "pixels": solid(2, 2, (255, 0, 0, 255))},
        {"x": 0, "y": 0, "w": 2, "h": 2, "duration": 200, "blend": 0,
         "dispose": 0, "pixels": solid(2, 2, (0, 0, 255, 128))},
        {"x": 4, "y": 2, "w": 2, "h": 2, "duration": 300, "blend": 1,
         "dispose": 1, "pixels": solid(2, 2, (0, 255, 0, 255))},
        {"x": 2, "y": 2, "w": 2, "h": 2, "duration": 400, "blend": 1,
         "dispose": 0, "pixels": solid(2, 2, (255, 0, 255, 255))},
    ])

    # Canvas 4x2, non-opaque non-zero background (ARGB 0x0A141E28), loop 2.
    # Covers background initialisation, alpha-blend over opaque, dispose of an
    # alpha-blended rectangle back to the background colour, and no-blend.
    make_sample(out_dir, "anim_background", 4, 2, 0x0A141E28, 2, [
        {"x": 0, "y": 0, "w": 2, "h": 2, "duration": 100, "blend": 0,
         "dispose": 0, "pixels": solid(2, 2, (255, 0, 0, 255))},
        {"x": 0, "y": 0, "w": 2, "h": 2, "duration": 200, "blend": 0,
         "dispose": 1, "pixels": solid(2, 2, (0, 255, 0, 128))},
        {"x": 2, "y": 0, "w": 2, "h": 2, "duration": 300, "blend": 1,
         "dispose": 0, "pixels": solid(2, 2, (0, 0, 255, 255))},
    ])

    make_vp8_alpha_sample(out_dir)
    make_metadata_sample(out_dir)

    work = [entry for entry in os.listdir(out_dir) if entry.startswith("_work_")]
    for entry in work:
        shutil.rmtree(os.path.join(out_dir, entry), ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())

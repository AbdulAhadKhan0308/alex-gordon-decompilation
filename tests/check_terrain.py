"""Integration check for the identified Windows release. No game process or display needed."""

import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from PIL import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_PROT_EXEC, UC_PROT_READ, UC_PROT_WRITE
from unicorn.x86_const import (
    UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDI, UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP,
)

ROOT = Path(__file__).resolve().parents[1]


def checked_bytes(path, digest):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"{path}: not the reference release; do not use its offsets")
    return data


def compare_counts(renderer, maps):
    java = Path(os.environ["JAVA_HOME"]) / "bin"
    reference = ROOT / "java-reference-reader"
    with tempfile.TemporaryDirectory() as classes:
        subprocess.run([java / "javac", "--release", "8", "-Xlint:-options", "-d", classes,
                        reference / "alexgordon/format/LevelReader.java", reference / "InspectLevels.java"], check=True)
        oracle = subprocess.check_output([java / "java", "-cp", classes, "InspectLevels", maps], text=True)
    native = subprocess.check_output([renderer, "inspect", maps], text=True)
    expected = sorted(s for s in oracle.splitlines() if ".map: " in s)
    assert len(expected) == 51 and sorted(native.splitlines()) == expected, "per-map counts differ"
    print("Matched Java: 51/51 map dimensions, definition/instance/layer/segment counts.")


def reference_pixels(exe, level, gray):
    # Replay three fixed, call-free arithmetic blocks of this exact build in emulated memory.
    # Only those byte ranges are copied. No PE loading, game launch, OS calls or live process.
    quad = (0x4079AB, 0x407A07)
    opacity = (0x4085DB, 0x408637)
    mask_copy = (0x58991F, 0x589950)
    cpu = Uc(UC_ARCH_X86, UC_MODE_32)
    for lo, hi in (quad, opacity, mask_copy):
        cpu.mem_map(lo & ~4095, 4096, UC_PROT_READ | UC_PROT_EXEC)
        cpu.mem_write(lo, exe[lo-0x400000:hi-0x400000])
    obj, proto, stack = 0x100000, 0x101000, 0x102000
    cpu.mem_map(obj, 0x10000, UC_PROT_READ | UC_PROT_WRITE)

    def run(block, budget):
        start, end = block
        cpu.emu_start(start, end, timeout=2_000_000, count=budget)
        assert cpu.reg_read(UC_X86_REG_EIP) == end, "original block did not complete"

    width, height = gray.size
    count = width * height
    assert (width, height) == (64, 48)
    color, mask = 0x103000, 0x107000
    for header, pixels in ((obj, color), (proto, mask)):
        cpu.mem_write(header+4, struct.pack("<III", width, height, pixels))
    cpu.mem_write(mask, gray.convert("RGBA").tobytes())
    cpu.reg_write(UC_X86_REG_ECX, obj)
    cpu.reg_write(UC_X86_REG_ESI, proto)
    run(mask_copy, 10*count+32)
    texture_alpha = bytes(cpu.mem_read(color+3, 4*count-3)[::4])

    base = 0x777
    size = struct.unpack_from("<I", level, base)[0]
    definition = level[base+6:base+size]
    assert definition.startswith(b"\x0c\x00\x09DATA\\DESIGN1\\TILES\\UP2.TGA\x00")
    channels = bytearray()
    for prop in range(18,22):
        key = struct.pack("<HB", prop, 6)
        assert definition.count(key) == 1
        channels.append(definition[definition.index(key)+3])
    expected = Image.new("L", (128,48))
    for i, start in enumerate((0x7A60, 0x7ABE)):
        size, index = struct.unpack_from("<IH", level, start)
        assert index == 7
        rec = level[start:start+size]
        # The fixture has a 30-byte static prefix followed by the layer string and seven floats.
        pos = rec.index(b"\x33\x00\x09tiles\0", 36) + 9
        fields = {}
        while pos < len(rec):
            prop, typ, value = struct.unpack_from("<HBf", rec, pos)
            assert typ == 8
            fields[prop] = value
            pos += 7
        cpu.mem_write(obj+12, struct.pack("<6f", *(fields[p] for p in range(39,45))))
        cpu.reg_write(UC_X86_REG_EBX, obj)
        cpu.reg_write(UC_X86_REG_ESP, stack)
        run(quad, 64)
        corners = struct.unpack("<8f", cpu.mem_read(stack+0x24, 32))
        left, top = -1408+i*64, -48
        assert corners == (left,top,left+64,top,left+64,top+48,left,top+48)
        cpu.mem_write(obj+0x2c, struct.pack("<I",proto))
        cpu.mem_write(proto+0x13b, bytes(channels))
        for j in range(4):
            cpu.mem_write(obj+0x35+4*j, rec[11+7*j:12+7*j])
        cpu.reg_write(UC_X86_REG_EDI,obj)
        run(opacity, 32)
        alpha = cpu.mem_read(obj+0x35, 13)[::4]
        assert list(alpha) == [253]*4, "nonuniform vertex opacity requires interpolation"
        # Normalized texture * vertex alpha on a transparent terrain-only target, not a backbuffer capture.
        plane = bytes((v*alpha[0]+127)//255 for v in texture_alpha)
        expected.paste(Image.frombytes("L", gray.size, plane), (int(corners[0])+1408,int(corners[1])+48))
    return expected


def main(game, build):
    renderer = build / "terrain.exe"
    maps = game / "data/maps"
    first = maps / "map1-1.map"
    exe = checked_bytes(game / "Game.exe", "10bd494db5d1272e60f063f937c98f688976abb59c94c8cc5eab0a3947b07749")
    level = checked_bytes(first, "0f9d91c0d3d61f2309aca9c9e198e59cb48a77226b87adfb397232d04008fdfa")
    compare_counts(renderer, maps)
    crop, full = build / "map1-1-adjacent.png", build / "map1-1-terrain.png"
    for out, args, sprites in ((crop, ["-1408","-48","128","48"], 1), (full, [], 20)):
        report = subprocess.check_output([renderer, "render", game / "data", first, out, *args], text=True)
        print(report.rstrip())
        assert report.startswith(f"2862 terrain instances; {sprites} visible sprite keys;")
    with Image.open(game / "data/design1/tiles/_up2.tga") as mask:
        expected = reference_pixels(exe, level, mask.convert("L"))
    with Image.open(crop) as pair, Image.open(full) as terrain:
        assert pair.size == (128,48) and terrain.size == (12864,1584)
        assert pair.getchannel("A").tobytes() == expected.tobytes(), "Windows reference alpha mismatch"
        assert pair.convert("RGBA").tobytes() == terrain.crop((4992,1200,5120,1248)).convert("RGBA").tobytes()
        # Instance 804 is an isolated, unmasked ground fill, not a sprite in the tiles folder.
        assert terrain.convert("RGBA").getpixel((160,1320))[3] == 253
        with Image.open(game / "data/design1/tiles/up2.jpg") as color:
            source = color.convert("RGB")
            for i, start in enumerate((0x7A60, 0x7ABE)):
                corners = [level[start+8+j*7:start+15+j*7] for j in range(4)]
                for x, y in ((32,24), (0,47), (63,24)):
                    u, v = (x+.5)/64, (y+.5)/48
                    weights = (1-max(u,v), max(u-v,0), min(u,v), max(v-u,0))
                    rgb = source.getpixel((x,y))
                    got = pair.getpixel((64*i+x,y))
                    for ch in range(3):
                        lit = sum(w*(rgb[ch]*c[ch]/255+c[4+ch]) for w,c in zip(weights,corners))
                        assert abs(got[ch]-min(255,round(lit))) <= 2, "unexpected tile color or UV orientation"
    h = expected.histogram()
    print(f"Both Windows quads aligned, 6144/6144 alpha values matched "
          f"({h[0]} clear, {sum(h[1:253])} feathered, {h[253]} at 253). Full-render crop identical.")


if __name__ == "__main__":
    if not __debug__ or len(sys.argv) != 3:
        sys.exit("Usage: python check_terrain.py GAME_DIR NATIVE_BUILD_DIR (without -O)")
    main(*(Path(arg).resolve() for arg in sys.argv[1:]))

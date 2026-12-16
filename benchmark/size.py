"""Footprint of ELF32 images linked with ci/baremetal/baremetal.lds."""

from pathlib import Path
from struct import unpack_from


def footprint(path: Path, symbols: str) -> dict[str, int]:
    """Use high water marks to include alignment and the Flash copy of .data."""
    image = path.read_bytes()
    if image[:6] != b"\x7fELF\x01\x01" or len(image) < 52:
        raise ValueError(f"Expected little-endian ELF32: {path}")
    offset, = unpack_from("<I", image, 28)
    stride, count = unpack_from("<HH", image, 42)
    if stride != 32 or offset + count * stride > len(image):
        raise ValueError("Invalid ELF program header table")
    flash_base, ram_base = 0x08000000, 0x20000000
    flash = ram = 0
    ram_segments = []
    for i in range(count):
        kind, pos, vma, lma, filesz, memsz = unpack_from("<6I", image, offset + i * stride)
        if kind != 1 or not memsz:  # PT_LOAD
            continue
        if filesz > memsz or pos + filesz > len(image):
            raise ValueError("Invalid ELF load segment")
        if filesz:
            if not flash_base <= lma < lma + filesz <= flash_base + 2048 * 1024:
                raise ValueError(f"Unexpected load address: {lma:#x}")
            flash = max(flash, lma + filesz - flash_base)
        if ram_base <= vma < vma + memsz <= ram_base + 512 * 1024:
            ram = max(ram, vma + memsz - ram_base)
            ram_segments.append((vma, vma + memsz))
        elif not flash_base <= vma < vma + memsz <= flash_base + 2048 * 1024:
            raise ValueError(f"Unexpected runtime address: {vma:#x}")
    if not flash:
        raise ValueError("No Flash image")
    # Only subtract storage actually retained by the linker, including for LTO/GC.
    heaps = [line.split() for line in symbols.splitlines() if line.endswith(" __heap")]
    if len(heaps) != 1 or len(heaps[0]) != 4:
        raise ValueError(f"Expected one sized __heap symbol in {path}")
    address, reserved = (int(field, 16) for field in heaps[0][:2])
    if not any(lo <= address < address + reserved <= hi for lo, hi in ram_segments):
        raise ValueError("__heap is outside the RAM load segments")
    return {"flash_bytes": flash, "static_ram_bytes": ram - reserved,
            "heap_reserved_bytes": reserved, "ram_bytes": ram}

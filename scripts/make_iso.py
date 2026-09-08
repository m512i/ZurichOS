#!/usr/bin/env python3
"""Build the ZurichOS bootable ISO (El Torito, no emulation).

Usage: make_iso.py <kernel.elf> <iso_boot.bin> <out.iso>

Produces a minimal ISO 9660 image whose layout is fixed and matched by
boot/iso_boot.asm (raw 2048-byte CD reads via LBA):

    LBA 16  primary volume descriptor
    LBA 17  El Torito boot record
    LBA 18  volume descriptor set terminator
    LBA 19  boot catalog
    LBA 20  boot image (iso_boot.bin, one 2048-byte block)
    LBA 25  kernel image (flat, "918 sectors" style), N blocks

The kernel is a higher-half ELF (linked at 0xC0000000, load base
0x00100000).  This script flattens its PT_LOAD segments into a single
memory image starting at 0x00100000 (BSS zero-filled), then patches
cfg_lba / cfg_sectors / cfg_entry into the boot image so the loader can
read it with int 13h.
"""

import struct
import sys

SECTOR_SIZE = 2048
KERNEL_BASE = 0x00100000
BOOT_CATALOG_LBA = 19
BOOT_IMAGE_LBA = 20
KERNEL_LBA = 25
L_PATH_LBA = 21
M_PATH_LBA = 22
ROOT_LBA = 23

MARKER = b'ZOSH\x01\x00\x00\x00'


def parse_elf(path):
    """Return (entry, [(offset, vaddr, paddr, filesz, memsz), ...])."""
    with open(path, 'rb') as f:
        data = f.read()

    if data[:4] != b'\x7fELF' or data[4] != 1 or data[5] != 1:
        raise SystemExit('make_iso.py: not an ELF32 file: %s' % path)

    e_entry = struct.unpack_from('<I', data, 24)[0]
    e_phoff = struct.unpack_from('<I', data, 28)[0]
    e_phentsize = struct.unpack_from('<H', data, 42)[0]
    e_phnum = struct.unpack_from('<H', data, 44)[0]

    segments = []
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, p_offset, p_vaddr, p_paddr = struct.unpack_from(
            '<IIII', data, off)
        p_filesz, p_memsz = struct.unpack_from('<II', data, off + 16)
        if p_type == 1:  # PT_LOAD
            segments.append((p_offset, p_vaddr, p_paddr, p_filesz, p_memsz))
    if not segments:
        raise SystemExit('make_iso.py: no loadable segments in %s' % path)

    return data, e_entry, segments


def flatten_kernel(path):
    """Build the flat 1 MiB-based kernel image (BSS zero-filled)."""
    elf, e_entry, segments = parse_elf(path)

    base = min(s[2] for s in segments)
    end = max(s[2] + s[4] for s in segments)
    if base != KERNEL_BASE:
        raise SystemExit(
            'make_iso.py: unexpected load base 0x%X (want 0x%X)'
            % (base, KERNEL_BASE))

    img = bytearray(end - base)
    for p_offset, _vaddr, p_paddr, p_filesz, _p_memsz in segments:
        dst = p_paddr - base
        img[dst:dst + p_filesz] = elf[p_offset:p_offset + p_filesz]

    entry_off = e_entry - base
    if entry_off < 0 or entry_off >= len(img):
        raise SystemExit('make_iso.py: entry outside image (0x%X)' % e_entry)

    nblocks = (len(img) + SECTOR_SIZE - 1) // SECTOR_SIZE
    img += b'\x00' * (nblocks * SECTOR_SIZE - len(img))
    return bytes(img), nblocks, entry_off


def patch_boot_image(boot, lba, sectors, entry):
    idx = boot.find(MARKER)
    if idx < 0:
        raise SystemExit('make_iso.py: "ZOSH" marker not found in boot image')
    pos = idx + len(MARKER)
    if pos + 12 > len(boot):
        raise SystemExit('make_iso.py: boot image too small for cfg fields')
    return (boot[:pos] + struct.pack('<I', lba)
            + struct.pack('<I', sectors)
            + struct.pack('<I', entry)
            + boot[pos + 12:])


def blksize(n):
    return (n + SECTOR_SIZE - 1) // SECTOR_SIZE


def pad_sector(data):
    if len(data) > SECTOR_SIZE:
        raise SystemExit('make_iso.py: sector overflow (%d bytes)' % len(data))
    return data + b'\x00' * (SECTOR_SIZE - len(data))


def bd_val(v):
    """ISO-9660 both-endian 32-bit value (LE dword + BE dword)."""
    return struct.pack('<I', v) + struct.pack('>I', v)


def dir_date(y=2024, mo=1, d=1, h=0, mi=0, s=0):
    tz = 0
    return bytes([y - 1900, mo, d, h, mi, s, tz])


def make_pvd(total_sectors, root_lba, root_len, path_table_size, l_path_lba,
             m_path_lba):
    pvd = bytearray(SECTOR_SIZE)
    pvd[0] = 1
    pvd[1:6] = b'CD001'
    pvd[6] = 1
    pvd[8:40] = b'ZURICHOS'.ljust(32)
    pvd[40:72] = b'ZURICHOS'.ljust(32)
    pvd[80:88] = bd_val(total_sectors)   # volume space size
    pvd[120:128] = bd_val(1)             # volume set size
    pvd[128:136] = bd_val(1)             # volume sequence number
    pvd[136:144] = bd_val(SECTOR_SIZE)   # logical block size
    pvd[144:152] = bd_val(path_table_size)
    pvd[152:156] = struct.pack('<I', l_path_lba)   # L-path table loc
    pvd[156:160] = struct.pack('<I', 0)            # optional L (unused)
    pvd[160:164] = struct.pack('<I', m_path_lba)   # M-path table loc
    pvd[164:168] = struct.pack('<I', 0)            # optional M (unused)
    pvd[168:206] = make_dir_record(38, root_lba, root_len, 0x02, 1, b'\x00')
    pvd[190:318] = b'ZURICHOS'.ljust(128)          # volume set identifier
    pvd[881] = 1                                   # file structure version
    return bytes(pvd)


def make_dir_record(length, extent, data_len, flags, seq, ident):
    """Build one ISO-9660 directory record; length is 37 + len(ident),
    padded up to an even number."""
    assert len(ident) >= 1
    r = bytearray(length)
    r[0] = length
    r[1] = 0                            # ext attr len
    r[2:10] = bd_val(extent)
    r[10:18] = bd_val(data_len)
    r[18:25] = dir_date()
    r[25] = flags
    r[26] = 0                           # file unit size
    r[27] = 0                           # interleave gap
    r[28:36] = bd_val(seq)
    r[36] = len(ident)
    r[37:37 + len(ident)] = ident
    return bytes(r)


def make_boot_catalog(boot_lba):
    cat = bytearray(SECTOR_SIZE)
    # Validation entry (32 bytes at offset 0).
    cat[0] = 0x01                       # header ID
    cat[1] = 0x00                       # platform ID: x86
    cat[4:28] = b'EL TORITO SPECIFICATION'.ljust(24)
    cat[30] = 0x55                      # key 1
    cat[31] = 0xAA                      # key 2
    cs = (-(sum(cat[0:28]) + cat[30] + cat[31])) & 0xFFFF
    cat[28:30] = struct.pack('<H', cs)  # checksum: entry sums to zero
    # Initial/default entry (32 bytes at offset 32).  SeaBIOS reads the
    # load segment, sector count and load RBA as native little-endian,
    # so the multibyte fields are stored little-endian here.
    cat[32] = 0x88                      # bootable
    cat[33] = 0x00                      # no emulation
    cat[34:36] = struct.pack('<H', 0)   # load segment (0 -> BIOS default 0x07C0)
    cat[38:40] = struct.pack('<H', 1)   # sector count: one 2048-byte block
    cat[40:44] = struct.pack('<I', boot_lba)  # load RBA (little-endian)
    return bytes(cat)


def make_root_dir(kernel_lba, kernel_len):
    d = bytearray()
    d += make_dir_record(38, ROOT_LBA, SECTOR_SIZE, 0x02, 1, b'\x00')
    d += make_dir_record(38, ROOT_LBA, SECTOR_SIZE, 0x02, 1, b'\x01')
    ident = b'ZURICHOS.ELF;1'
    d += make_dir_record(38 + len(ident), kernel_lba, kernel_len, 0x00, 1,
                         ident)
    if len(d) > SECTOR_SIZE:
        raise SystemExit('make_iso.py: root directory too large')
    return bytes(d + b'\x00' * (SECTOR_SIZE - len(d)))


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)

    kernel_path, boot_path, out_path = sys.argv[1:4]

    kernel_img, kernel_nblocks, entry_off = flatten_kernel(kernel_path)
    with open(boot_path, 'rb') as f:
        boot = f.read()
    if blksize(len(boot)) != 1:
        raise SystemExit('make_iso.py: boot image must fit one CD block')
    boot = pad_sector(patch_boot_image(boot, KERNEL_LBA, kernel_nblocks,
                                       entry_off))

    root_len = SECTOR_SIZE
    root_size = 1
    path_table_size = 10

    l_path = bytearray()
    l_path += b'\x01\x00' + struct.pack('<I', ROOT_LBA) \
        + struct.pack('<H', 1) + b'\x00' + b'\x00'
    m_path = b'\x01\x00' + struct.pack('>I', ROOT_LBA) \
        + struct.pack('>H', 1) + b'\x00\x00'

    total_sectors = KERNEL_LBA + kernel_nblocks

    iso = bytearray()

    # LBA 0-15: system area (zeros).
    iso += b'\x00' * (16 * SECTOR_SIZE)

    # LBA 16-18: volume descriptors.
    iso += make_pvd(total_sectors, ROOT_LBA, root_len, path_table_size,
                    L_PATH_LBA, M_PATH_LBA)
    br = bytearray(SECTOR_SIZE)
    br[0] = 0                           # boot record
    br[1:6] = b'CD001'
    br[6] = 1
    br[7:39] = b'EL TORITO SPECIFICATION'.ljust(32, b'\x00')
    br[71:75] = struct.pack('<I', BOOT_CATALOG_LBA)
    iso += bytes(br)
    term = bytearray(SECTOR_SIZE)
    term[0] = 255                      # set terminator
    term[1:6] = b'CD001'
    term[6] = 1
    iso += bytes(term)

    # LBA 19: boot catalog. LBA 20: boot image.
    iso += make_boot_catalog(BOOT_IMAGE_LBA)
    iso += boot

    # LBA 21: L-path table. LBA 22: M-path table. LBA 23: root directory.
    iso += pad_sector(l_path)
    iso += pad_sector(m_path)
    iso += make_root_dir(KERNEL_LBA, len(kernel_img))

    # Pad up to the fixed kernel LBA (LBA 24 is an unallocated gap).
    while len(iso) // SECTOR_SIZE < KERNEL_LBA:
        iso += b'\x00' * SECTOR_SIZE
    iso += kernel_img

    assert len(iso) == total_sectors * SECTOR_SIZE

    with open(out_path, 'wb') as f:
        f.write(iso)

    print('ISO verified:')
    print('  %d bytes (%d sectors), boot image LBA %d, kernel LBA %d (%d sectors)'
          % (len(iso), total_sectors, BOOT_IMAGE_LBA, KERNEL_LBA,
             kernel_nblocks))
    print('Wrote %s' % out_path)


if __name__ == '__main__':
    main()
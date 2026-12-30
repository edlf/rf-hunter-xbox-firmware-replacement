# SPDX-License-Identifier: GPL-3.0-only
"""Builds the firmware of the Retro Fighters Hunter Xbox dongle (BM-618F) from src/.

  python build.py                the firmware -> build/hunter113.bin
  python build.py --bootloader   our own bootloader and its installer (see docs/bootloader.md)

Needs Python 3 and the Arm GNU Toolchain 15.3.rel2 (see docs/building.md).

The image starts at 0x08001000, behind the bootloader, and is always as big as
the official one (26,728 bytes): what the firmware leaves over is filled with 0xFF.
ld/hunter.ld says where things go.
"""
import argparse, glob, hashlib, os, shutil, struct, subprocess, sys, zlib

ROOT = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(ROOT, 'build')
EXE = '.exe' if os.name == 'nt' else ''
TOOLCHAIN_VERSION = '15.3.1'   # what gcc -dumpversion says in 15.3.rel2

IMAGE_SIZE = 26728      # also in ld/hunter.ld
CRC_AT = 0x10           # where the firmware's checksum is, see bootloader/boot.h
BOOT_VERSION = 2        # of our own bootloader
BOOT_PAGE0 = '7202a75a2185bac443b56160023997241d35bb149438e0a8b07b5f47a5cca725'     # sha256 of its first 512 bytes, see bootloader/boot.h

CPU = ['-mcpu=cortex-m0', '-mthumb', '-mfloat-abi=soft']
CFLAGS = CPU + ['-std=c11', '-Wall', '-Wextra', '-Wcast-qual', '-Wwrite-strings', '-Werror', '-Iinclude',
                '-Oz', '-ffunction-sections', '-fdata-sections',
                '-fno-inline',       # the radio and USB timing was tested with these calls in place
                '-ffreestanding', '-fno-builtin', '-ffp-contract=off',
                '-fno-tree-loop-distribute-patterns',      # no memset/memcpy calls for loops
                '-fno-unwind-tables', '-fno-asynchronous-unwind-tables']
LDFLAGS = CPU + ['-nostdlib', '-Wl,--gc-sections', '-T', 'ld/hunter.ld']
LIBS = ['-lm', '-lgcc']      # sine and square root; float arithmetic and division

def find_toolchain(given):
    """The toolchain's root folder: --toolchain, ARM_GNU_TOOLCHAIN, a toolchain folder here or next to this one, then PATH."""
    gcc = os.path.join('bin', 'arm-none-eabi-gcc' + EXE)
    given = given or os.environ.get('ARM_GNU_TOOLCHAIN')
    if given:
        if os.path.isfile(os.path.join(given, gcc)):
            return os.path.abspath(given)
        sys.exit('no %s in %s' % (gcc, given))
    for place in ('toolchain', os.path.join('toolchain', '*'), os.path.join('..', 'toolchain', '*')):
        for folder in sorted(glob.glob(os.path.join(ROOT, place))):
            if os.path.isfile(os.path.join(folder, gcc)):
                return os.path.normpath(folder)
    found = shutil.which('arm-none-eabi-gcc')
    if found:
        return os.path.dirname(os.path.dirname(os.path.realpath(found)))
    sys.exit('Arm GNU Toolchain not found. Unpack it into the toolchain folder, or use --toolchain FOLDER (see docs/building.md).')

def tool(name):
    return os.path.join(GNU, 'bin', 'arm-none-eabi-' + name + EXE)

def run(cmd, cwd=ROOT):
    result = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if result.returncode:
        sys.exit('FAILED: %s\n%s%s' % (' '.join(cmd), result.stdout, result.stderr))
    return result.stdout

def add_checksum(img):
    """Name, size and CRC-32 for our own bootloader, in vectors that the processor doesn't have."""
    if img[CRC_AT:CRC_AT + 16] != bytes(16):
        sys.exit('the vectors for the checksum are in use')
    img = img[:CRC_AT] + b'HUNTCRC1' + struct.pack('<I', len(img)) + img[CRC_AT + 12:]
    return img[:CRC_AT + 12] + struct.pack('<I', zlib.crc32(img[:CRC_AT + 12] + img[CRC_AT + 16:])) + img[CRC_AT + 16:]

def build_bootloader():
    """build/bootloader.bin, build/bootloader-installer.bin, which contains it, and
    build/bootloader-test.bin, which only tests whether the chip allows it."""
    flags = [flag for flag in CFLAGS if flag not in ('-std=c11', '-fno-inline')] + ['-std=c23', '-fno-delete-null-pointer-checks', '-DBOOT_VERSION=%d' % BOOT_VERSION]
    def link(name, sources, extra=()):
        objs = []
        for src in sources:
            objs.append('build/%s-%s.o' % (name, os.path.basename(src)[:-2]))
            run([tool('gcc')] + flags + list(extra) + ['-c', src, '-o', objs[-1]])
        elf, out = 'build/%s.elf' % name, os.path.join(BUILD, name + '.bin')
        run([tool('gcc')] + CPU + ['-nostdlib', '-Wl,--gc-sections', '-T', 'bootloader/%s.ld' % ('boot' if name == 'bootloader' else 'install'), '-o', elf] + objs + ['-lgcc'])
        with open(elf[:-3] + 'lst', 'w') as file:
            file.write(run([tool('objdump'), '-d', '--no-show-raw-insn', elf]))
        run([tool('objcopy'), '-O', 'binary', '--gap-fill', '0xFF', elf, out])
        with open(out, 'rb') as file:
            data = file.read()
        print('wrote %s: %d bytes, sha256 %s' % (out, len(data), hashlib.sha256(data).hexdigest()))
        return data
    common = ['src/clock.c', 'bootloader/chip.c', 'src/flash.c', 'src/delay.c']
    boot = link('bootloader', ['bootloader/boot.c', 'bootloader/usb.c'] + common)
    if len(boot) != 0x1000:
        sys.exit('the bootloader has to be exactly 4096 bytes')
    if hashlib.sha256(boot[:512]).hexdigest() != BOOT_PAGE0:
        print('WARNING: page 0 of the bootloader has changed. A power cut while it is installed over an older one can brick the dongle.')
    link('bootloader-installer', ['bootloader/install.c'] + common)
    link('bootloader-test', ['bootloader/install.c'] + common, ['-DTEST_ONLY'])

def main():
    global GNU
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-o', dest='output', default=os.path.join(BUILD, 'hunter113.bin'), metavar='FILE', help='output (default: build/hunter113.bin)')
    ap.add_argument('--bootloader', action='store_true', help='build our own bootloader and its installer instead')
    ap.add_argument('--toolchain', metavar='FOLDER', help='where the Arm GNU Toolchain is')
    args = ap.parse_args()
    GNU = find_toolchain(args.toolchain)
    version = run([tool('gcc'), '-dumpversion']).strip()
    if version != TOOLCHAIN_VERSION:
        print('note: this is gcc %s. The firmware was tested with %s (Arm GNU Toolchain 15.3.rel2)' % (version, TOOLCHAIN_VERSION))
    if args.bootloader:
        os.makedirs(BUILD, exist_ok=True)
        build_bootloader()
        return
    os.makedirs(BUILD, exist_ok=True)
    objs = []
    for src in sorted(glob.glob(os.path.join(ROOT, 'src', '*.c'))):
        name = os.path.basename(src)[:-2]
        objs.append('build/%s.o' % name)
        run([tool('gcc')] + CFLAGS + ['-c', 'src/%s.c' % name, '-o', objs[-1]])
    elf, raw = 'build/hunter113.elf', os.path.join(BUILD, 'raw.bin')
    run([tool('gcc')] + LDFLAGS + ['-Wl,-Map,build/hunter113.map', '-o', elf] + objs + LIBS)
    with open(os.path.join(BUILD, 'hunter113.lst'), 'w') as file:
        file.write(run([tool('objdump'), '-d', '--no-show-raw-insn', elf]))
    run([tool('objcopy'), '-O', 'binary', elf, raw])
    with open(raw, 'rb') as file:
        code = file.read()
    os.remove(raw)
    if len(code) > IMAGE_SIZE:
        sys.exit('the image is %d bytes, more than the %d there is room for' % (len(code), IMAGE_SIZE))
    img = add_checksum(code.ljust(IMAGE_SIZE, b'\xFF'))
    ram = {line.split()[2]: int(line.split()[0], 16) for line in run([tool('nm'), elf]).splitlines() if line.split()[-1] in ('_bss_end', '_stack_top')}
    with open(args.output, 'wb') as file:
        file.write(img)
    print('flash: %d of %d bytes used, %d bytes of RAM left for the stack' % (len(code), IMAGE_SIZE, ram['_stack_top'] - ram['_bss_end']))
    print('wrote %s: %d bytes, sha256 %s' % (args.output, len(img), hashlib.sha256(img).hexdigest()))

if __name__ == '__main__':
    main()

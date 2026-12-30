# SPDX-License-Identifier: GPL-3.0-only
"""Backs up and flashes the Retro Fighters Hunter Xbox dongle (BM-618F) over USB.

  python flash.py                  back up, write build/hunter113.bin, check it
  python flash.py flash IMAGE      the same with another image
  python flash.py backup           only save what is in the dongle
  python flash.py restore FILE     write a backup back
  python flash.py calibration      put calibration.txt from calibrate.py on the dongle
  python flash.py calibration none remove the stick calibration from the dongle
  python flash.py mode pc          switch the dongle to PC mode (as Home + A does)
  python flash.py mode xbox        switch it back to Xbox mode
  python flash.py enter            only put the dongle in update mode
  python flash.py exit             leave update mode, change nothing
  python flash.py bootloader --test
                                   only find out whether the chip allows that. It
                                   clears 8 unused bits in the bootloader
  python flash.py bootloader       replace the bootloader with our own. Risky: read
                                   docs/bootloader.md first

  python flash.py --no-read flash IMAGE
                                   write like the official updater does: no backup
                                   and no check afterwards. For dongles whose
                                   bootloader cannot read (the tool says so).

Windows only. Needs Python 3 and nothing else.

How it works
  Update mode: the firmware reboots into its bootloader when it is asked for USB
  string 0xFF in "language" 0x6575. This firmware listens in every mode. The
  official one only listens in a PC mode, which is what holding Back + A on the
  controller is for. In Xbox mode Windows has no driver for the dongle, and some
  time after it was plugged in no request reaches it any more. Plugging it in
  again helps, and so does PC mode (here: Home + A).
  Mode: the same string with "language" 0x6D01 (PC) or 0x6D06 (Xbox).
  Stick calibration: the last 16 bytes of the flash. The bootloader only erases
  what it is told to, so an update does not touch it, and it can be written alone.
  Bootloader (USB 0918:0601): 64-byte HID packets, [command][sum of the rest]
  [62 bytes]. The answer repeats the command and the first two bytes of the body.
  The bootloader is the first 4 KB of the flash. Only the command "bootloader"
  replaces it. Our own one takes the same packets.

The way into update mode and the read command were worked out by the hunterfix
project: https://github.com/turai/rf-hunter-firmware-fix
"""
import argparse
import ctypes
import hashlib
import os
import struct
import sys
import time
import zlib

ROOT = os.path.dirname(os.path.abspath(__file__))
IMAGE = os.path.join(ROOT, 'build', 'hunter113.bin')
BACKUPS = os.path.join(ROOT, 'backups')
CALIBRATION = os.path.join(ROOT, 'calibration.txt')

FLASH = 0x08000000
FLASH_SIZE = 0x8000
APP = 0x1000            # the bootloader is everything below this
BOOTLOADER = os.path.join(ROOT, 'build', 'bootloader.bin')
INSTALLER = os.path.join(ROOT, 'build', 'bootloader-installer.bin')
TEST_PROGRAM = os.path.join(ROOT, 'build', 'bootloader-test.bin')
OFFICIAL_BOOTLOADER = 'b58f87a600985c48c1bb4126dffea0b86b8136075d0a74b18731fe6088660071'    # sha256
OFFICIAL_SPARE = [(0x040, 1), (0x200, 1), (0x554, 2), (0x78C, 0x10), (0x850, 1), (0xB3C, 0x10), (0xD8C, 2), (0xE54, 1)]     # bootloader/install.c
PAGE = 512
CHUNK = 60

BOOT = (0x0918, 0x0601)
# The dongle in original Xbox mode: this firmware (the ID of a real Controller S), and the official
# one. Other devices use these IDs too, so is_dongle has to look closer.
XBOX_MODES = [(0x045E, 0x0289), (0xFFFF, 0xFFFF)]
# The dongle's PC modes. An Xbox 360 pad mode exists too, but it has the same ID
# as a real Xbox 360 controller, so it is left out.
PC_MODES = [(0x2563, 0x0575), (0x2563, 0x0068), (0x2563, 0x0526)]       # the first: only the official firmware

# The Hunter PC dongle has some of the same IDs, and any request for string 0xFF puts it in its update
# mode. So the tool checks these strings of a device before it sends a command. Not the product string:
# reading that one makes the Xbox dongle look for another mode.
MAKER = [(1, 'Hunter Xbox open firmware')]              # this firmware, in every mode (include/usb.h)
XBOX_STRINGS = [(1, 'MIC'), (5, 'HID Interface')]       # the official firmware
PC_MODE_STRINGS = [(1, 'PC/PS3/Android GamePad')]       # the same in a PC mode. The PC dongle has "ShanWan" or "...Gamepad"
PC_DONGLE = [(0x045E, 0x028E), (0x2563, 0x0575), (0x057E, 0x2009), (0x045E, 0x0289), (0xFFFF, 0xFFFF), (0x20BC, 0x5500)]
PC_DONGLE_BOOT = [(0x2563, 0x0059), (0x2563, 0x1818)]   # its update mode
PC_DONGLE_VERSION = 'BM985'                             # how its string 6 begins

# The original Xbox (XID) descriptor. Other products share the bootloader's USB
# ID; one that has this in its firmware is an Xbox dongle.
XID_DESCRIPTORS = [bytes.fromhex('1042000101%s1406ffffffffffffffff' % kind) for kind in
                   ('01', '02')]     # the 'Duke' (official firmware), and the Controller S (this one)

# "Languages" of string 0xFF: the commands of this firmware (src/usb_requests.c)
UPDATE, MODE_PC, MODE_XBOX, CAL_READ, CAL_OFF = 0x6575, 0x6D01, 0x6D06, 0x6372, 0x636F

HOW = '''  1. Plug the dongle into this computer with a USB cable that carries data.
  2. Turn the controller on and wait until it is linked.
  3. Hold two buttons on the controller for about 5 seconds: Back + A if the official firmware
     is in the dongle, Home + A if it is this one.'''


NO_READ = '''Unplug the dongle, plug it in again, and run the same command again. If it never works,
you can write without a backup and without a check afterwards:
  python flash.py --no-read flash IMAGE'''


class Error(Exception):
    pass


# ------------------------------------------------------------------ bootloader

HELLO, READ, ERASE, WRITE, FINISH = 0xD0, 0xE0, 0xB0, 0xA0, 0xC0
OK = 0x5A


def packet(cmd, body):
    body = bytes(body).ljust(62, b'\0')
    return bytes([cmd, sum(body) & 0xFF]) + body


class Bootloader:
    """link.send(64 bytes) and link.recv() -> 64 bytes (or b'' after a timeout)."""

    def __init__(self, link):
        self.link = link
        self.start = APP        # where the bootloader will look for the firmware when it starts it
        self.own = 0            # the version, if it is our own bootloader

    def ask(self, cmd, body, echo=True):
        """echo=False checks no more than the official updater does: the sum."""
        sent = packet(cmd, body)
        self.link.send(sent)
        answer = self.link.recv()
        if not answer:
            raise Error('The dongle stopped answering.')
        if len(answer) != 64 or answer[1] != (answer[2] + answer[3] + answer[4]) & 0xFF or echo and (answer[0] != cmd or answer[2:4] != sent[2:4]):
            raise Error('The dongle sent an unexpected answer: %s' % answer[:8].hex(' '))
        return answer

    def hello(self):
        answer = self.ask(HELLO, b'\xAA\x55', echo=False)
        if answer[0] != HELLO:
            raise Error('The dongle sent an unexpected answer: %s' % answer[:8].hex(' '))
        self.own = answer[9] if answer[5:9] == b'OPEN' else 0
        return answer[4]

    def read(self, count, address, words):
        """The bootloader loses an answer if Windows asks the dongle something else at that moment,
        so this asks again. count comes back in the answer: an old one cannot pass for this one."""
        request = packet(READ, struct.pack('<H', count) + struct.pack('>II', address, words))
        for _ in range(5):
            self.link.send(request)
            while True:
                answer = self.link.recv()
                if not answer:
                    break
                if len(answer) == 64 and answer[0] == READ and answer[2:4] == request[2:4] and answer[1] == (answer[2] + answer[3] + answer[4]) & 0xFF:
                    return answer
        raise Error('The dongle stopped answering.')

    def read_all(self, label):
        out = bytearray()
        count = 0
        while len(out) < FLASH_SIZE:
            words = min(14, (FLASH_SIZE - len(out)) // 4)
            count += 1
            answer = self.read(count, FLASH + len(out), words)
            for i in range(words):
                out += answer[4 + 4 * i:8 + 4 * i][::-1]
            progress(label, len(out), FLASH_SIZE)
        return bytes(out)

    def erase(self, start, size, echo=True):
        """Erases the pages of this area. The next WRITE begins at start."""
        self.start = start
        if self.ask(ERASE, b'\xAA\x55' + struct.pack('<II', start, size), echo)[4] != OK:
            raise Error('The dongle could not erase its flash.')

    def write(self, start, data, size=None, echo=True):
        """data: whole pages. size: what the bootloader is told (the official updater does not round it up)."""
        assert start % PAGE == 0 and len(data) % PAGE == 0 and data and APP <= start and start + len(data) <= FLASH_SIZE
        self.erase(start, size or len(data), echo)
        number = 0
        for at in range(0, len(data), PAGE):
            page = data[at:at + PAGE]
            for i in range(0, PAGE, CHUNK):
                body = struct.pack('<H', number) + page[i:i + CHUNK].ljust(CHUNK, b'\xFF')
                if self.ask(WRITE, body, echo)[4] != OK:
                    raise Error('The dongle reported a write error at 0x%04X.' % (start + at))
                number += 1
            progress('Writing', at + PAGE, len(data))

    def write_calibration(self, scales, echo=True):
        end = CAL_MARK + bytes(scales) if scales != NO_CORRECTION else b''
        self.write(CAL_PAGE, b'\xFF' * (PAGE - 16) + end.ljust(16, b'\xFF'), echo=echo)
        self.erase(APP, 0, echo)        # erases nothing: see finish

    def finish(self):
        """Leaves update mode and starts the firmware. The bootloader starts what is at the address
        of the last ERASE, so that must not be the calibration."""
        try:
            if self.start != APP:
                self.erase(APP, 0)
            self.link.send(packet(FINISH, b'\xAA\x55'))
            self.link.recv()    # it may restart before it answers
        except (Error, OSError):
            pass


def progress(label, done, total):
    pct = 100 * done // total
    if sys.stdout.isatty():
        print('\r%-9s %3d%%' % (label, pct), end='\n' if done == total else '', flush=True)
    elif done == total:
        print('%-9s 100%%' % label)


# ---------------------------------------------------------------------- images

def for_xbox_dongle(data):
    return any(descriptor in data for descriptor in XID_DESCRIPTORS)


def own_bootloader(boot):
    """The version of our own bootloader (bootloader/boot.h), or 0 if it is another one."""
    if boot[0x10:0x18] != b'HUNTBOOT' or boot[-4:] != b'\x0D\x60\x0D\x60':
        return 0
    version = struct.unpack_from('<I', boot, APP - 8)[0]
    return 1 if version == 0xFFFFFFFF else version      # version 1 did not have it there


def known_bootloader(boot):
    old = bytearray(boot)
    for at, bit in OFFICIAL_SPARE:      # the installer clears these to see whether it may write
        old[at] |= bit
    return bool(own_bootloader(boot)) or hashlib.sha256(old).hexdigest() == OFFICIAL_BOOTLOADER


def damaged(app):
    """Does this firmware contain a checksum (build.py) that does not match? Our own bootloader does not start it then."""
    if app[0x10:0x18] != b'HUNTCRC1':
        return False
    size, crc = struct.unpack_from('<II', app, 0x18)
    return not 0x20 <= size <= len(app) or zlib.crc32(app[:0x1C] + app[0x20:size]) != crc


def vectors_ok(part, base):
    sp, reset = struct.unpack_from('<II', part)
    return 0x20000000 < sp <= 0x20002000 and reset & 1 == 1 and base <= reset < FLASH + FLASH_SIZE


def load(path):
    """Returns (bootloader or None, firmware in whole pages, its real size) of an image or a backup."""
    try:
        with open(path, 'rb') as file:
            data = file.read()
    except OSError as error:
        hint = '\nBuild it first: python build.py' if path == IMAGE else ''
        raise Error('Could not read %s: %s%s' % (path, error.strerror, hint))
    boot = None
    if len(data) == FLASH_SIZE:
        boot, data = data[:APP], data[APP:].rstrip(b'\xFF')
    if not 8 <= len(data) <= FLASH_SIZE - APP or not vectors_ok(data, FLASH + APP):
        raise Error('%s is not a firmware image or a backup of this dongle.' % path)
    if not for_xbox_dongle(data):
        raise Error('%s is not a firmware for the Xbox dongle.' % path)
    if damaged(data.ljust(FLASH_SIZE - APP, b'\xFF')):
        raise Error('%s is damaged: its checksum is wrong.' % path)
    return boot, data.ljust(-(-len(data) // PAGE) * PAGE, b'\xFF'), len(data)


# ---------------------------------------------------------- stick calibration
# 8 values in 1/128: left, right, up, down of the left stick, then of the right one

CAL_MARK = b'STICKCAL'      # the values follow it (src/stick_cal.c)
CAL_PAGE = FLASH_SIZE - PAGE
NO_CORRECTION = [128] * 8
MAX_SCALE = 192             # 1.5 times; a stick that needs more was not measured well


def valid(scales):
    return len(scales) == 8 and all(128 <= scale <= MAX_SCALE for scale in scales)


def load_calibration(path):
    """The 8 values in a file from save_calibration."""
    try:
        with open(path, encoding='utf-8') as file:
            lines = [line.strip() for line in file if line.strip() and not line.startswith('#')]
    except (OSError, UnicodeError) as error:
        raise Error('Could not read %s: %s. Measure first: python calibrate.py' % (path, getattr(error, 'strerror', None) or 'not a text file'))
    name, _, value = lines[0].partition('=') if len(lines) == 1 else ('', '', '')
    numbers = value.split(',')
    scales = [int(number) for number in numbers] if all(number.isascii() and number.isdecimal() for number in numbers) else []
    if name != 'STICK_SCALE' or not valid(scales):
        raise Error('%s is not a calibration from calibrate.py.' % path)
    return scales


def save_calibration(path, scales, how):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as file:
        file.write('# Stick calibration, %s %s. In 1/128: 128 = as received.\n'
                '# left, right, up, down of the left stick, then of the right stick\n'
                'STICK_SCALE=%s\n' % (how, time.strftime('%Y-%m-%d'), ','.join(map(str, scales))))


def describe(scales):
    names = [stick + ' ' + direction for stick in ('left stick', 'right stick') for direction in ('left', 'right', 'up', 'down')]
    return ', '.join('%s +%.0f %%' % (name, (scale - 128) * 100 / 128) for name, scale in zip(names, scales) if scale != 128) or 'none'


def ask_calibration(path, port, command):
    """Sends CAL_READ or CAL_OFF, and returns the calibration in use. None: no answer, so other firmware or none."""
    answer = get_string(path, port, 0xFF, command)
    return list(answer[2:]) if answer and answer[:2] == b'\x0A\x03' and valid(answer[2:]) else None


def stored_calibration(flash):
    """The one in the flash, or None."""
    scales = list(flash[-8:])
    return scales if flash[-16:-8] == CAL_MARK and valid(scales) else None


# --------------------------------------------------------------------- session

def marker():
    """This file exists while a write is not finished. It names the backup, if there is one."""
    return os.path.join(BACKUPS, 'write-not-finished.txt')


def unfinished():
    try:
        with open(marker(), encoding='utf-8') as file:
            return file.read().strip()
    except FileNotFoundError:
        return None


def save(path, data):
    os.makedirs(BACKUPS, exist_ok=True)
    with open(path, 'wb') as file:
        file.write(data)
        file.flush()
        os.fsync(file.fileno())


def back_up(flash):
    path = os.path.join(BACKUPS, 'hunter-%s.bin' % hashlib.sha256(flash).hexdigest()[:16])
    if not os.path.exists(path):
        save(path, flash)
    with open(path, 'rb') as file:
        if file.read() != flash:
            raise Error('This backup file is damaged. Move it away and try again: ' + path)
    print('Backup:   ' + path)
    return path


def read_twice(bootloader):
    try:
        flash = bootloader.read_all('Reading')
    except Error as error:
        raise Error('%s It could not be read, and nothing was changed.\n%s' % (error, NO_READ))
    if bootloader.read_all('Checking') != flash:
        raise Error('Two reads gave different data. Nothing was changed. Replug the dongle and try again.')
    if not vectors_ok(flash, FLASH):
        raise Error('The bootloader that was read does not look valid. Nothing was changed.')
    return flash


def confirm(yes, what='new firmware'):
    print('\nDo not unplug the dongle while it writes.')
    if yes or input('Write the %s now? [y/N] ' % what).strip().lower() in ('y', 'yes'):
        return True
    print('Nothing was changed.')
    return False


def write(backup, action):
    """Runs action, which writes, and says what to do if it fails. backup: a path, or '' for none."""
    save(marker(), backup.encode('utf-8'))
    try:
        action()
    except (Error, OSError, KeyboardInterrupt) as error:
        raise Error('%s\n\nThe write did not finish. The bootloader was not touched, so this can be repaired:\n'
                    '  1. Unplug the dongle and plug it in again. It should start in update mode.\n'
                    '  2. Run the same command again, or %s' % (str(error) or 'Interrupted.',
                    'go back to the backup:\n     python flash.py restore "%s"' % backup if backup else
                    'use the official updater.'))
    clear_marker()


def work(bootloader, image, yes):
    """image: what load() returned, or None to only back up. Returns True if it wrote."""
    flash = read_twice(bootloader)
    backup = unfinished()
    if backup is not None:
        print('The last write was not finished. The backup from before it: ' + (backup or 'none'))
        if image is None:
            raise Error('The dongle holds incomplete firmware, so there is nothing to back up.')
    else:
        if not for_xbox_dongle(flash[APP:]) and not own_bootloader(flash[:APP]):
            raise Error('This does not look like a Hunter Xbox dongle. Nothing was changed.')
        backup = back_up(flash)
    if backup is not None and unfinished() is None and damaged(flash[APP:]):
        if image is None:
            raise Error('The firmware in the dongle is damaged: its checksum is wrong. Write it again: python flash.py')
        print('The firmware in the dongle is damaged: its checksum is wrong.')
    if image is None:
        return False
    boot, app, _ = image
    if boot is not None and boot != flash[:APP] and not (known_bootloader(boot) and known_bootloader(flash[:APP])):
        raise Error('That backup has another bootloader, so it is from another device. Nothing was changed.')
    scales = stored_calibration(flash)
    add = None
    if scales:
        print('Stick calibration, stays in the dongle: ' + describe(scales))
    elif os.path.exists(CALIBRATION) and boot is None:
        add = load_calibration(CALIBRATION)
        print('Stick calibration, from calibration.txt: ' + describe(add))
    new = flash[APP:APP + len(app)] != app
    if not new and not add:
        print('The dongle already contains exactly this firmware.')
        clear_marker()
        return False
    if not confirm(yes):
        return False

    def action():
        if new:
            bootloader.write(APP, app)
        if add:
            bootloader.write_calibration(add)
        now = bootloader.read_all('Checking')
        if now[:APP] != flash[:APP] or now[APP:APP + len(app)] != app or add and stored_calibration(now) != add:
            raise Error('The dongle does not contain what was written.')

    write(backup, action)
    print('Done: written and checked.')
    return True


def work_no_read(bootloader, image, yes):
    """The same steps as the official updater."""
    _, app, size = image
    print('\nWithout reading, there is no backup of what is in the dongle now, the tool cannot check\n'
          'that this is a Hunter Xbox dongle, and it cannot compare the result with the image.')
    if not confirm(yes):
        return False
    write(unfinished() or '', lambda: bootloader.write(APP, app, size, echo=False))
    print('Done: the dongle accepted every packet.')
    return True


def work_calibration(bootloader, scales, yes, reads):
    """Writes only the calibration. The firmware stays as it is."""
    if reads:
        flash = read_twice(bootloader)
        if not for_xbox_dongle(flash[APP:]):
            raise Error('This does not look like a Hunter Xbox dongle. Nothing was changed.')
        if (stored_calibration(flash) or NO_CORRECTION) == scales:
            print('The dongle already has this calibration.')
            return False
        back_up(flash)
    if not confirm(yes, 'stick calibration'):
        return False
    try:
        bootloader.write_calibration(scales, echo=reads)
        if reads:
            now = bootloader.read_all('Checking')
            if now[:CAL_PAGE] != flash[:CAL_PAGE] or (stored_calibration(now) or NO_CORRECTION) != scales:
                raise Error('The dongle does not contain what was written.')
    except (Error, OSError, KeyboardInterrupt) as error:
        raise Error('%s\n\nThe calibration was not written completely. The firmware is not affected.\n'
                    'Unplug the dongle, plug it in again, and run the same command again.' % (str(error) or 'Interrupted.'))
    print('Done.')
    return True


def load_bootloader():
    """Returns (bootloader, its installer in whole pages)."""
    try:
        with open(BOOTLOADER, 'rb') as file:
            new = file.read()
        with open(INSTALLER, 'rb') as file:
            installer = file.read()
    except OSError as error:
        raise Error('Could not read %s: %s\nBuild it first: python build.py --bootloader' % (error.filename, error.strerror))
    if len(new) != APP or not own_bootloader(new) or not vectors_ok(new, FLASH) or new not in installer or not vectors_ok(installer, FLASH + APP):
        raise Error('The bootloader in the build folder is damaged. Build it again: python build.py --bootloader')
    return new, installer.ljust(-(-len(installer) // PAGE) * PAGE, b'\xFF')


def work_installer(bootloader, new, installer, yes):
    """Writes the installer in the place of the firmware. Returns False if there is nothing to replace."""
    flash = read_twice(bootloader)
    old = flash[:APP]
    backup = unfinished()
    if old == new:
        print('The dongle already has this bootloader.')
        return False
    if not known_bootloader(old):
        raise Error('The dongle has a bootloader that this tool does not know. Nothing was changed.')
    if backup is None:
        if not for_xbox_dongle(flash[APP:]):
            raise Error('This does not look like a Hunter Xbox dongle. Nothing was changed.')
        backup = back_up(flash)
    if old[:PAGE] == new[:PAGE]:
        print('\nThis replaces our own bootloader, version %d, with version %d. A power cut does no harm: the page that\n'
              'has to be there stays. But if something is wrong with the new one, the dongle may not take another\n'
              'update, and only an ST-Link can repair it (docs/bootloader.md).' % (own_bootloader(old), own_bootloader(new)))
    else:
        print('\nThis replaces the bootloader. If the power fails during a fraction of a second, or if something\n'
              'is wrong with the new one, the dongle does not start any more, and only an ST-Link can repair\n'
              'it (docs/bootloader.md).')
    if not confirm(yes, 'new bootloader'):
        return False
    save(marker(), backup.encode('utf-8'))      # stays until the firmware is back
    bootloader.write(APP, installer)
    now = bootloader.read_all('Checking')
    if now[:APP] != old or now[APP:APP + len(installer)] != installer:
        raise Error('The dongle does not contain what was written. The bootloader was not touched.\n'
                    'Go back to the firmware: python flash.py')
    print('Replacing the bootloader. Do not unplug the dongle...')
    bootloader.finish()                                  # starts the installer
    return True


def show_registers(bootloader):
    """Only reads: the flash controller, and the part of the info page that is in use."""
    def words(at, count):
        out = []
        while len(out) < count:
            part = min(14, count - len(out))
            answer = bootloader.read(len(out) + 1, at + 4 * len(out), part)
            out += [answer[4 + 4 * i:8 + 4 * i].hex() for i in range(part)]
        return out
    for name, at, count in (('Flash controller', 0x4000B000, 14), ('Erase gate', 0x40000300, 1), ('Info page', 0x1FFFF400, 128)):
        values = words(at, count)
        while len(values) > 1 and values[-1] == values[-2]:
            values.pop()             # the rest is the same
        print('%s 0x%08X: %s%s' % (name, at, ' '.join(values), ' ...' if len(values) < count else ''))


def test_bootloader(yes):
    """Runs a program on the dongle that clears one unused bit in each page of the official bootloader."""
    try:
        with open(TEST_PROGRAM, 'rb') as file:
            program = file.read()
    except OSError as error:
        raise Error('Could not read %s: %s\nBuild it first: python build.py --bootloader' % (error.filename, error.strerror))
    if not vectors_ok(program, FLASH + APP):
        raise Error('The test program is damaged. Build it again: python build.py --bootloader')
    program = program.ljust(-(-len(program) // PAGE) * PAGE, b'\xFF')
    if unfinished() is not None:
        raise Error('The last write was not finished. Flash or restore the dongle first.')
    link = connect()
    try:
        bootloader = Bootloader(link)
        bootloader.hello()
        done = False
        try:
            flash = read_twice(bootloader)
            if own_bootloader(flash[:APP]):
                raise Error('Our own bootloader is in the dongle already, so the chip allows it.')
            if not known_bootloader(flash[:APP]) or not for_xbox_dongle(flash[APP:]):
                raise Error('This does not look like a Hunter Xbox dongle with its official bootloader. Nothing was changed.')
            backup = back_up(flash)
            show_registers(bootloader)
            print('\nThe test clears 8 bits in the bootloader that are never used. It erases nothing there.')
            if not confirm(yes, 'test program'):
                return
            save(marker(), backup.encode('utf-8'))      # stays until the firmware is back
            bootloader.write(APP, program)
            now = bootloader.read_all('Checking')
            if now[:APP] != flash[:APP] or now[APP:APP + len(program)] != program:
                raise Error('The dongle does not contain what was written. Go back: python flash.py restore "%s"' % backup)
            done = True
        finally:
            if done or unfinished() is None:
                bootloader.finish()                              # starts the test program, or the firmware
    finally:
        link.close()
    time.sleep(3)
    if not wait_for([BOOT], 15):
        raise Error('The dongle does not come back. Unplug it, plug it in again, and run:\n'
                    'python flash.py restore "%s"' % backup)
    image = load(backup)
    link = connect()
    try:
        def action(bootloader):
            boot = bootloader.read_all('Reading')[:APP]
            cleared = [not boot[at] & bit for at, bit in OFFICIAL_SPARE]
            before = [not flash[at] & bit for at, bit in OFFICIAL_SPARE]
            if not known_bootloader(boot):
                print('WARNING: other bits of the bootloader changed too. Do not unplug the dongle.')
                save(os.path.join(BACKUPS, 'bootloader-after-test.bin'), boot)
            if any(before):
                print('Some of the bits were cleared already, by an earlier test.')
            print('Pages of the bootloader that the chip lets us write: %s' % (' '.join(str(i) for i in range(8) if cleared[i]) or 'none'))
            print('RESULT: ' + ('the bootloader can be written.' if all(cleared) else 'the bootloader can NOT be replaced.'))
            return work(bootloader, image, True)
        session(link, action, reads=True)
    finally:
        link.close()


def replace_bootloader(image, yes):
    new, installer = load_bootloader()
    link = connect()
    try:
        bootloader = Bootloader(link)
        bootloader.hello()
        print('The dongle is in update mode.')
        started_it = work_installer(bootloader, new, installer, yes)
        if not started_it and unfinished() is None:
            bootloader.finish()
            return
    finally:
        link.close()
    if started_it:
        time.sleep(3)
        if not wait_for([BOOT], 15):
            raise Error('The dongle does not come back. Unplug it and plug it in again. If it then is in update mode\n'
                        '(USB 0918:0601), run: python flash.py. If not, see docs/bootloader.md.')
    link = connect()
    try:
        bootloader = Bootloader(link)
        bootloader.hello()
        if not bootloader.own:
            raise Error('The bootloader was not replaced: the chip does not allow it, or the installer did not run.\n'
                        'The old one is still there and works. Put the firmware back: python flash.py')
        print('Our own bootloader is running (version %d). Now the firmware goes back.' % bootloader.own)

        def action(bootloader):
            if bootloader.read_all('Checking')[:APP] != new:
                raise Error('The bootloader in the dongle is not exactly the one that was built. Do not unplug the\n'
                            'dongle, and run this again: python flash.py bootloader')
            return work(bootloader, image, True)

        session(link, action, reads=True)
    finally:
        link.close()


def clear_marker():
    if os.path.exists(marker()):
        os.remove(marker())


def session(link, action, reads, calibration=None):
    """Runs action in update mode, then starts the firmware, unless it may be incomplete.
    calibration: the one that is written, if that is all this does."""
    bootloader = Bootloader(link)
    try:
        version = bootloader.hello()
    except Error as error:
        raise Error('%s Unplug it, plug it in again, and run the same command again.' % error)
    print('The dongle is in update mode (bootloader answered 0x%02X).' % version)
    wrote = stuck = False
    try:
        if reads and version == OK:     # seen once instead of the version, and the first READ hung
            raise Error('The bootloader is confused. Nothing was changed.\n' + NO_READ)
        wrote = action(bootloader)
    finally:
        if unfinished() is not None:
            print('The dongle stays in update mode.')
        else:
            bootloader.finish()
            if left_update_mode():
                print('The dongle left update mode.')
            else:
                stuck = True
                print('The dongle is still in update mode.')
    if stuck:
        raise Error('Unplug the dongle, plug it in again, and run: python flash.py exit\n'
                    'If it still stays in update mode, its firmware may be damaged. Write it again: python flash.py')
    if wrote:
        seen = started()
        if not seen:
            raise Error('The firmware was written, but the dongle does not show up as a USB device.\n'
                        'Unplug it and plug it in again. If that does not help, see "The risk" in docs/flashing.md.')
        print('The %sfirmware is running (USB %04X:%04X).' % (('' if calibration else 'new ',) + seen))
        check_calibration(calibration)


def check_calibration(wanted):
    """Asks the firmware for its calibration. wanted: None if any is right."""
    found = dongles()
    scales = ask_calibration(*found[0][:2], CAL_READ) if len(found) == 1 else None
    if scales is None:
        if wanted:
            raise Error('The firmware in the dongle did not say that it uses the calibration. It may be too old.\n'
                        'Write this firmware: python flash.py')
        return
    if wanted and scales != wanted:
        raise Error('The firmware does not use the calibration that was written. Try again.')
    print('Its stick calibration: ' + describe(scales))
    if scales == NO_CORRECTION and not wanted and os.path.exists(CALIBRATION):
        print('To put calibration.txt on it: python flash.py calibration')


# ----------------------------------------------------------------- Windows USB

if os.name == 'nt':
    from ctypes import wintypes

    VOID_P = ctypes.c_void_p

    class GUID(ctypes.Structure):
        _fields_ = [('data1', wintypes.DWORD), ('data2', wintypes.WORD), ('data3', wintypes.WORD), ('data4', ctypes.c_ubyte * 8)]

    class InterfaceData(ctypes.Structure):
        _fields_ = [('cbSize', wintypes.DWORD), ('guid', GUID), ('flags', wintypes.DWORD), ('reserved', ctypes.c_size_t)]

    class Attributes(ctypes.Structure):
        _fields_ = [('size', wintypes.ULONG), ('vid', wintypes.USHORT), ('pid', wintypes.USHORT), ('version', wintypes.USHORT)]

    class Overlapped(ctypes.Structure):
        _fields_ = [('internal', ctypes.c_size_t), ('high', ctypes.c_size_t), ('offset', wintypes.DWORD),
                    ('offset_high', wintypes.DWORD), ('event', wintypes.HANDLE)]

    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    setupapi = ctypes.WinDLL('setupapi', use_last_error=True)
    hid = ctypes.WinDLL('hid', use_last_error=True)
    setupapi.SetupDiGetClassDevsW.restype = VOID_P
    setupapi.SetupDiGetClassDevsW.argtypes = [VOID_P, wintypes.LPCWSTR, wintypes.HWND, wintypes.DWORD]
    setupapi.SetupDiEnumDeviceInterfaces.argtypes = [VOID_P, VOID_P, VOID_P, wintypes.DWORD, VOID_P]
    setupapi.SetupDiGetDeviceInterfaceDetailW.argtypes = [VOID_P, VOID_P, VOID_P, wintypes.DWORD, VOID_P, VOID_P]
    setupapi.SetupDiDestroyDeviceInfoList.argtypes = [VOID_P]
    hid.HidD_GetAttributes.argtypes = [VOID_P, VOID_P]
    k32.CreateFileW.restype = VOID_P
    k32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, VOID_P, wintypes.DWORD, wintypes.DWORD, VOID_P]
    k32.CreateEventW.restype = VOID_P
    k32.CreateEventW.argtypes = [VOID_P, wintypes.BOOL, wintypes.BOOL, wintypes.LPCWSTR]
    k32.CloseHandle.argtypes = [VOID_P]
    k32.CancelIo.argtypes = [VOID_P]
    k32.ReadFile.argtypes = k32.WriteFile.argtypes = [VOID_P, VOID_P, wintypes.DWORD, VOID_P, VOID_P]
    k32.DeviceIoControl.argtypes = [VOID_P, wintypes.DWORD, VOID_P, wintypes.DWORD, VOID_P, wintypes.DWORD, VOID_P, VOID_P]
    k32.WaitForSingleObject.argtypes = [VOID_P, wintypes.DWORD]
    k32.GetOverlappedResult.argtypes = [VOID_P, VOID_P, VOID_P, wintypes.BOOL]

    HID_GUID = GUID(0x4D1E55B2, 0xF16F, 0x11CF, (ctypes.c_ubyte * 8)(0x88, 0xCB, 0, 0x11, 0x11, 0, 0, 0x30))
    HUB_GUID = GUID(0xF18A0E88, 0xC30C, 0x11D0, (ctypes.c_ubyte * 8)(0x88, 0x15, 0, 0xA0, 0xC9, 0x06, 0xBE, 0xD8))
    GENERIC_READ, GENERIC_WRITE, OVERLAPPED_FLAG, IO_PENDING = 0x80000000, 0x40000000, 0x40000000, 997
    HUB_INFO, PORT_INFO, PORT_DESCRIPTOR = 0x220408, 0x220448, 0x220410     # hub driver IOCTLs


def win_error(what):
    return OSError('%s (Windows error %d)' % (what, ctypes.get_last_error()))


def interfaces(guid):
    """The device paths of an interface class."""
    out = []
    info = setupapi.SetupDiGetClassDevsW(ctypes.byref(guid), None, None, 0x12)   # present, interface class
    try:
        while True:
            interface = InterfaceData(ctypes.sizeof(InterfaceData))
            if not setupapi.SetupDiEnumDeviceInterfaces(info, None, ctypes.byref(guid), len(out), ctypes.byref(interface)):
                return [path for path in out if path]
            need = wintypes.DWORD()
            setupapi.SetupDiGetDeviceInterfaceDetailW(info, ctypes.byref(interface), None, 0, ctypes.byref(need), None)
            buf = ctypes.create_string_buffer(max(need.value, 8))
            ctypes.cast(buf, ctypes.POINTER(wintypes.DWORD))[0] = 8 if ctypes.sizeof(VOID_P) == 8 else 6
            ok = setupapi.SetupDiGetDeviceInterfaceDetailW(info, ctypes.byref(interface), buf, need, None, None)
            out.append(ctypes.wstring_at(ctypes.addressof(buf) + 4) if ok else None)
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(info)


def open_path(path, access, flags=0):
    handle = k32.CreateFileW(path, access, 3, None, 3, flags, None)      # shared, existing
    return None if handle == VOID_P(-1).value else handle


def ioctl(handle, code, buf):
    returned = wintypes.DWORD()
    return returned.value if k32.DeviceIoControl(handle, code, buf, len(buf), buf, len(buf), ctypes.byref(returned), None) else -1


def usb_ports():
    """[(hub path, port, vid, pid)] of every connected USB device."""
    out = []
    for path in interfaces(HUB_GUID):
        hub = open_path(path, GENERIC_WRITE)
        if not hub:
            continue
        try:
            node = ctypes.create_string_buffer(256)
            if ioctl(hub, HUB_INFO, node) < 0:
                continue
            for port in range(1, node.raw[6] + 1):
                # USB_NODE_CONNECTION_INFORMATION_EX: port, device descriptor at 4, status at 31
                buf = ctypes.create_string_buffer(struct.pack('<I', port), 35 + 30 * 11)
                if ioctl(hub, PORT_INFO, buf) >= 35 and struct.unpack_from('<I', buf.raw, 31)[0] == 1:
                    out.append((path, port) + struct.unpack_from('<HH', buf.raw, 12))
        finally:
            k32.CloseHandle(hub)
    return out


def get_string(path, port, index, language, length=255):
    """Asks one device for a USB string through its hub. None if it does not answer."""
    hub = open_path(path, GENERIC_WRITE)
    if not hub:
        raise win_error('Could not open the USB hub')
    try:
        head = struct.pack('<IBBHHH', port, 0x80, 6, 0x0300 | index, language, length)
        buf = ctypes.create_string_buffer(head, len(head) + length)
        returned = ioctl(hub, PORT_DESCRIPTOR, buf)
        return buf.raw[len(head):returned] if returned > len(head) else None
    finally:
        k32.CloseHandle(hub)


def find(ids):
    return [device for device in usb_ports() if device[2:] in ids]


def wait_for(ids, seconds):
    end = time.monotonic() + seconds
    while True:
        found = find(ids)
        if found or time.monotonic() > end:
            return found
        time.sleep(0.3)


def is_dongle(path, port, vid, pid):
    """Is this device, which has one of the XBOX_MODES or PC_MODES IDs, the Xbox dongle?"""
    def has(strings):
        return all(get_string(path, port, index, 0x0409) == bytes((2 + 2 * len(text), 3)) + text.encode('utf-16-le') for index, text in strings)
    return has(MAKER) or has(XBOX_STRINGS if (vid, pid) in XBOX_MODES else PC_MODE_STRINGS)


def is_pc_dongle(path, port, vid, pid):
    if (vid, pid) not in PC_DONGLE:
        return (vid, pid) in PC_DONGLE_BOOT
    return (get_string(path, port, 6, 0x0409) or b'')[2:].startswith(PC_DONGLE_VERSION.encode('utf-16-le'))


def refuse_pc_dongle():
    """For when no Xbox dongle was found."""
    if any(is_pc_dongle(*device) for device in find(PC_DONGLE + PC_DONGLE_BOOT)):
        raise Error('This looks like the Hunter PC dongle. This tool and its firmware are only for the Xbox dongle.\n'
                    'Nothing was changed. Unplug it, plug in the Xbox dongle, and try again.')


def left_update_mode():
    end = time.monotonic() + 5
    while find([BOOT]):
        if time.monotonic() > end:
            return False
        time.sleep(0.3)
    return True


def started():
    """(vid, pid) of the dongle once its firmware runs, or None."""
    end = time.monotonic() + 10
    while True:
        found = [device for device in find(XBOX_MODES + PC_MODES) if is_dongle(*device) or not is_pc_dongle(*device)]
        if found or time.monotonic() > end:
            return found[0][2:] if found else None
        time.sleep(0.3)


class HidLink:
    """The bootloader's HID interface."""

    def __init__(self, handle):
        self.handle = handle
        self.event = k32.CreateEventW(None, True, False, None)

    @classmethod
    def open(cls, vid, pid):
        for path in interfaces(HID_GUID):
            handle = open_path(path, GENERIC_READ | GENERIC_WRITE, OVERLAPPED_FLAG)
            if not handle:
                continue
            attributes = Attributes(ctypes.sizeof(Attributes))
            if hid.HidD_GetAttributes(handle, ctypes.byref(attributes)) and (attributes.vid, attributes.pid) == (vid, pid):
                return cls(handle)
            k32.CloseHandle(handle)
        return None

    def transfer(self, call, buf, ms):
        """Bytes moved, or None after a timeout."""
        ov, moved = Overlapped(event=self.event), wintypes.DWORD()
        if not call(self.handle, buf, len(buf), None, ctypes.byref(ov)) and ctypes.get_last_error() != IO_PENDING:
            raise win_error('Lost the connection to the dongle')
        late = k32.WaitForSingleObject(self.event, ms) != 0
        if late:
            k32.CancelIo(self.handle)
        if not k32.GetOverlappedResult(self.handle, ctypes.byref(ov), ctypes.byref(moved), True):
            if late:
                return None
            raise win_error('Lost the connection to the dongle')
        return moved.value

    def send(self, data):
        buf = ctypes.create_string_buffer(b'\0' + data, 65)     # report number 0 first
        if self.transfer(k32.WriteFile, buf, 1000) != 65:
            raise OSError('Could not send to the dongle')

    def recv(self):
        buf = ctypes.create_string_buffer(65)
        length = self.transfer(k32.ReadFile, buf, 3000)
        return buf.raw[1:length] if length else b''

    def close(self):
        k32.CloseHandle(self.handle)
        k32.CloseHandle(self.event)


def dongles():
    """The Xbox dongles that are in a PC mode, or else those in Xbox mode."""
    return [device for device in find(PC_MODES) if is_dongle(*device)] or [device for device in find(XBOX_MODES) if is_dongle(*device)]


def enter_update_mode():
    """Asks the dongle to restart in update mode. Explains the buttons only if they are needed."""
    asked, told, replug, end = set(), False, False, time.monotonic() + 120
    while not find([BOOT]):
        found = dongles()
        if found and told and found[0][2:] not in XBOX_MODES:
            time.sleep(1)       # the dongle may try several modes before it settles
            found = dongles()
        if not found:
            refuse_pc_dongle()
        if len(found) > 1:
            raise Error('More than one matching device found. Unplug the others and try again.')
        if found and found[0] not in asked:
            path, port, vid, pid = found[0]
            asked.add(found[0])
            print('Dongle found, switching it to update mode...')
            get_string(path, port, 0xFF, UPDATE)        # no answer is normal: it restarts
            if wait_for([BOOT], 10 if (vid, pid) not in XBOX_MODES else 6):
                return
            if (vid, pid) not in XBOX_MODES:
                raise Error('The dongle did not go into update mode. Nothing was changed. Replug it and try again:\n' + HOW)
            print('The firmware in it does not take this command in Xbox mode. Use the controller this time:')
        if time.monotonic() > end:
            raise Error('No dongle that takes the command was found. Nothing was changed. Try again:\n' + HOW)
        if not (found or told or replug) and find(XBOX_MODES):
            replug = True
            print('A device in Xbox mode is plugged in, but does not answer. If it is the dongle, unplug it and\n'
                  'plug it in again now. If that does not help, use the controller:')
        if not told:
            told = True
            print('%s\nWaiting up to 2 minutes...' % HOW)
        time.sleep(0.3)


def switch_mode(name):
    """Asks the firmware for PC or Xbox mode, and waits until the dongle is back in it."""
    if find([BOOT]):
        raise Error('The dongle is in update mode. Leave it first: python flash.py exit')
    told, end = False, time.monotonic() + 120
    while True:
        found = dongles()
        pc = bool(found) and found[0][2:] in PC_MODES
        if not found:
            refuse_pc_dongle()
        if len(found) > 1:
            raise Error('More than one matching device found. Unplug the others and try again.')
        if found and pc == (name == 'pc'):
            print('The dongle is in %s mode.' % ('PC' if pc else 'Xbox'))
            return
        if found:
            break
        silent = find(XBOX_MODES)
        if silent and name == 'xbox':
            print('The dongle is in Xbox mode already, or not plugged in.')
            return
        if time.monotonic() > end:
            raise Error('No dongle found. Nothing was changed.')
        if not told:
            told = True
            print(('A device in Xbox mode is plugged in, but does not answer. If it is the dongle, unplug it and\n'
                   'plug it in again now.' if silent else 'Plug the dongle into this computer.') + '\nWaiting up to 2 minutes...')
        time.sleep(0.3)
    print('Dongle found, switching it to %s mode...' % ('PC' if name == 'pc' else 'Xbox'))
    get_string(found[0][0], found[0][1], 0xFF, MODE_PC if name == 'pc' else MODE_XBOX)
    end = time.monotonic() + 10
    while time.monotonic() < end:
        pc = [device for device in find(PC_MODES) if is_dongle(*device)]
        if pc if name == 'pc' else not pc and find(XBOX_MODES):
            print('Done.')
            return
        time.sleep(0.3)
    raise Error('The dongle did not change mode. The firmware in it may be too old for this command.\n' +
                ('Hold Back + A on the controller instead.' if name == 'pc' else 'Unplug it and plug it in again instead.'))


def connect():
    """Brings the dongle into update mode if needed, and opens it."""
    if os.name != 'nt':
        raise Error('This tool only works on Windows.')
    enter_update_mode()
    if len(find([BOOT])) > 1:
        raise Error('More than one device is in update mode. Unplug the others and try again.')
    for _ in range(25):
        time.sleep(0.2)         # Windows needs a moment to set the device up
        link = HidLink.open(*BOOT)
        if link:
            time.sleep(2)       # until Windows has asked it everything: see Bootloader.read
            return link
    raise Error('The dongle is in update mode, but could not be opened. Close other programs that use it and try again.')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-y', dest='yes', action='store_true', help='do not ask before writing')
    ap.add_argument('--no-read', action='store_true', help='write without a backup and without a check (see above)')
    sub = ap.add_subparsers(dest='cmd')
    sub.add_parser('flash', help='back up, write an image, check it').add_argument('image', nargs='?', default=IMAGE)
    sub.add_parser('backup', help='only save what is in the dongle')
    sub.add_parser('restore', help='write a backup back').add_argument('image')
    sub.add_parser('calibration', help='put a stick calibration on the dongle').add_argument('file', nargs='?', default=CALIBRATION, metavar='FILE|none')
    sub.add_parser('mode', help='switch the dongle to PC or Xbox mode').add_argument('name', choices=['pc', 'xbox'])
    sub.add_parser('enter', help='only put the dongle in update mode')
    sub.add_parser('exit', help='leave update mode, change nothing')
    sub.add_parser('bootloader', help='replace the bootloader with our own (risky)').add_argument('--test', action='store_true', help='only find out whether the chip allows it')
    args = ap.parse_args()
    cmd = args.cmd or 'flash'
    if args.no_read and cmd == 'backup':
        ap.error('a backup needs reading')
    try:
        if cmd == 'bootloader' and args.test and not args.no_read:
            test_bootloader(args.yes)
            return 0
        image = load(getattr(args, 'image', IMAGE)) if cmd in ('flash', 'restore', 'bootloader') else None     # before touching the dongle
        if cmd == 'bootloader':
            if args.no_read:
                raise Error('Replacing the bootloader needs reading.')
            replace_bootloader(image, args.yes)
            return 0
        if cmd == 'calibration':
            given = NO_CORRECTION if args.file == 'none' else load_calibration(args.file)
            print('Stick calibration to write: ' + describe(given))
            if unfinished() is not None:
                raise Error('The last write was not finished. Flash or restore the dongle first.')
        if cmd == 'mode':
            if os.name != 'nt':
                raise Error('This tool only works on Windows.')
            switch_mode(args.name)
            return 0
        if cmd == 'exit' and unfinished() is not None:
            raise Error('The last write was not finished. Flash or restore the dongle first.')
        if cmd == 'exit' and not find([BOOT]):
            print('No dongle is in update mode. There is nothing to leave.')
            return 0
        link = connect()
        try:
            if cmd == 'enter':
                print('The dongle is in update mode. It stays there, also if you replug it, until you\n'
                      'flash it or run: python flash.py exit')
            elif cmd == 'exit':
                session(link, lambda bootloader: False, reads=False)
            elif cmd == 'calibration':
                session(link, lambda bootloader: work_calibration(bootloader, given, args.yes, not args.no_read), not args.no_read, given)
            elif args.no_read:
                session(link, lambda bootloader: work_no_read(bootloader, image, args.yes), reads=False)
            else:
                session(link, lambda bootloader: work(bootloader, image, args.yes), reads=True)
        finally:
            link.close()
    except (Error, OSError) as error:
        print('\n%s' % error, file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print('\nStopped.', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

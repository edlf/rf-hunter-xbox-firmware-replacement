# SPDX-License-Identifier: GPL-3.0-only
"""Measures how far the controller's sticks go, and works out a correction for
directions that stop short of the edge.

  python calibrate.py              measure, and save the correction in calibration.txt
  python flash.py calibration      put it on the dongle

The dongle has to run this firmware. While this measures, it switches off the
correction that the dongle already has.

The idea and the way of measuring come from hunterfix by turai (GPL-3.0):
https://github.com/turai/rf-hunter-firmware-fix
"""
import argparse
import ctypes
import math
import os
import sys
import time

import flash
from flash import Error

FILE = flash.CALIBRATION
DIRECTIONS = ('left', 'right', 'up', 'down')    # the order in STICK_SCALE
STICKS = ('left stick', 'right stick')
FULL = 127
PUSHES = 3
ON, OFF = 60, 30        # a push starts above ON and ends below OFF
HOLD = 0.25             # seconds at the edge
SIDE = 40               # how far a straight push may go sideways
PATIENCE = 60           # seconds without a good push

# Where the stick bytes (left X, left Y, right X, right Y) are in each PC mode's report
REPORTS = {(0x2563, 0x0068): 3, (0x2563, 0x0526): 0}

clock = time.monotonic

class Gamepad:
    def __init__(self):
        ids = list(REPORTS)
        if flash.find([flash.BOOT]):
            raise Error('The dongle is in update mode. Leave it first: python flash.py exit')
        if not flash.find(ids):
            print('%s\nWaiting up to 2 minutes...' % flash.HOW)
            if not flash.wait_for(ids, 120):
                raise Error('The dongle did not go into PC mode. Try again:\n' + flash.HOW)
        for _ in range(25):
            time.sleep(0.2)
            for vid_pid in ids:
                self.link = flash.HidLink.open(*vid_pid)
                if self.link:
                    self.at = REPORTS[vid_pid]
                    return
        raise Error('Could not open the dongle. Close other programs that use controllers and try again.')

    def read(self):
        """The four stick bytes, or None if nothing came for a moment."""
        buf = ctypes.create_string_buffer(65)
        length = self.link.transfer(flash.k32.ReadFile, buf, 100)
        return tuple(buf.raw[1 + self.at:5 + self.at]) if length and length >= 5 + self.at else None

    def calibration(self, command):
        """Sends CAL_OFF or CAL_READ. The calibration that is now in use, or None."""
        found = flash.find(list(REPORTS))
        return flash.ask_calibration(*found[0][:2], command) if len(found) == 1 else None

    def close(self):
        self.link.close()

def signed(raw):
    """Distance from the centre as the firmware counts it: -127..127, right and down positive."""
    return raw - 0x7F if raw < 0x7F else max(0, raw - 0x80)

def received(x, y, corner):
    """Undoes the firmware's corner boost, which makes a slightly crooked push look longer."""
    distance = math.hypot(x, y)
    if not distance:
        return 0.0, 0.0
    boost = 1 + corner * math.sin(abs(x) * math.pi / distance) * math.sin(abs(y) * math.pi / distance)
    return x / boost, y / boost

def along(x, y, direction):
    """(distance in the direction, distance sideways)"""
    return ((-x, abs(y)), (x, abs(y)), (-y, abs(x)), (y, abs(x)))[direction]

def held(samples):
    """samples: [(seconds, distance, sideways)]. The furthest distance that was
    held for HOLD seconds in all, and how far sideways it was. None if too short."""
    total = 0
    for seconds, distance, side in sorted(samples, key=lambda sample: -sample[1]):
        total += seconds
        if total >= HOLD:
            return distance, side
    return None

def show(text):
    if sys.stdout.isatty():
        print('\r  %-62s' % text, end='', flush=True)

def pushes(pad, stick, direction, corner, seen):
    """Waits for PUSHES good pushes and returns the middle one."""
    good, samples, before, last = [], None, clock(), clock()
    while len(good) < PUSHES:
        sticks = pad.read()
        now = clock()
        if now - last > PATIENCE:
            raise Error('No good push for a minute. Is the controller still on and linked?')
        seconds, before = min(now - before, 0.05), now
        if sticks is None:
            continue
        x, y = signed(sticks[stick * 2]), signed(sticks[stick * 2 + 1])
        if bool(x) != bool(y):
            seen.add(abs(x or y))
        distance, side = along(*received(x, y, corner), direction)
        if distance > ON or samples and distance >= OFF:
            samples = samples or []
            samples.append((seconds, distance, side))
            show('%d of %d   now %3d %%' % (len(good), PUSHES, distance * 100 / FULL))
        elif samples:
            result = held(samples)
            if not result:
                show('Too short. Hold it at the edge for a moment.')
            elif result[1] > SIDE:
                show('That was not straight. Please again.')
            else:
                good.append(result[0])
                last = now
                show('%d of %d' % (len(good), PUSHES))
            samples = None
    show('')
    print('%sok' % ('\r  ' if sys.stdout.isatty() else '  '))
    return sorted(good)[PUSHES // 2]

def looks_stretched(seen):
    """The official firmware multiplies by 1.27, so some values never come out of it.
    (126 can, by rounding at the edge, so it says nothing.)"""
    values = {distance for distance in seen if 0 < distance < FULL - 1}
    return len(values) >= 20 and values <= {int(distance * 1.27) for distance in range(FULL + 1)}

def measure(pad, corner):
    """[[left, right, up, down] of the left stick, the same of the right stick]"""
    print('\nLet go of both sticks.')
    end, rest = clock() + 2, None
    while clock() < end:
        rest = pad.read() or rest
    if rest is None:
        raise Error('The dongle sends nothing. Is the controller on and linked?')
    if any(abs(signed(raw)) > 6 for raw in rest):
        print('A stick is not centred while you do not touch it. The correction cannot fix that.')
    print('Now push each stick straight to the edge, hold it there for a moment, and let go.\n'
          '%d times for each direction.\n' % PUSHES)
    seen, reach = set(), [[0] * 4, [0] * 4]
    for stick in (0, 1):
        for direction in (2, 3, 0, 1):
            print('%s %s' % (STICKS[stick].upper(), DIRECTIONS[direction].upper()))
            reach[stick][direction] = pushes(pad, stick, direction, corner, seen)
    if looks_stretched(seen):
        raise Error('The sticks come through stretched, as in the official firmware. Write this firmware first\n'
                    '(python build.py, then python flash.py), and measure again.')
    return reach

def correction(reach):
    """The 8 values of STICK_SCALE. Rounded up, so that the edge is really reached."""
    out = []
    for stick, name in enumerate(STICKS):
        for direction, distance in enumerate(reach[stick]):
            scale = -(-FULL * 128 // max(1, math.floor(distance + 0.01)))
            if scale > flash.MAX_SCALE:
                raise Error('The %s only goes to %d %% %s. That is too short to correct. Measure again.' % (
                    name, distance * 100 / FULL, DIRECTIONS[direction]))
            out.append(max(128, scale))
    return out

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--corner', type=float, default=0.30, metavar='N',
                    help='CORNER_COEFF of the firmware in the dongle (default: 0.30)')
    args = ap.parse_args()
    try:
        pad = Gamepad()
        try:
            if pad.calibration(flash.CAL_OFF) != flash.NO_CORRECTION:
                raise Error('The firmware in the dongle is too old for this, or more than one dongle is plugged in.\n'
                            'Write this firmware first: python flash.py')
            try:
                reach = measure(pad, args.corner)
            finally:
                pad.calibration(flash.CAL_READ)     # switches it on again
        finally:
            pad.close()
        print('\nHow far your sticks go (100 % = full speed):\n')
        print('  %-12s %8s %8s %8s %8s' % (('',) + DIRECTIONS))
        for name, distances in zip(STICKS, reach):
            print('  %-12s %6d %% %6d %% %6d %% %6d %%' % ((name,) + tuple(int((distance + 0.01) * 100 / FULL) for distance in distances)))
        scales = correction(reach)
        if scales == flash.NO_CORRECTION:
            print('\nYour sticks reach the edge in every direction. No correction is needed.\n'
                  'If the dongle has one, remove it: python flash.py calibration none')
            return 0
        flash.save_calibration(FILE, scales, 'measured')
        print('\nCorrection: %s\nSaved in calibration.txt. Put it on the dongle:\n'
              '  python flash.py calibration\n'
              'If your dongle cannot be read (see docs/flashing.md):\n'
              '  python flash.py --no-read calibration' % flash.describe(scales))
    except (Error, OSError) as error:
        print('\n%s' % error, file=sys.stderr)
        return 1
    except (KeyboardInterrupt, EOFError):
        print('\nStopped.', file=sys.stderr)
        return 1
    return 0

if __name__ == '__main__':
    sys.exit(main())

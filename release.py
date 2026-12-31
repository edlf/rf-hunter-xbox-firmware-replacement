# SPDX-License-Identifier: GPL-3.0-only
"""Makes the release zip: the project's files, with the firmware and the bootloader already built.

  python release.py              -> release/hunter-xbox-dongle-firmware.zip

Everything is built from a copy of the files that go into the zip, so the two always belong
together. Only files that git knows are in it. If anything fails, an existing zip stays as it is.

Needs git, and what build.py needs (see docs/building.md).
"""
import argparse, hashlib, os, shutil, subprocess, sys, tempfile, time, zipfile

import build

NAME = 'hunter-xbox-dongle-firmware'       # of the zip and of the folder in it
ZIP = os.path.join(build.ROOT, 'release', NAME + '.zip')
FIRMWARE = 'build/hunter113.bin'
BUILT = [FIRMWARE, 'build/bootloader.bin', 'build/bootloader-installer.bin', 'build/bootloader-test.bin']
HASH_IN = 'docs/building.md'               # has the sha256 of the firmware

def git(*args):
    try:
        result = subprocess.run(['git', '-c', 'core.quotePath=false'] + list(args), cwd=build.ROOT, capture_output=True, text=True, encoding='utf-8')
    except FileNotFoundError:
        sys.exit('git not found')
    if result.returncode:
        sys.exit('git %s failed. This works only in the git repository, not in an unpacked release.\n%s' % (args[0], result.stderr))
    return result.stdout

def project_files():
    top = git('rev-parse', '--show-toplevel').strip()
    if not os.path.samefile(top, build.ROOT):
        sys.exit('This folder is not a git repository of its own, but part of %s.' % top)
    changes = git('status', '--porcelain')
    if changes:
        print('note: not everything is committed. Changed files go into the zip as they are now, new ones (??) are left out:\n' + changes.rstrip('\n'))
    return git('ls-files', '-z').rstrip('\0').split('\0')

def build_in(folder, toolchain):
    for option in [], ['--bootloader']:
        result = subprocess.run([sys.executable, 'build.py', '--toolchain', toolchain] + option, cwd=folder, capture_output=True, text=True)
        if result.returncode:
            sys.exit('%s%s\nThe build failed. No zip was made.' % (result.stdout, result.stderr))
        for line in result.stdout.splitlines():
            if not line.startswith('wrote'):       # the temporary folder means nothing to the user
                print(line)

def check_hash(folder):
    with open(os.path.join(folder, FIRMWARE), 'rb') as file:
        digest = hashlib.sha256(file.read()).hexdigest()
    with open(os.path.join(folder, HASH_IN), encoding='utf-8') as file:
        if digest not in file.read():
            sys.exit('The sha256 of the firmware in %s is not that of this build. No zip was made.\nIt has to be %s' % (HASH_IN, digest))

def pack(folder, files, target):
    date = time.gmtime(int(git('log', '-1', '--format=%ct')))[:6]      # the last commit's, so that the same files give the same zip
    with zipfile.ZipFile(target, 'w') as archive:
        for name in files:
            info = zipfile.ZipInfo(NAME + '/' + name, date)
            info.external_attr = 0o644 << 16
            with open(os.path.join(folder, name), 'rb') as file:
                archive.writestr(info, file.read(), zipfile.ZIP_DEFLATED)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--toolchain', metavar='FOLDER', help='where the Arm GNU Toolchain is')
    args = ap.parse_args()
    toolchain = build.find_toolchain(args.toolchain)
    files = project_files()
    with tempfile.TemporaryDirectory() as temporary:
        folder = os.path.join(temporary, NAME)
        for name in files:
            source = os.path.join(build.ROOT, name)
            if not os.path.isfile(source):
                sys.exit('%s is in git, but not here. No zip was made.' % name)
            os.makedirs(os.path.dirname(os.path.join(folder, name)), exist_ok=True)
            shutil.copyfile(source, os.path.join(folder, name))
        build_in(folder, toolchain)
        check_hash(folder)
        made = os.path.join(temporary, 'release.zip')
        pack(folder, files + BUILT, made)
        os.makedirs(os.path.dirname(ZIP), exist_ok=True)
        shutil.copyfile(made, ZIP)
    with open(ZIP, 'rb') as file:
        data = file.read()
    print('made %s: %d files, %d bytes, sha256 %s' % (ZIP, len(files + BUILT), len(data), hashlib.sha256(data).hexdigest()))

if __name__ == '__main__':
    main()

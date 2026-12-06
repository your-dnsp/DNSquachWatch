"""Optional actual ESP32 ROM differential test, outside the production checkout.

Requires the pinned PlatformIO toolchain and Espressif QEMU with ESP32 rev3 ROM.
No board or serial port is accessed. The temporary diagnostic uses its own flash
image and partition table; it never changes the receiver's flash layout.

python3 test/rom_format_probe.py --pio /path/to/pio --qemu /path/to/qemu-system-xtensa
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
FLAGS = '''Import('env')
from pathlib import Path
import sys, subprocess, hashlib
sys.path.insert(0, {tools!r})
from runtime_format import link_flags
toolchain = Path(env.PioPlatform().get_package_dir('toolchain-xtensa-esp32'))
dest = Path(env.subst('$BUILD_DIR'))/'dnsp-sdk'
env.Append(LINKFLAGS=link_flags(toolchain, dest))
# Test only: compare against the pinned full formatter, renamed privately.
raw = subprocess.check_output([str(toolchain/'bin/xtensa-esp32-elf-ar'), 'p',
    str(toolchain/'xtensa-esp32-elf/lib/no-rtti/libc.a'), 'lib_a-svfprintf.o'])
if hashlib.sha256(raw).hexdigest() != '50b214fa2179b5da359d0e03ca63e08860ab81c32c6ee13652670fdb1ffcb65e':
    raise RuntimeError('Unreviewed reference formatter')
reference = dest/'reference.o'
reference.write_bytes(raw)
subprocess.run([str(toolchain/'bin/xtensa-esp32-elf-objcopy'), '--redefine-sym',
    '_svfprintf_r=dnsp_reference_svfprintf', str(reference)], check=True)
env.Append(LINKFLAGS=[str(reference), '-Wl,--wrap=mbedtls_pk_parse_key',
                     '-Wl,--wrap=mbedtls_ssl_handshake_server_step'])
'''


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--pio', required=True)
    ap.add_argument('--qemu', required=True)
    ap.add_argument('--qemu-library-path', help='Optional local macOS QEMU dependency directory list')
    args = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix='dnsp-rom-test-') as temp:
        project = Path(temp)
        (project/'src').mkdir()
        for name in ('compact_format.cpp', 'rom_format.cpp', 'tls_client_only.cpp'):
            shutil.copyfile(ROOT/'src'/name, project/'src'/name)
        shutil.copyfile(ROOT/'include/compact_format.h', project/'src/compact_format.h')
        shutil.copyfile(ROOT/'test/compact_format_test.cpp', project/'src/compact_format_test.cpp.inc')
        shutil.copyfile(ROOT/'include/ota_pubkey.h', project/'src/ota_pubkey.h')
        shutil.copyfile(ROOT/'test/ota_runtime_vector.h', project/'src/ota_runtime_vector.h')
        source = (ROOT/'test/esp32_format_probe.cpp').read_text()
        (project/'src/main.cpp').write_text(source.replace('"compact_format_test.cpp"', '"compact_format_test.cpp.inc"'))
        (project/'platformio.ini').write_text('''[env:probe]
platform = espressif32@6.5.0
board = esp32dev
framework = arduino
board_build.partitions = huge_app.csv
extra_scripts = post:flags.py
build_flags = -DCYD=1 -DCORE_DEBUG_LEVEL=0
''')
        (project/'flags.py').write_text(FLAGS.format(tools=str(ROOT/'tools')))
        pio = str(Path(args.pio).resolve())
        subprocess.run([pio, 'run', '-e', 'probe'], cwd=project, check=True)
        # Use the Python environment which owns PlatformIO, not a possibly
        # incompatible system Python, when invoking its pinned esptool.
        python = str(Path(pio).parent/'python')
        core = Path(os.environ.get('PLATFORMIO_CORE_DIR', Path.home()/'.platformio'))
        build = project/'.pio/build/probe'
        subprocess.run([python, str(core/'packages/tool-esptoolpy/esptool.py'),
            '--chip', 'esp32', 'merge_bin', '--fill-flash-size', '4MB', '-o', str(project/'flash.bin'),
            '0x1000', str(build/'bootloader.bin'), '0x8000', str(build/'partitions.bin'),
            '0xe000', str(core/'packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin'),
            '0x10000', str(build/'firmware.bin')], check=True)
        log = project/'qemu.log'
        qemu_env = dict(os.environ)
        if args.qemu_library_path:
            qemu_env['DYLD_LIBRARY_PATH'] = args.qemu_library_path
        with log.open('w') as out:
            process = subprocess.Popen([str(Path(args.qemu).resolve()), '-nographic',
                '-machine', 'esp32', '-no-reboot', '-drive',
                'file='+str(project/'flash.bin')+',if=mtd,format=raw'],
                stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT, env=qemu_env)
            try:
                for _ in range(60):
                    time.sleep(1)
                    text = log.read_text(errors='replace')
                    if '[format-probe] ALL PASS:' in text or process.poll() is not None or 'assert failed' in text:
                        break
            finally:
                if process.poll() is None:
                    process.terminate()
                process.wait(timeout=10)
        text = log.read_text(errors='replace')
        print(text)
        assert '[format-probe] STDOUT 17 1.2500000 18446744073709551615 PASS' in text
        assert '[format-probe] ALL PASS:' in text, 'ESP32 ROM differential check did not pass'


if __name__ == '__main__':
    main()

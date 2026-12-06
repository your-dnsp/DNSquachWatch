"""Pinned classic ESP32 ROM formatter bridge; no installed SDK mutation."""
import hashlib
import subprocess
from pathlib import Path

FLOAT_SHA256 = '4076db92ea1a52701eeeacbd3f1412b3c3735679a6dd884f5446ea915bca67da'


def link_flags(toolchain, destination):
    toolchain, destination = Path(toolchain), Path(destination)
    archive = toolchain / 'xtensa-esp32-elf/lib/no-rtti/libc_nano.a'
    obj = subprocess.check_output([
        str(toolchain / 'bin/xtensa-esp32-elf-ar'), 'p', str(archive),
        'lib_a-nano-vfprintf_float.o'])
    if hashlib.sha256(obj).hexdigest() != FLOAT_SHA256:
        raise RuntimeError('Unreviewed ROM floating formatter object')
    destination.mkdir(parents=True, exist_ok=True)
    output = destination / 'dnsp_printf_float.o'
    if not output.exists() or output.read_bytes() != obj:
        output.write_bytes(obj)
    return [str(output), '-Wl,--wrap=esp_newlib_init',
            '-Wl,--wrap=_svfprintf_r', '-Wl,--wrap=_svfiprintf_r',
            '-Wl,--wrap=_vfprintf_r', '-Wl,--wrap=_vfiprintf_r',
            '-Wl,--defsym=dnsp_rom_svfprintf=0x40057100',
            '-Wl,--defsym=dnsp_rom_vfprintf=0x40057850',
            '-Wl,--defsym=_printf_common=0x40057338']

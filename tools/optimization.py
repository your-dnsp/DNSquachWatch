Import('env')
# The pinned platform disables LTO at link time by default. Compile and link
# must agree; preserve the prebuilt ESP-IDF libraries and root app_main.
env['LINKFLAGS']=[f for f in env['LINKFLAGS'] if f != '-fno-lto']
env.Append(LINKFLAGS=['-flto','-fuse-linker-plugin','-Wl,-u,app_main'])
# Archive indexing must understand LTO objects too.
env.Replace(AR='xtensa-esp32-elf-gcc-ar', RANLIB='xtensa-esp32-elf-gcc-ranlib')
# Large drawing paths otherwise duplicate small wrappers under LTO. Shared
# calls reduce flash size; SPI transfer remains the dominant display cost.

# This firmware is an HTTPS client, never a TLS server. Rejecting the unused
# role removes server handshake code retained by the pinned generic dispatcher.
env.Append(LINKFLAGS=['-Wl,--wrap=mbedtls_ssl_handshake_server_step',
                      '-Wl,--wrap=mbedtls_pk_parse_key'])

# Use the integer scanner for the pinned SDK's three-integer version query.
# Patch only a build-local, hash-checked archive; installed SDK is unchanged.
from pathlib import Path
import sys
sys.path.insert(0, env.subst('$PROJECT_DIR') + '/tools')
from runtime_coex import adapt
framework = Path(env.PioPlatform().get_package_dir('framework-arduinoespressif32'))
toolchain = Path(env.PioPlatform().get_package_dir('toolchain-xtensa-esp32')) / 'bin'
local_sdk = Path(env.subst('$BUILD_DIR')) / 'dnsp-sdk'
adapt(framework / 'tools/sdk/esp32/lib/libbt.a', local_sdk,
      toolchain / 'xtensa-esp32-elf-ar', toolchain / 'xtensa-esp32-elf-objcopy')
env.Prepend(LIBPATH=[str(local_sdk)])

# TZ's integer scanner is otherwise the sole remaining general scanner.
# Preserve the pinned timezone code and adapt only its reviewed call formats.
from runtime_timezone_scan import adapt as adapt_timezone
adapt_timezone(toolchain.parent / 'xtensa-esp32-elf/lib/no-rtti/libc.a', local_sdk,
               toolchain / 'xtensa-esp32-elf-ar', toolchain / 'xtensa-esp32-elf-objcopy')

# Prefer shared calls over repeated small function bodies in the CYD image.
env.Append(CCFLAGS=["-fno-inline-small-functions", "-fno-inline-functions-called-once"], LINKFLAGS=["-fno-inline-small-functions", "-fno-inline-functions-called-once"])
# Keep identical-code folding within one LTO partition. Explicit section
# options must reach the final LTO pass too: the pinned linker cannot safely
# relax the enlarged monolithic text section from the expanded renderer.
# Resolve more pointer targets at link time. This costs host build time only.
env.Append(LINKFLAGS=['-flto-partition=one', '-fipa-pta', '-mtext-section-literals', '-ffunction-sections', '-fdata-sections'])

# Preserve printf semantics on classic no-PSRAM ESP32 with the reviewed ROM
# bridge, bounded 64-bit adapter and pinned floating extension.
from runtime_format import link_flags as format_link_flags
if env.BoardConfig().get("build.mcu") != "esp32":
    raise RuntimeError("DNSP ROM bridge supports the classic ESP32 receiver only")
env.Append(LINKFLAGS=format_link_flags(toolchain.parent, local_sdk))
# Xtensa's linker also chooses alignment when relaxing calls. Prefer compact
# legal call sequences; relocation/ABI checks and all size gates remain on.
env.Append(LINKFLAGS=['-Wl,--size-opt'])


# No client certificate/private-key feature is exposed by this receiver.
# Retain public RSA/ECDSA verification and ephemeral ECDH for HTTPS; reject
# the unused private signing/decryption callbacks retained by generic pk tables.
env.Append(LINKFLAGS=['-Wl,--wrap='+s for s in (
 'mbedtls_rsa_private','mbedtls_rsa_pkcs1_sign','mbedtls_rsa_pkcs1_decrypt','mbedtls_rsa_pkcs1_encrypt',
 'mbedtls_rsa_check_privkey','mbedtls_rsa_check_pub_priv','mbedtls_ecdsa_write_signature')])

# Only modern ECDHE/AEAD suites are needed by the outbound GitHub client.
env.Append(LINKFLAGS=['-Wl,--wrap='+s for s in ('mbedtls_ssl_list_ciphersuites',
 'mbedtls_ssl_ciphersuite_from_id','mbedtls_ssl_ciphersuite_from_string')])

# Use a build-local copy of the pinned layout, preserving the SDK fallback
# rules, the partition table and all RAM placements.
from render_layout import render_script
script = render_script(framework / 'tools/sdk/esp32', local_sdk)
flags = list(env['LINKFLAGS'])
if flags.count('sections.ld') != 1:
    raise RuntimeError("Expected one classic ESP32 sections.ld linker script")
flags[flags.index('sections.ld')] = str(script)
env.Replace(LINKFLAGS=flags)
env.Depends('$BUILD_DIR/${PROGNAME}.elf', str(script))

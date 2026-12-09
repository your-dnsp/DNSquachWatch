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
import ssl
import select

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
                     '-Wl,--wrap=mbedtls_ssl_handshake_server_step'] + ['-Wl,--wrap='+s for s in (
 'mbedtls_rsa_private','mbedtls_rsa_pkcs1_sign','mbedtls_rsa_pkcs1_decrypt','mbedtls_rsa_pkcs1_encrypt',
 'mbedtls_rsa_check_privkey','mbedtls_rsa_check_pub_priv','mbedtls_ecdsa_write_signature',
 'mbedtls_ssl_list_ciphersuites','mbedtls_ssl_ciphersuite_from_id','mbedtls_ssl_ciphersuite_from_string')])
'''


def certificates(project):
    """Ephemeral test CAs/servers; their private keys never leave the temp directory."""
    def openssl(*args):
        subprocess.run(['openssl',*args],cwd=project,check=True,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    openssl('req','-x509','-newkey','rsa:2048','-nodes','-keyout','ca.key','-out','ca.pem','-days','2','-subj','/CN=DNSP QEMU test CA')
    openssl('req','-x509','-newkey','rsa:2048','-nodes','-keyout','other.key','-out','other.pem','-days','2','-subj','/CN=Untrusted test CA')
    (project/'ext.txt').write_text('subjectAltName=DNS:test.dnsp.invalid\nbasicConstraints=CA:FALSE\nkeyUsage=digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\n')
    for name,kind,ca in [('rsa','RSA','ca'),('ec','EC','ca'),('untrusted','RSA','other')]:
        if kind=='EC':openssl('ecparam','-name','prime256v1','-genkey','-noout','-out',name+'.key')
        else:openssl('genrsa','-out',name+'.key','2048')
        openssl('req','-new','-key',name+'.key','-out',name+'.csr','-subj','/CN=test.dnsp.invalid')
        openssl('x509','-req','-in',name+'.csr','-CA',ca+'.pem','-CAkey',ca+'.key','-CAcreateserial','-out',name+'.pem','-days','2','-extfile','ext.txt')
    pem=(project/'ca.pem').read_text()
    (project/'src/tls_probe_ca.h').write_text('static const char TLS_PROBE_CA[]=R"CA('+pem+')CA";\nconstexpr long TLS_PROBE_TIME='+str(int(time.time()))+';\n')
    suites=['ECDHE-ECDSA-AES128-GCM-SHA256','ECDHE-RSA-AES128-GCM-SHA256','ECDHE-ECDSA-AES256-GCM-SHA384','ECDHE-RSA-AES256-GCM-SHA384','ECDHE-RSA-AES128-GCM-SHA256','ECDHE-RSA-AES128-GCM-SHA256']
    result=[]
    for i,suite in enumerate(suites):
        ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.minimum_version=ctx.maximum_version=ssl.TLSVersion.TLSv1_2
        ctx.set_ciphers(suite);name='untrusted' if i==5 else 'ec' if i in (0,2) else 'rsa'
        ctx.load_cert_chain(str(project/(name+'.pem')),str(project/(name+'.key')))
        ib,ob=ssl.MemoryBIO(),ssl.MemoryBIO();result.append((ctx.wrap_bio(ib,ob,server_side=True),ib,ob))
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--tls-only',action='store_true',help='Run crypto/HTTPS without the exhaustive formatter sweep')
    ap.add_argument('--pio', required=True)
    ap.add_argument('--qemu', required=True)
    ap.add_argument('--qemu-library-path', help='Optional local macOS QEMU dependency directory list')
    args = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix='dnsp-rom-test-') as temp:
        project = Path(temp)
        (project/'src').mkdir()
        for name in ('compact_format.cpp', 'rom_format.cpp', 'tls_client_only.cpp', 'tls_ciphersuites.cpp', 'tls_cipher_dispatch.c', 'meshcrypto.cpp', 'meshmsg.cpp', 'meshwords.cpp'):
            shutil.copyfile(ROOT/'src'/name, project/'src'/name)
        shutil.copytree(ROOT/'third_party', project/'third_party')
        for header in ('meshcrypto.h','meshmsg.h','meshmsg_vectors.h','mbedtls_compat.h'):
            shutil.copyfile(ROOT/'include'/header,project/'src'/header)
        shutil.copyfile(ROOT/'test/esp32_tls_probe.h',project/'src/esp32_tls_probe.h')
        servers=certificates(project)
        shutil.copyfile(ROOT/'include/compact_format.h', project/'src/compact_format.h')
        shutil.copyfile(ROOT/'test/compact_format_test.cpp', project/'src/compact_format_test.cpp.inc')
        shutil.copyfile(ROOT/'include/ota_pubkey.h', project/'src/ota_pubkey.h')
        shutil.copyfile(ROOT/'test/ota_runtime_vector.h', project/'src/ota_runtime_vector.h')
        source = (ROOT/'test/esp32_format_probe.cpp').read_text()
        if args.tls_only:source=source.replace(' assert(dnspFormatTests()==0);','')
        (project/'src/main.cpp').write_text(source.replace('"compact_format_test.cpp"', '"compact_format_test.cpp.inc"'))
        (project/'platformio.ini').write_text('''[env:probe]
platform = espressif32@6.5.0
board = esp32dev
framework = arduino
board_build.partitions = huge_app.csv
extra_scripts = post:flags.py
build_flags = -DCYD=1 -DCORE_DEBUG_LEVEL=0 -DSQUACH_MESH=1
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
        process = subprocess.Popen([str(Path(args.qemu).resolve()), '-nographic',
            '-machine','esp32','-no-reboot','-drive',
            'file='+str(project/'flash.bin')+',if=mtd,format=raw'],
            stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,env=qemu_env,bufsize=0)
        transcript=bytearray(); pending=bytearray(); outgoing=bytearray(); server=None; ready=False
        deadline=time.monotonic()+180
        try:
            while time.monotonic()<deadline:
                available,_,_=select.select([process.stdout],[],[],1)
                if not available:
                    if process.poll() is not None:break
                    continue
                chunk=os.read(process.stdout.fileno(),65536)
                if not chunk:break
                transcript+=chunk;pending+=chunk
                while b'\n' in pending:
                    line,_,pending=pending.partition(b'\n');line=line.strip()
                    if line.startswith(b'[tls-case] '):
                        case=int(line.split()[-1]);server,ib,ob=servers[case];ready=False;outgoing.clear()
                    elif line.startswith(b'[tls-tx] '):
                        ib.write(bytes.fromhex(line[9:].decode()))
                        try:
                            if not ready:server.do_handshake();ready=True
                            if ready:
                                payload=server.read()
                                if payload:
                                    assert payload==b'dnsptest';server.write(b'verified')
                        except (ssl.SSLWantReadError,ssl.SSLZeroReturnError):pass
                        except ssl.SSLError:
                            if case<4:raise
                        outgoing+=ob.read()
                    elif line.startswith(b'[tls-rx] '):
                        count=int(line.split()[-1]);assert outgoing,'server has no TLS response'
                        data=bytes(outgoing[:count]);del outgoing[:count]
                        process.stdin.write(data.hex().encode()+b'\n');process.stdin.flush()
                if b'[probe-done]\r\n' in transcript or b'assert failed' in transcript:break
        finally:
            if process.poll() is None:process.terminate()
            process.wait(timeout=10)
            log.write_bytes(transcript)
        text = log.read_text(errors='replace')
        print(text)
        print('QEMU exit',process.returncode,'elapsed',180-(deadline-time.monotonic()))
        assert '[format-probe] STDOUT 17 1.2500000 18446744073709551615 PASS' in text
        assert '[tls-probe] ALL PASS:' in text,'ESP32 SDK TLS and mesh checks did not pass'
        assert '[format-probe] ALL PASS:' in text, 'ESP32 ROM differential check did not pass'


if __name__ == '__main__':
    main()

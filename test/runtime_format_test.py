"""Guard the deliberately restricted TLS roles and pinned formatting backend."""
import hashlib
import importlib.util
import os
from pathlib import Path
import re
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('formatter', ROOT/'tools/runtime_format.py')
formatter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(formatter)


class RuntimeTest(unittest.TestCase):
    def test_no_client_key_import_users(self):
        # A new mutual-TLS feature must restore its key importer deliberately,
        # rather than silently fail at runtime under the size optimization.
        forbidden = r'\b(?:mbedtls_pk_parse_key|setPrivateKey|setCertificate)\s*\('
        for p in (ROOT/'src').rglob('*'):
            if p.suffix not in {'.cpp', '.inc', '.h'} or p.name == 'tls_client_only.cpp':
                continue
            source = re.sub(r'//[^\n]*|/\*.*?\*/', '', p.read_text(), flags=re.S)
            self.assertIsNone(re.search(forbidden, source), str(p))
        source = (ROOT/'src/tls_client_only.cpp').read_text()
        self.assertIn('return MBEDTLS_ERR_PK_FEATURE_UNAVAILABLE;', source)
        self.assertIn('return MBEDTLS_ERR_SSL_FEATURE_UNAVAILABLE;', source)
        ota = (ROOT/'src/ota_core.cpp').read_text()
        self.assertIn('mbedtls_ecdsa_read_signature', ota)
        self.assertIn('mbedtls_ecp_check_pubkey', ota)

    def test_classic_rom_scope(self):
        source = (ROOT/'src/rom_format.cpp').read_text()
        self.assertIn('#if defined(BOARD_HAS_PSRAM)', source)
        self.assertIn('#if !defined(CONFIG_IDF_TARGET_ESP32)', source)
        self.assertIn('#error ROM formatting bridge', source)
        self.assertIn('__lock_acquire_recursive', source)
        self.assertIn('__lock_release_recursive', source)
        self.assertIn('syscall_table_ptr_app->_printf_float', source)
        self.assertIn('syscall_table_ptr_pro->_printf_float', source)
        flags = (ROOT/'tools/optimization.py').read_text()
        self.assertNotIn('--specs=nano.specs', flags)
        self.assertIn('-ffunction-sections', flags)
        self.assertIn('-fdata-sections', flags)

    def test_pinned_object_and_source_unchanged(self):
        default = ROOT.parent/'platformio'
        if not default.exists():
            default = Path.home()/'.platformio'
        core = Path(os.environ.get('PLATFORMIO_CORE_DIR', default))
        toolchain = core/'packages/toolchain-xtensa-esp32'
        source = toolchain/'xtensa-esp32-elf/lib/no-rtti/libc_nano.a'
        if not source.exists():
            self.skipTest('Pinned toolchain is not installed in this native-test environment')
        before = hashlib.sha256(source.read_bytes()).digest()
        with tempfile.TemporaryDirectory() as td:
            flags = formatter.link_flags(toolchain, td)
            self.assertIn(hashlib.sha256(Path(flags[0]).read_bytes()).hexdigest(), formatter.EXPECTED_FLOAT_SHA256)
            self.assertEqual(hashlib.sha256(source.read_bytes()).digest(), before)
            old = formatter.EXPECTED_FLOAT_SHA256
            try:
                formatter.EXPECTED_FLOAT_SHA256 = frozenset({'0'*64})
                with self.assertRaisesRegex(RuntimeError, 'Unreviewed ROM'):
                    formatter.link_flags(toolchain, td)
            finally:
                formatter.EXPECTED_FLOAT_SHA256 = old


if __name__ == '__main__':
    unittest.main()

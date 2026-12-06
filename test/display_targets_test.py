"""Guard supported ST7789 variants and the intentional ILI9341 receiver exclusion."""
import configparser
from pathlib import Path
import re
import unittest
ROOT=Path(__file__).resolve().parents[1]
class Targets(unittest.TestCase):
 def setUp(self):
  self.ini=configparser.ConfigParser(interpolation=None);self.ini.read(ROOT/'platformio.ini')
 def test_st7789_targets(self):
  for target in ('cyd','cyd-fast'):
   with self.subTest(target=target):
    flags=self.ini['env:'+target]['build_flags']
    self.assertIn('-DDNSP_RUNTIME_DISPLAY=1',flags)
    header='cyd_user_setup.h'
    self.assertIn(header,flags)
    self.assertEqual('SPI_FREQUENCY=80000000' in flags,target.endswith('-fast'))
    self.assertIn("'"+target+"'",(ROOT/'tools/build_version.py').read_text())
 def test_receiver_controller_and_exclusions(self):
  a=(ROOT/'include/cyd_user_setup.h').read_text()
  self.assertRegex(a,r'#define ST7789_DRIVER')
  self.assertRegex(a,r'#define TFT_RGB_ORDER\s+TFT_BGR')
  for section in self.ini.sections():
   self.assertNotIn('ili9341',section.lower())
  self.assertNotIn('cyd-ili9341',(ROOT/'tools/build_version.py').read_text())
 def test_other_boards_do_not_offer_runtime_toggle(self):
  for name in ('awok','cyd35','phantom'):
   if self.ini.has_section('env:'+name):self.assertNotIn('DNSP_RUNTIME_DISPLAY',self.ini['env:'+name]['build_flags'])
  self.assertIn('defined(DNSP_RUNTIME_DISPLAY)',(ROOT/'src/ui_settings.cpp').read_text())
if __name__=='__main__':unittest.main()

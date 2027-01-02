"""Run with a fake transport. No device, port enumeration or serial package needed."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import check_sd

class Link:
    def __init__(self,lines):
        self.lines=iter(lines)
        self.writes=[]
        self.t=0
    def write(self,data):
        self.writes.append(data)
    def clock(self):
        self.t+=1
        return self.t
    def readline(self,n):
        return next(self.lines,b"")

class ToolTest(unittest.TestCase):
    def test_firmware_keeps_commands(self):
        root=Path(__file__).resolve().parents[1]
        firmware=(root/'include/sd_console.h').read_text()
        parser=(root/'src/clock.cpp').read_text()
        loop=(root/'src/main.cpp').read_text()
        for command in check_sd.COMMANDS.values():
            self.assertIn('"'+command+'"',firmware)
        self.assertIn('SdConsole::request().submit(',parser)
        self.assertIn('if (serviceCardConsole()) return;',loop)
        self.assertIn(check_sd.READY,(root/'src/sd_log.cpp').read_text())

    def run_case(self,mode,lines,code):
        link=Link(lines)
        with patch("builtins.print"):
            result=check_sd.monitor(link,mode,link.clock)
        self.assertEqual(result[0],code,result)
        return link.writes
    def test_readonly(self):
        line=(check_sd.READY+"\r\n").encode()
        self.assertEqual(self.run_case("boot",[line[:10],line[10:]],0),[])
        self.assertEqual(self.run_case("boot",[b"[sd] card mounted: 7680 MB\n"],2),[])
        self.assertEqual(self.run_case("boot",[b"[sd] no card, or it did not answer\n"],1),[])
        self.assertEqual(check_sd.check_log([check_sd.READY,"rst:0x1"])[0],2)
        self.assertEqual(check_sd.check_log([check_sd.READY,"[sd] mounting: heap 1"])[0],2)
    def test_version_lock_and_shutdown(self):
        who=b"[who] board=cyd-fast version=2.4.1\n"
        ok=b"SDTEST PASS - verified\n"
        safe=b"[sd-console] SAFE TO POWER OFF\n"
        self.assertEqual(self.run_case("test_off",[b"",who,who,ok,safe],0),[b"WHO\n",b"SDTEST OFF\n"])
        self.assertEqual(self.run_case("test_off",[b"",who,ok],2),[b"WHO\n",b"SDTEST OFF\n"])
        self.run_case("test_off",[b"",who,b"SDTEST FAIL - read back\n",safe],1)
        self.assertEqual(self.run_case("test",[b"",who,b"rst:0x1\n"],2),[b"WHO\n",b"SDTEST\n"])
        self.assertEqual(self.run_case("status",[b"",who,b"SDSTATUS PASS - root readable\n"],0),[b"WHO\n",b"SDSTATUS\n"])
        for line in [who.replace(b"2.4.1",b"2.4.0"),who.replace(b"cyd-fast",b"other"),b"[security] locked\n"]:
            self.assertEqual(self.run_case("test_off",[b"",line],2),[b"WHO\n"])

if __name__=="__main__":
    unittest.main()

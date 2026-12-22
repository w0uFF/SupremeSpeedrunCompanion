import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from native_speedrun_menu import *

# Authored synthetic menu, not distributed game bytes.
def dummy():
    return b"head\r\n"+b"".join(
        b'Menu_Button {\r\nMenu_Button {\r\nname\t= "'+key+b'";\r\nlocation\t= {360,'+
        str(216+i*48).encode()+b',0};\r\nlabel\t= "dummy";\r\n};\r\n};\r\n'
        for i,key in enumerate(EXPECTED_IDS))

class MenuTests(unittest.TestCase):
    def test_unknown_reference_refused(self):
        with self.assertRaises(ValueError):build_menu(dummy())
    def test_native_id_and_original_actions(self):
        out=build_menu(dummy(),require_reference=False)
        self.assertEqual([x.group(1) for x in BUTTON.finditer(out)],
                         [EXPECTED_IDS[0],SPEEDRUN_ID,*EXPECTED_IDS[1:]])
        self.assertEqual(out.count(b'label\t= "dummy";'),8)
    def test_refuse_duplicate(self):
        with self.assertRaises(ValueError):build_menu(dummy()+BLOCK,require_reference=False)
if __name__=="__main__":unittest.main()

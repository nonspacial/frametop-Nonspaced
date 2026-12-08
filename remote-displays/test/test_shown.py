"""Remote Displays' Shown switch for a display's panel: the user's own hide, run as `ft-layout hide N`
and `show N` (#23), so its joined row closes up and opens back out in VR, and a PC monitor's panel turns
its monitor off while it's hidden and back on when it's shown (ft_hostmonitors.put_away), which a bare
conceal to ft-screens couldn't. Needs PySide6 (the image's python3).

  python3 remote-displays/test/test_shown.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_app_windows import ADDRESS, Base, set_hosts  # noqa: E402


class Shown(Base):
    def test_hiding_and_showing_run_ft_layout(self):
        set_hosts({"name": "PC", "address": ADDRESS, "kind": "vibepollo", "monitors": True, "displays": [
            {"id": "pc-dp2", "client": "frametop-pc-1", "app": "display:DP-2", "size": [1920, 1080], "screen": 101}]})
        self.b.setShown("pc-dp2", False)
        self.b.setShown("pc-dp2", True)
        self.assertEqual(self.ran, [("hide", "101"), ("show", "101")])


if __name__ == "__main__":
    unittest.main()

"""Display Settings' Shown switch for a screen (hidden on its own): the user's own hide, so its joined
row closes up in VR and opens back out when it's shown (#23: ft-screens' `conceal N slide`). HOME is a
temp folder and the ask to ft-screens is recorded, not sent. Needs PySide6 (the image's python3).

  python3 display-settings/tests/test_hidden_screens.py
"""
import os
import sys
import tempfile
import unittest

os.environ["HOME"] = tempfile.mkdtemp(prefix="ft-display-settings-hidden-")
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import ft_display_settings as fds  # noqa: E402
from PySide6.QtGui import QGuiApplication  # noqa: E402

L = fds.ft_layout


class HiddenScreens(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QGuiApplication.instance() or QGuiApplication([])

    def setUp(self):
        layout = L.load_layout()
        layout["screens"] = [{"size": [1920, 1080]}, {"size": [1920, 1080]}]
        L.save_layout(layout)
        self.b = fds.Backend()
        self.b._running = True
        self.asked = []
        self.b._ask_screens = lambda text, then=None: (self.asked.append(text), then and then("ok"))

    def test_hiding_and_showing_slide_the_row(self):
        self.b.setScreenShown(1, False)
        self.assertTrue(L.load_layout()["screens"][1].get("hidden"))
        self.b.setScreenShown(1, True)
        self.assertFalse(L.load_layout()["screens"][1].get("hidden"))
        self.assertEqual(self.asked, ["conceal 2 slide", "reveal 2 slide"])


if __name__ == "__main__":
    unittest.main()

# A virtual PS4 controller, for try.mjs: "down CROSS", "up CROSS", one order per line.
import sys

import vgamepad

pad = vgamepad.VDS4Gamepad()
pad.update()
for line in sys.stdin:
    way, button = line.split()
    press = pad.press_button if way == "down" else pad.release_button
    press(getattr(vgamepad.DS4_BUTTONS, "DS4_BUTTON_" + button))
    pad.update()

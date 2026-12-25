# A virtual Xbox controller, for try.mjs: "down A", "up A", one order per line.
import sys

import vgamepad

pad = vgamepad.VX360Gamepad()
pad.update()
for line in sys.stdin:
    way, button = line.split()
    press = pad.press_button if way == "down" else pad.release_button
    press(getattr(vgamepad.XUSB_BUTTON, "XUSB_GAMEPAD_" + button))
    pad.update()

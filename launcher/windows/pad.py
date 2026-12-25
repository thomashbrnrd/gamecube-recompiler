# A virtual PS4 controller, for try.mjs: "down CROSS", "up CROSS", one order per line.
import sys

import vgamepad

pad = vgamepad.VDS4Gamepad()
pad.update()
for line in sys.stdin:
    way, button = line.split()
    if button.startswith("DPAD"):
        pad.directional_pad(getattr(vgamepad.DS4_DPAD_DIRECTIONS, "DS4_BUTTON_" + (button if way == "down" else "DPAD_NONE")))
    elif button == "PS":
        press = pad.press_special_button if way == "down" else pad.release_special_button
        press(vgamepad.DS4_SPECIAL_BUTTONS.DS4_SPECIAL_BUTTON_PS)
    else:
        press = pad.press_button if way == "down" else pad.release_button
        press(getattr(vgamepad.DS4_BUTTONS, "DS4_BUTTON_" + button))
    pad.update()

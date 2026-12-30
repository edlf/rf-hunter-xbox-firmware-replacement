# PC mode

Run the commands on this page from the main folder of the project.

The dongle always starts in Xbox mode. For use as a controller on a computer, it has to be in PC mode. Holding **Home + A** on the controller for a second does that, and so does this, without the controller:

```powershell
python flash.py mode pc
```

**Home + X** or `python flash.py mode xbox` switches it back, and so does unplugging it. The dongle doesn't remember the mode.

If the dongle has been plugged in for a while, the tool may ask you to unplug it and plug it in again. Windows has no driver for it in Xbox mode and stops passing requests on to it.

## The buttons

Hold both for about a second. They work in every mode:

| Buttons | The dongle becomes |
|---|---|
| **Home + A** | a normal gamepad for the PC |
| **Home + B** | an Xbox 360 controller for the PC, the best choice for most games |
| **Home + X** | an original Xbox controller again |

Nothing else may be pressed, except the d-pad. Home alone does nothing to the mode.

The official firmware uses **Back + A** for the normal gamepad, and holding Home alone for the Xbox 360 controller.

The Xbox 360 controller doesn't work on an Xbox 360 console: that needs a security chip, which the dongle doesn't have.

> **Status:** switching with `flash.py` and with the three button pairs works on one real dongle.

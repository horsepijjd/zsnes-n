# Joypad 1 in the ZSNES-N GUI

Open **Misc > GUI Opns** and press **U** to toggle **Use Joypad1**. The checkbox enables the configured Player 1 bindings. Joypad1 starts in the default mode chosen in [Misc Options](#defaults-in-misc-options), navigation unless you change it. On the default DOS keyboard layout, Select is Right Shift and Start is Enter. Use the pad's **A** (default **X** key) to confirm in navigation mode.

**Select** cycles through navigation, mouse, disabled, then navigation again. Disabled leaves Select listening and restores normal keyboard and physical mouse control. Turn off the checkbox to release Select too. The checkbox is saved in the GUI settings and the defaults below in the configuration file. A mode or keyboard state changed with Select or Start lasts until the program exits.

**Start** switches ordinary GUI keyboard input on or off in navigation and mouse modes. By default, mouse mode starts with keyboard input off to prevent overlapping bindings from also moving menus, entering text, or activating shortcuts, and navigation starts with it on. Misc Options changes both. Physical Escape still works. To type in a text box, press Start to enable the keyboard, then press it again when done. The toggle applies to the main GUI, including its dialogs. Key assignment and separate prompts such as video confirmation still read input directly.

| Player 1 | Default DOS key | Navigation | Mouse |
| --- | --- | --- | --- |
| D-pad | Arrow keys | Move selection | Move pointer |
| A | X | Enter | Left click, hold to drag |
| B | Z | Escape | Right click, including the existing right-click resume option |
| X | S | No pad action | Escape |
| Y | A | No pad action | Hold to move faster |
| L / R | D / C | Page Up / Down | Scroll up / down in the active list |
| Start | Enter | Toggle GUI keyboard | Toggle GUI keyboard |
| Select | Right Shift | Switch to mouse | Disable pad |

Mouse mode takes over the GUI pointer even without a DOS mouse driver. To change video mode, use L/R to move through the list, move the pointer over **Set**, and press and release A. To adjust the sound volume, hold A over the slider and use Left or Right.

## Defaults in Misc Options

**Misc > About > Misc Options** (the ZSNES-N Options window) sets how Joypad1 control starts. The settings are saved with the rest of the configuration (**Misc > Save CFG**) in `zsnes.cfg` (`zsnesw.cfg` on Windows, `~/.zsnes/zsnesl.cfg` on Linux) in every client from 1.37N, on DOS, Windows and Linux.

| Control | Key | Values | Default |
| --- | --- | --- | --- |
| Joypad1 Default Mode: **N**avigation, M**o**use, Disa**b**led | `Joypad1Mode` | 1 navigation, 2 mouse, 0 disabled | 1 |
| Joypad1 Turns Keyboard Off In: Na**v**igation | `Joypad1NavigationNoKeyboard` | 1 keyboard input off when navigation mode starts | 0 |
| Joypad1 Turns Keyboard Off In: Mo**u**se | `Joypad1MouseNoKeyboard` | 1 keyboard input off when mouse mode starts | 1 |

The default mode applies when the program starts with Use Joypad1 ticked, and when you tick it. With Disabled, Select still switches to navigation. The keyboard check boxes apply whenever that mode starts: at start-up, when Use Joypad1 is ticked, and when Select switches to it. Start still toggles keyboard input in either mode. The defaults are the 1.39N1 behavior.

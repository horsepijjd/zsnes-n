# Joypad 1 in the ZSNES-N GUI

Open **Misc > GUI Opns** and press **U** to toggle **Use Joypad1**. The checkbox enables the configured Player 1 bindings. The initial mode is navigation. On the default DOS keyboard layout, Select is Right Shift and Start is Enter. Use the pad's **A** (default **X** key) to confirm in navigation mode.

**Select** cycles through navigation, mouse, disabled, then navigation again. Disabled leaves Select listening and restores normal keyboard and physical mouse control. Turn off the checkbox to release Select too. Only the checkbox is saved. The mode and keyboard toggle last within the running program.

**Start** switches ordinary GUI keyboard input on or off in navigation and mouse modes. Mouse mode starts with keyboard input off to prevent overlapping bindings from also moving menus, entering text, or activating shortcuts. Navigation starts with it on. Physical Escape still works. To type in a text box, press Start to enable the keyboard, then press it again when done. The toggle applies to the main GUI, including its dialogs. Key assignment and separate prompts such as video confirmation still read input directly.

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
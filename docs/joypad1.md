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

## Bottom-of-screen messages

The GUI displays the following notices in the same position for 50 GUI ticks (about 1.4 seconds). The five new strings are grouped in [guipad.inc](../zsnes-1.36/src/gui/guipad.inc).

| Trigger | Message |
| --- | --- |
| Misc > Save CFG (existing) | `CONFIGURATION FILES SAVED.` |
| Select | `JOYPAD1 NAVIGATION MODE.` |
| Select | `JOYPAD1 MOUSE MODE.` |
| Select | `JOYPAD1 DISABLED.` |
| Start | `GUI KEYBOARD ENABLED.` |
| Start | `GUI KEYBOARD DISABLED.` |

The seasonal animation also draws `A GIFT TO YOU IN THE OPTIONS!` at the bottom with its own timer. The inactive network diagnostic in `TestSent` formats two hexadecimal counters.

## Existing in-game wording

Gameplay uses a separate message overlay. These strings come from the assembly handlers that set `Msgptr`. Braces indicate a value filled in at runtime. Some messages depend on the platform or enabled features.

| Action | Wording |
| --- | --- |
| State slot | `STATE SLOT {n} SELECTED` |
| Save | `STATE {n} SAVED.` · `UNABLE TO SAVE.` |
| Load | `STATE {n} LOADED.` · `STATE {n} LOADED/CONVERTED` · `UNABLE TO LOAD STATE {n}.` |
| SRAM | `SRAM DATA SAVED.` · `NO SRAM DATA.` |
| Movies | `MOVIE FINISHED.` · `MUST PLAY WITH SOUND OFF` · `MUST PLAY WITH SOUND ON` |
| Input | `MOUSE/SUPER SCOPE DISABLED` · `MOUSE ENABLED IN PORT 1` · `MOUSE ENABLED IN PORT 2` · `SUPER SCOPE ENABLED` · `LETHAL ENFORCER GUN ENABLED` |
| Autofire | `AUTOFIRE ENABLED.` · `AUTOFIRE DISABLED.` |
| Video | `WINDOWING ENABLED` · `WINDOWING DISABLED` · `OFFSET MODE ENABLED` · `OFFSET MODE DISABLED` · `NEW GFX ENGINE ENABLED` · `NEW GFX ENGINE DISABLED` |
| Layers | `BG{1-4} LAYER ENABLED` · `BG{1-4} LAYER DISABLED` · `SPRITE LAYER ENABLED` · `SPRITE LAYER DISABLED` · `ALL SWITCHES NORMAL` |
| Frame rate | `FRAME SKIP SET TO {n}` · `AUTO FRAMERATE ENABLED` · `NEED AUTO FRAMERATE ON` |
| Graphics errors | `NEED MEMORY FOR GFX ENGINE` · `NEED 320x240 FOR NEW GFX 16B` · `CANNOT USE IN NEW GFX ENGINE.` |
| Sound | `VOLUME LEVEL : {n}` · `SOUND CH {n} ENABLED` · `SOUND CH {n} DISABLED` · `VIBRA16X MODE ENABLED` · `SOUND MUST BE ENABLED.` · `SPC700 STALL DETECTED.` |
| Capture | `SEARCHING FOR SONG START.` · `ESC TERMINATED SEARCH.` · `.SPC FILE SAVED.` · `BUFFER SAVED AS SOUNDDMP.RAW` |
| Cartridge | `{title} TYPE:{type} CHSUM:{status}` · `IPS PATCHED.` · `IPS IS CORRUPT.` |
| Data and memory | `DECOMPRESSED PACK NOT FOUND` · `INDEX DATA NOT FOUND` · `OUT OF MEMORY.` · `ROM IS TOO BIG.` |

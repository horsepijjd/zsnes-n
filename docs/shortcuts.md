# Shortcuts for ZSNES-N additions

Press the underlined letter in the active dialog. The shortcuts below apply only to the indicated dialogs. You can type normally in network text fields.

With [Use Joypad1](joypad1.md) active, **Start** toggles ordinary keyboard input. In mouse mode, press Start once to enable these shortcuts. When Start is bound to Enter, use the pad's A button to confirm in navigation mode.

## GUI options and About

| Where | Keys |
| --- | --- |
| Misc > GUI Opns | **I** Fire Effect, **P** Old Netplay UI |
| Misc > About | **M** Misc Options, **E** Encryption, **C** Connection Info |
| Misc > About > Misc Options | **S** Santa, **F** April Fools, **R** ROM Xfer, **I** Show Internet Netplay, **M** Show Modem Netplay, **X** Show IPX Netplay, **D** Don't Use DirectX (Windows), **A** Don't Autodetect Sound (DOS), Joypad1 default mode **N** Navigation, **O** Mouse, **B** Disabled, keyboard off in **V** Navigation, **U** Mouse |

In GUI Opns, **F** keeps its original 1.36 assignment to Filtered GUI. Santa and April Fools each cycle through Auto, On and Off. Old Netplay UI and ROM Xfer are available from 1.38N. The [Misc Options window](win32s/README.md#zsnes-n-options-all-platforms) (titled ZSNES-N Options) holds the choices that were in the About box and the [Joypad1 defaults](joypad1.md#defaults-in-misc-options). Encryption and Connection Info are available from 1.39N.

## Public lobby and directory

| Where | Keys |
| --- | --- |
| Server directory | **W** Waiting or **S** Servers, **C** Connect, **R** Refresh, **L** Close |
| Game information | **B** Back |
| Nickname prompt | **Enter** submits a nickname |
| Public room list | **Tab** switches between chat and list. With the list selected, **Enter** joins a room. |

## Encryption

| Control | Keys |
| --- | --- |
| Mode | **O** Off, **A** All, **D** Data |
| Checkboxes | **F** Force Encryption, **Z** Use ZSNES.PEM, **V** Verify Certificates |
| Platform checkbox | **R** Require RNG Warmup on DOS, **C** Use CACERT.PEM on Windows or Linux |
| CA update | **M** Monthly, **W** Weekly, **N** Manual, **L** Download CACERT.PEM |
| Key Exchange / Ciphers | **K** opens the list. **Up / Down** or **1** through **9** select a row. **A** Allow, **P** Prefer, **D** Disallow apply to the marked row. |

## Sound output (DOS)

| Where | Keys |
| --- | --- |
| Config > Sound | **Up / Down** move through the OUTPUT list, **T** SET, **O** CONFIG |
| Device settings | **1** through **6** step the value in that row, **D** DETECT, **R** the second button (USE BLASTER, AUTO and so on) |

On DOS from 1.37N, **F** no longer toggles Force 8-bit in the Sound window. The option is in the Sound Blaster settings.

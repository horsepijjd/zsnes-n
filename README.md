# ZSNES-N

32-bit x86 ZSNES with enhanced netplay and cartridge support. See the version guides for features and build commands. [1.39N](zsnes-1.39N/README.md) · [1.38N](zsnes-1.38N/README.md) · [1.37N](zsnes-1.37N/README.md) · [GUI shortcuts](docs/shortcuts.md) · [License](LICENSE) · [Upstream authors](zsnes-1.36/authors.txt)

Release **1.39N2** adds DOS [sound output](DOS.md#sound-output) through PCI sound cards, the PC speaker, LPT DACs, the Gravis Ultrasound and the Windows Sound System, with per-device settings and detection in the Sound window. 1.39N1 added [Joypad 1 mouse controls](docs/joypad1.md) and underlined shortcuts for newer dialogs. The DOS, Windows and Linux packages each include 1.37N, 1.38N and 1.39N clients. The Windows package is now the [Win32s build](docs/win32s/README.md): it uses DirectX when it is there and GDI or WinG, waveOut and the Windows joystick API otherwise, from Windows 11 back to Windows 95 RTM, Windows NT 3.1, Windows 3.1 with Win32s and WinOS/2, with IPX and modem netplay. Misc > About > Misc Options chooses which netplay kinds the menu shows on every platform (with none, the menu is the 1.51 one) and how [Joypad 1 control](docs/joypad1.md#defaults-in-misc-options) starts; Linux has IPX and modem netplay too. Their netplay versions and About labels stay the same.

The Windows build of 1.39N cannot download CA updates, but uses a `CACERT.PEM` placed beside it instead of its built-in snapshot; the windows-x86-modern package keeps the MSVC client that can download. Extract the version you want to a writable directory, then open its executable. ZLinker hosts ZSNES rooms, and the Rust ZBattle II directory lists ZSNES and VirtuaNES-K games. The Windows archives also include the optional `zsnes://` link registration script for 1.38N.

The source release includes DOS build scripts for 1.37N through 1.39N, DOSBox-X tests, and instructions for using Internet, IPX and modem netplay. [DOS build inputs and local ZIP packaging](DOS.md)

## Screenshots

**Waiting games**

![ZSNES-N waiting games browser with details for the selected room](docs/screenshots/waiting-games.png)

**Server browser**

![ZSNES-N server browser with player capacity and total games for the selected server](docs/screenshots/server-browser.png)

**ROM transfer**

![Separate ZSNES-N ROM Transfer dialog showing a guest receiving the cartridge](docs/screenshots/rom-transfer.png)

## Testing

Run `./linux-testing/test.sh` for the Linux or WSLg GUI suite. It uses sibling server checkouts, builds missing executables once, and saves screenshots. Use `--no-build` to require existing binaries. [Linux testing quick start](linux-testing/README.md)

Use `sh test-linux.sh --gui --emulator-only` to run the prebuilt SDL clients under Linux or WSLg. With prebuilt ZLinker and ZBattle II beside ZSNES-N, `sh test-linux.sh --gui` also exercises the lobby and waiting-game browser. [Linux GUI test guide](zsnes-1.37N/LINUX-GUI.md)

On Linux, run `sh test-linux.sh --emulator-only` for the client builds and native tests. Place the `zlinker-rs` and `ZBattle-II` checkouts beside this checkout and run `sh test-linux.sh` for the integrated server tests. Use `ZLINKER_RS_DIR` and `ZBATTLE_II_DIR` to use other paths.

On an interactive Windows desktop, build both Windows clients in an x86 MSVC developer shell and run `.\zsnes-1.37N\test-windows.ps1 -ScreenshotDir screenshots` with Python 3 and Rust on `PATH`. The desktop suite tests the room selector, directory details, ROM transfer and progress bar, and multiplayer across TCP and UDP.

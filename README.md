# ZSNES-N

32-bit x86 ZSNES with enhanced netplay and cartridge support. See the [1.37N guide](zsnes-1.37N/README.md) and [1.38N guide](zsnes-1.38N/README.md) for features and build commands. [License](LICENSE) · [Upstream authors](zsnes-1.36/authors.txt)

The Windows archives include separate 1.37N and 1.38N executables. Extract the version you want to a writable directory, then open its executable. ZLinker hosts ZSNES rooms, and the Rust ZBattle II directory lists ZSNES and VirtuaNES-K games. The 1.38N Windows archive also includes the optional `zsnes://` link registration script.

The source release includes DOS build scripts for 1.37N and 1.38N, DOSBox-X tests, and instructions for using Internet, IPX and modem netplay. See the [DOS guide](DOS.md) for the external build inputs and local ZIP packaging.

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

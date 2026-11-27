# ZSNES-N

32-bit x86 ZSNES with enhanced netplay and cartridge support. See the [1.37N guide](zsnes-1.37N/README.md) and [1.38N guide](zsnes-1.38N/README.md) for features and build commands. [License](LICENSE) · [Upstream authors](zsnes-1.36/authors.txt)

## Testing

On Linux, run `sh test-linux.sh --emulator-only` for the client builds and native tests. Place the `zlinker-rs` and `ZBattle-II` checkouts beside this checkout and run `sh test-linux.sh` for the integrated server tests. Use `ZLINKER_RS_DIR` and `ZBATTLE_II_DIR` to use other paths.

On an interactive Windows desktop, build both Windows clients in an x86 MSVC developer shell and run `.\zsnes-1.37N\test-windows.ps1 -ScreenshotDir screenshots` with Python 3 and Rust on `PATH`. The desktop suite tests the room selector, directory details, ROM transfer and progress bar, and multiplayer across TCP and UDP.

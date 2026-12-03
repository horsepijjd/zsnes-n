# Test the Linux and WSL GUI

The GUI suite runs existing executables. Build 1.37N and 1.38N once if you need fresh clients. Use the regular SDL build for its default video-mode numbering.

```sh
sh zsnes-1.37N/build-linux.sh 137
sh zsnes-1.37N/build-linux.sh 138
```

The tester needs Python 3, `xdotool`, `xwd` from `x11-apps`, and ImageMagick. For a headless run install `xvfb` and `xauth` as well.

```sh
sudo apt-get install python3 xdotool x11-apps imagemagick xvfb xauth
sh test-linux.sh --gui --emulator-only
```

Run from the Linux shell inside WSL if using WSLg. The script uses the existing X11 display when `DISPLAY` is set. A test-only shared library delivers keyboard and mouse events directly to each emulator's SDL event loop, so the windows can run without keyboard focus. The tester builds that library once with `sh zsnes-1.37N/build-test-input.sh` and caches it. With no display, the wrapper starts Xvfb automatically. To run headlessly while a desktop is available, run `xvfb-run -a -s '-screen 0 1280x960x24' sh test-linux.sh --gui --emulator-only`.

The video checks run after netplay when the suite includes both. They start each client in 2× and 3× windowed modes, verify the client area dimensions, and save a PNG for each check. The temporary test profile contains `tests/gui-acknowledged.dat`, the factory GUI settings from `GUIRAdd` through `FirstTimeData` with only the last byte set to one. This starts the tests directly at the menu. It writes client-area PNGs under `screenshots/linux`. Set `ZSNES_SCREENSHOTS` to change that destination. The tester uses the dummy SDL audio driver and detects older clients before opening the display.

## Include netplay

With prebuilt ZLinker and the ZBattle II checkout beside ZSNES-N, run the complete GUI suite. Automatic directory publication uses `curl`.

```sh
sh test-linux.sh --gui
```

The suite verifies the public lobby, the switch to Old Netplay UI and back, room list and keyboard join over TCP, a UDP link, and both ZBattle II lists, selected-game details and handoff. It enables ROM XFER in About and checks the separate progress dialog during an in-memory transfer. Use `ZLINKER_RS_DIR`, `ZLINKER_SERVER` and `ZBATTLE_II_DIR` for other locations. Use `ZSNES137_CLIENT` and `ZSNES138_CLIENT` to use different emulator builds.

ZLinker's operator roster confirms the handshake before the tester types the nickname into SDL. The tester then checks that the server accepted that nickname. A failure saves a screenshot with `-connection` or `-input` in its name so the two stages can be diagnosed independently.

To run against just a 1.38N build, or to choose the clients and features explicitly, call the tester directly.

```sh
python3 -B zsnes-1.37N/test-linux-gui.py \
    --client zsnes-1.38N/zsnes138n-linux \
    --server ../zlinker-rs/target/release/zlinker-rs \
    --directory ../ZBattle-II/zbattle.py \
    --screenshots screenshots/linux
```

Omit `--server` and `--directory` for a video-only run. Use `--first-integer-mode 17` with a client built with the legacy OpenGL modes. Use `sh test-linux.sh --no-build` for CLI startup and server integration checks without building the emulators or servers. Add `--emulator-only` to check only the two SDL executables.

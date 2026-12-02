#!/usr/bin/env python3
"""Exercise prebuilt ZSNES-N SDL clients on an X11 display, including WSLg."""

import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
from urllib.request import urlopen


ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "zsnes-1.36" / "src"
TEST_FILES = ROOT / "zsnes-1.37N/tests"
KEY_DOWN, KEY_UP, MOUSE_MOVE, MOUSE_DOWN, MOUSE_UP = range(1, 6)
KEY_SCANS = {" ": 65, "/": 61, "\r": 36, "\x1b": 9}
for row, start in (("1234567890", 10), ("qwertyuiop", 24), ("asdfghjkl", 38), ("zxcvbnm", 52)):
    KEY_SCANS.update(zip(row, range(start, start + len(row))))


def wait_for(action, description, seconds=12):
    limit = time.monotonic() + seconds
    while time.monotonic() < limit:
        result = action()
        if result:
            return result
        time.sleep(0.08)
    raise AssertionError(description)


def gui_font():
    data = (SOURCE / "gui/gui.asm").read_text(encoding="latin1").split("NEWSYM GUIFontData", 1)[1]
    rows = [0] * 5 + [int(row, 2) >> 3 for row in re.findall(r"^\s*db ([01]{8})b", data, re.M)]
    table = (SOURCE / "video/procvid.asm").read_text(encoding="latin1").split("NEWSYM ASCII2Font", 1)[1]
    indices = [int(value, 16) for value in re.findall(r"([0-9A-F]{2})h", table.split("NEWSYM", 1)[0])]
    return {chr(c): rows[5*indices[c]:5*indices[c]+5] for c in range(32, 96)}


def emulator_windows():
    search = subprocess.run(
        ["xdotool", "search", "--onlyvisible", "--name", "^ZSNES 1[.]3[78]N"],
        stdout=subprocess.PIPE, text=True, timeout=5,
    )
    return set(search.stdout.split())


class Window:
    def __init__(self, window_id, font, evidence, convert, input_fd, ack_fd):
        self.id = window_id
        self.font = font
        self.evidence = evidence
        self.convert = convert
        self.input = input_fd
        self.ack = ack_fd
        self.width = self.height = 0

    def dump(self):
        data = subprocess.check_output(["xwd", "-silent", "-nobdrs", "-id", self.id], timeout=5)
        self.width, self.height = struct.unpack_from(">II", data, 16)
        return data

    def capture(self, name):
        if self.evidence:
            image = self.evidence / (name + ".png")
            subprocess.run([self.convert, "xwd:-", str(image)], input=self.dump(), check=True, timeout=5)

    def matches(self, x, y, text, *, shaded=False):
        data = self.dump()
        pixels = subprocess.run(
            [self.convert, "xwd:-", "-alpha", "off", "-depth", "8", "rgb:-"],
            input=data, stdout=subprocess.PIPE, check=True, timeout=5,
        ).stdout

        def color(px, py):
            offset = (py*self.height//224*self.width + px*self.width//256)*3
            return pixels[offset:offset+3]

        cells = [(x+6*i+j, y+k, bool(bits & (16 >> j)))
                 for i, ch in enumerate(text)
                 for k, bits in enumerate(self.font[ch])
                 for j in range(5)]
        if shaded:
            # The startup font uses a gray gradient and a darker drop shadow.
            foreground = min(sum(color(px, py)) for px, py, lit in cells if lit)
            background = max(sum(color(px, py)) for px, py, lit in cells if not lit)
            return foreground > background
        fg = next(color(px, py) for px, py, lit in cells if lit)
        return all((color(px, py) == fg) == lit for px, py, lit in cells)

    def click(self, x, y):
        self.dump()
        px = (2*x + 1)*self.width//512
        py = (2*y + 1)*self.height//448
        self.event(MOUSE_MOVE, px, py)
        self.event(MOUSE_DOWN, px, py)
        time.sleep(0.12)
        self.event(MOUSE_UP, px, py)
        time.sleep(0.12)

    def key(self, *keys):
        for key in keys:
            char = {"space": " ", "slash": "/", "Return": "\r", "Escape": "\x1b"}.get(key, key)
            self.event(KEY_DOWN, ord(char), KEY_SCANS[char])
            time.sleep(0.12)
            self.event(KEY_UP, ord(char), KEY_SCANS[char])

    def event(self, action, first, second):
        os.write(self.input, struct.pack("=iii", action, first, second))
        if not select.select([self.ack], [], [], 5)[0] or os.read(self.ack, 1) != b"K":
            raise RuntimeError("The emulator did not receive the SDL test input")

    def type_line(self, text):
        keys = {" ": "space", "/": "slash"}
        self.key(*(keys.get(ch, ch.lower()) for ch in text), "Return")


def run_child(stack, command, work, env=None, **options):
    process = subprocess.Popen(command, cwd=work, env=env, stdout=subprocess.PIPE,
                               stderr=subprocess.DEVNULL, **options)

    def stop():
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        process.stdout.close()

    stack.callback(stop)
    return process


def line(process, prefix):
    message = process.stdout.readline().decode(errors="replace").strip()
    if not message.startswith(prefix):
        raise RuntimeError("Expected startup message from " + prefix)
    return message


def open_window(stack, exe, work, mode, font, evidence, convert, link=None):
    home = work / ("profile-" + str(len(list(work.iterdir()))))
    config = home / ".zsnes"
    config.mkdir(parents=True)
    (config / "zsnesl.cfg").write_text("VideoModeLin = {}\n".format(mode))
    shutil.copyfile(TEST_FILES / "gui-acknowledged.dat", config / "zguicfgl.dat")
    (home / "sdl-test-input.so").symlink_to(TEST_FILES / "sdl-test-input.so")
    env = dict(os.environ, HOME=str(home), SDL_VIDEODRIVER="x11", SDL_AUDIODRIVER="dummy",
               ZSNES_SANTA="off", ZSNES_APRIL_FOOLS="off", LD_PRELOAD="./sdl-test-input.so")
    before = emulator_windows()
    with ExitStack() as child_pipes:
        reader, writer = os.pipe()
        child_pipes.callback(os.close, reader)
        stack.callback(os.close, writer)
        ack_reader, ack_writer = os.pipe()
        child_pipes.callback(os.close, ack_writer)
        stack.callback(os.close, ack_reader)
        os.set_blocking(reader, False)
        env.update(ZSNES_TEST_INPUT_FD=str(reader), ZSNES_TEST_ACK_FD=str(ack_writer))
        client = run_child(stack, [str(exe), link] if link else [str(exe), "-v", str(mode)],
                           home, env, pass_fds=(reader, ack_writer))

    def new_window():
        if client.poll() is not None:
            raise RuntimeError("The prebuilt SDL emulator exited before creating a window")
        appeared = emulator_windows() - before
        return min(appeared, key=int) if appeared else None

    return Window(wait_for(new_window, "SDL emulator window"), font, evidence, convert, writer, ack_reader)


def check_video(args, work, font, convert):
    for exe, version in ((args.client137, "137"), (args.client, "138")):
        if exe is None:
            continue
        with ExitStack() as stack:
            window = open_window(stack, exe, work, args.first_integer_mode, font, args.screenshots, convert)

            def sized():
                window.dump()
                return (window.width, window.height) == (768, 672)

            wait_for(sized, "3x integer window for " + version)

            # Confirm SDL is pumping events without depending on the first paint.
            window.event(MOUSE_MOVE, 0, 0)
            window.capture("startup-menu-" + version)
            window.click(70, 8)
            window.click(75, 112)
            try:
                wait_for(lambda: window.matches(60, 50, "3X INTEGER WIN"),
                         "integer preset in Video Config for " + version)
            except AssertionError:
                window.capture("video-config-stalled-" + version)
                if any(window.matches(55, 149, prompt, shaded=True)
                       for prompt in ('PRESS "Z" TO CONTINUE.', "PRESS Z OR ENTER.")):
                    raise AssertionError("The emulator ignored the supplied GUI profile") from None
                raise
            window.capture("video-integer-" + version)
            print("PASS {} SDL window and Video Config at 3x".format(version), flush=True)


def receive_until(sock, marker):
    data = bytearray()
    while marker not in data:
        received = sock.recv(8192)
        if not received:
            raise RuntimeError("Fixture server disconnected")
        data.extend(received)
    return data


def query(sock, command, marker):
    sock.sendall(b"\x02OBS>" + command + b"\0")
    return receive_until(sock, marker)


def in_room(window):
    return window.matches(11, 150, "PLAYER SELECT") or window.matches(36, 160, "PLAYER SELECT")


def name_public_client(window, name):
    wait_for(lambda: window.matches(12, 90, "GAME"), "public lobby nickname entry")
    window.type_line("/NICK " + name)


def toggle_old_lobby(window):
    window.click(208, 8)
    window.click(206, 31)
    row = wait_for(lambda: next((y for y in (87, 97)
                                 if window.matches(147, y, "OLD NETPLAY UI")), None),
                   "Old Netplay UI setting")
    window.click(136, row + 1)
    window.click(245, row - 64)


def check_rom_transfer(window, observer, work):
    window.click(208, 8)
    window.click(206, 82)
    left, top = wait_for(lambda: next(((x, y) for x, y in ((50, 20), (80, 70))
                                      if window.matches(x + 90, y + 65, "ROM XFER")), None),
                         "ROM XFER controls in About")
    window.click(left + 161, top + 67)
    window.capture("about-rom-xfer")
    window.click(left + 184, top + 4)
    wait_for(lambda: in_room(window), "room controls after enabling ROM XFER")

    # Use a generated LoROM and a real public room. Wait for the guest's
    # acknowledgment before sending each successive block.
    name = "gui-fixture.sfc"
    rom = bytearray(32768)
    rom[:2] = b"\x80\xfe"
    rom[0x7fc0:0x7fd5] = b"GUI TRANSFER FIXTURE "
    rom[0x7fd5:0x7fdc] = bytes((0x20, 0, 5, 0, 1, 0, 0))
    rom[0x7fdc:0x7fe0] = b"\xff\xff\0\0"
    rom[0x7ffc:0x7ffe] = b"\0\x80"
    observer.sendall(b"\x3a\x02\0C\x01\x0a" + name.encode("ascii") + b"\0")
    for offset in range(0, len(rom), 1024):
        request = b"\x3a\x06\0Q\x01" + struct.pack("<I", offset)
        receive_until(observer, request)
        if offset == 8192:
            wait_for(lambda: window.matches(54, 86, "ROM TRANSFER")
                     and window.matches(57, 99, "RECEIVING ROM"), "ROM transfer dialog")
            window.capture("rom-transfer-receiving")
        block = b"D\x01" + struct.pack("<II", offset, len(rom)) + rom[offset:offset+1024]
        observer.sendall(b"\x3a" + struct.pack("<H", len(block)) + block)
    receive_until(observer, b"\x0b")
    assert not any(work.rglob(name)), "Received cartridge was written to disk"
    print("PASS About ROM XFER opt-in, progress dialog and in-memory cartridge receipt", flush=True)


def check_netplay(args, work, font, convert):
    with ExitStack() as stack:
        config = work / "zlinker.conf"
        directory_port = None
        publication = ""
        if args.directory:
            directory_config = work / "directory.json"
            directory_config.write_text('{"netplay_port":0}')
            directory = run_child(stack, [sys.executable, "-B", str(args.directory), "--port", "0",
                                          "--config", str(directory_config)], work)
            url = line(directory, "ZBattle II listening").split()[-1]
            directory_port = int(line(directory, "Netplay port").split()[-1])
            publication = "master_name=GUI FIXTURE\nmaster_url=" + url + "/heartbeat\n"
        config.write_text("require_rom=false\nrom_transfer=all\n" + publication)
        server = run_child(stack, [str(args.server), "--bind", "127.0.0.1:0", "--config", str(config)], work)
        port = int(line(server, "ZLinker listening").split()[3].rsplit(":", 1)[1])
        observer = stack.enter_context(socket.create_connection(("127.0.0.1", port), timeout=5))
        observer.sendall(b"ID\xde138n\x01FOBS\0")
        query(observer, b"/CREATE GUI TEST", b"CREATED #0")
        lobby = f"zsnes://127.0.0.1:{port}"
        with ExitStack() as client:
            window = open_window(client, args.client, work, 2, font, args.screenshots, convert, lobby)
            name_public_client(window, "GUITCP")
            wait_for(lambda: window.matches(7, 22, "CONNECTED TO"), "public TCP lobby")
            wait_for(lambda: window.matches(12, 100, "GUI TEST"), "public waiting room")
            window.capture("public-lobby-tcp")
            toggle_old_lobby(window)
            wait_for(lambda: window.matches(7, 22, "CONNECTED TO")
                     and not window.matches(12, 100, "GUI TEST"), "chat-only netplay layout")
            window.capture("public-lobby-old-ui")
            toggle_old_lobby(window)
            wait_for(lambda: window.matches(12, 100, "GUI TEST"), "room selector restored")
            window.click(23, 102)
            window.key("Return")
            wait_for(lambda: in_room(window), "room joined from the public selector")
            window.capture("public-room-tcp")
        print("PASS public lobby, room list and keyboard join over TCP", flush=True)

        with ExitStack() as client:
            window = open_window(client, args.client, work, 2, font, args.screenshots, convert, lobby + "/game/0/udp")
            name_public_client(window, "GUIUDP")
            wait_for(lambda: in_room(window), "room joined from the UDP link")
            window.capture("public-room-udp")
        print("PASS room opened through a UDP link", flush=True)

        if directory_port:
            def published():
                with urlopen(url + "/api/v1/games", timeout=4) as response:
                    return json.load(response)

            wait_for(published, "ZBattle II fixture publication")
            with ExitStack() as client:
                window = open_window(client, args.client, work, 2, font, args.screenshots, convert,
                                     f"zsnes://127.0.0.1:{directory_port}")
                wait_for(lambda: window.matches(7, 22, "SERVERS"), "ZBattle II server list")
                wait_for(lambda: window.matches(12, 44, "GUI FIXTURE"), "published server row")
                window.capture("directory-servers")
                window.click(35, 206)
                wait_for(lambda: window.matches(7, 22, "WAITING GAMES"), "ZBattle II waiting-games view")
                wait_for(lambda: window.matches(12, 44, "GUI TEST"), "published waiting-game row")
                window.click(25, 46)
                wait_for(lambda: window.matches(12, 166, "GAME #0 GUI TEST"), "waiting-game details")
                window.capture("directory-waiting-game")
                window.key("Return")
                name_public_client(window, "GUIDIR")
                wait_for(lambda: in_room(window), "directory handoff to game")
                window.capture("directory-joined")
            print("PASS ZBattle II server and game lists, details and handoff", flush=True)

        with ExitStack() as client:
            window = open_window(client, args.client, work, 2, font, args.screenshots, convert, lobby + "/game/0")
            name_public_client(window, "GUIROM")
            wait_for(lambda: in_room(window), "TCP room for ROM transfer")
            check_rom_transfer(window, observer, work)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--client", type=Path, default=ROOT / "zsnes-1.38N/zsnes138n-linux")
    parser.add_argument("--client137", type=Path, help="also test a prebuilt 1.37N executable")
    parser.add_argument("--first-integer-mode", type=int, default=4, help="use 17 if built with OpenGL")
    parser.add_argument("--server", type=Path, help="prebuilt public zlinker-rs binary")
    parser.add_argument("--directory", type=Path, help="zbattle.py from the ZBattle II checkout")
    parser.add_argument("--screenshots", type=Path, help="save PNGs of the test windows")
    args = parser.parse_args()
    if args.directory and not args.server:
        parser.error("--directory requires --server")
    for name in ("client", "client137", "server", "directory"):
        path = getattr(args, name)
        if path:
            if not path.is_file():
                parser.error("Missing " + name + " file. Select a prebuilt client or server.")
            setattr(args, name, path.resolve())
    for path, version in ((args.client137, "137"), (args.client, "138")):
        if path:
            binary = path.read_bytes()
            if b"3X INTEGER WIN" not in binary or (version == "138" and b"ROM TRANSFER\0" not in binary):
                parser.error(f"{path.name} is missing the current Linux GUI fixes. "
                             f"Build it once with sh zsnes-1.37N/build-linux.sh {version}.")
    if not os.environ.get("DISPLAY"):
        parser.error("An X11 display is required. Use WSLg or run this command under xvfb-run.")
    convert = shutil.which("magick") or shutil.which("convert")
    if not convert or not shutil.which("xdotool") or not shutil.which("xwd"):
        parser.error("Install xdotool, xwd and ImageMagick to find and capture the SDL windows.")
    input_shim = TEST_FILES / "sdl-test-input.so"
    if not input_shim.is_file() or input_shim.stat().st_mtime < input_shim.with_suffix(".c").stat().st_mtime:
        if os.environ.get("ZSNES_TEST_NO_BUILD") == "1":
            parser.error("Missing or older SDL input helper. Run sh zsnes-1.37N/build-test-input.sh once.")
        print("Building the SDL test input helper", flush=True)
        subprocess.run(["sh", str(ROOT / "zsnes-1.37N/build-test-input.sh")], check=True)
    if args.screenshots:
        args.screenshots = args.screenshots.resolve()
        args.screenshots.mkdir(parents=True, exist_ok=True)
    font = gui_font()
    with tempfile.TemporaryDirectory(prefix="zsnes-gui-") as folder:
        work = Path(folder)
        check_video(args, work, font, convert)
        if args.server:
            check_netplay(args, work, font, convert)


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Exercise prebuilt ZSNES-N SDL clients on an X11 display, including WSLg."""

import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
from queue import Empty, Queue
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
from threading import Thread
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
        ["xdotool", "search", "--onlyvisible", "--name", "^ZSNES 1[.]3[789]N"],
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

    def matches(self, x, y, text):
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
        fg_x, fg_y = next((px, py) for px, py, lit in cells if lit)
        # The SDL blitter and the Windows reference captures can differ by one raster line.
        for shift in (0, -1, 1):
            if not 0 <= y + shift <= 219:
                continue
            fg = color(fg_x, fg_y + shift)
            if all((color(px, py + shift) == fg) == lit for px, py, lit in cells):
                return True
        return False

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
        if process.stdin:
            process.stdin.close()

    stack.callback(stop)
    return process


def line(process, prefix):
    message = process.stdout.readline().decode(errors="replace").strip()
    if not message.startswith(prefix):
        raise RuntimeError("Expected startup message from " + prefix)
    return message


def open_window(stack, exe, work, mode, font, evidence, convert, link=None, cfg=""):
    home = work / ("profile-" + str(len(list(work.iterdir()))))
    config = home / ".zsnes"
    config.mkdir(parents=True)
    # zsnes.cfg lines end at a carriage return (cfgload.asm ignores line feeds).
    (config / "zsnesl.cfg").write_bytes("VideoModeLin = {}\n{}".format(mode, cfg).replace("\n", "\r\n").encode())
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


def bright(window, x0, y0, x1, y1):
    """Light-grey or white pixels (menu text) in a GUI rectangle."""
    pixels = subprocess.run([window.convert, "xwd:-", "-alpha", "off", "-depth", "8", "rgb:-"],
                            input=window.dump(), stdout=subprocess.PIPE, check=True, timeout=5).stdout
    count = 0
    for y in range(y0, y1):
        for x in range(x0, x1):
            offset = (y*window.height//224*window.width + x*window.width//256)*3
            if min(pixels[offset:offset+3]) > 150:
                count += 1
    return count

def menu_text(window, x0, y0, x1, y1):
    """Pixels of greyed-out (dark grey, up to 189) and of normal (light, from 210) menu text in a rectangle."""
    pixels = subprocess.run([window.convert, "xwd:-", "-alpha", "off", "-depth", "8", "rgb:-"],
                            input=window.dump(), stdout=subprocess.PIPE, check=True, timeout=5).stdout
    grey = light = 0
    for y in range(y0, y1):
        for x in range(x0, x1):
            offset = (y*window.height//224*window.width + x*window.width//256)*3
            r, g, b = pixels[offset:offset+3]
            if min(r, g, b) > 210:
                light += 1
            elif 110 <= min(r, g, b) and max(r, g, b) <= 200 and max(r, g, b) - min(r, g, b) < 20:
                grey += 1
    return grey, light


def near(window, x, y, text):
    """Text within two GUI pixels of x, y."""
    return any(window.matches(x + dx, y + dy, text) for dy in (0, -1, 1, -2, 2) for dx in (0, 1, -1, 2, -2))


def check_noptions(args, work, font, convert):
    """Misc > About > MISC OPTIONS: Linux lists only Internet netplay until Show IPX Netplay is ticked;
    IPX then reports that the kernel has no IPX and no IPXNET server is set."""
    with ExitStack() as stack:
        window = open_window(stack, args.client, work, 2, font, args.screenshots, convert)
        window.click(165, 8)
        window.capture("noptions-default-menu")
        wait_for(lambda: bright(window, 141, 29, 170, 37) == 0,
                 "Internet as the only default netplay kind")
        window.click(165, 8)
        window.click(208, 8)
        window.click(206, 82)
        window.click(175, 39)
        window.capture("noptions-linux-open")
        wait_for(lambda: near(window, 51, 96, "SHOW INTERNET NETPLAY") and near(window, 51, 120, "SHOW IPX NETPLAY"),
                 "Misc Options check boxes")
        wait_for(lambda: near(window, 38, 132, "JOYPAD1 DEFAULT MODE") and near(window, 49, 142, "NAVIGATION")
                 and near(window, 38, 156, "JOYPAD1 TURNS KEYBOARD OFF IN"), "Joypad1 rows in Misc Options")
        window.click(41, 121)
        window.capture("noptions-linux")
        window.click(165, 8)
        window.capture("noptions-netmenu")
        wait_for(lambda: bright(window, 141, 29, 170, 37) > 20, "IPX in the NETPLAY menu")
        window.click(150, 32)
        window.capture("noptions-ipx-warning")
        window.click(100, 83)
        time.sleep(2)
        window.capture("noptions-ipx-absent")
        window.click(208, 8)
        window.click(206, 62)    # Misc > Save CFG
        time.sleep(1)
    config = next(work.rglob("zsnesl.cfg"))
    if "ShowIPXNetplay = 1" not in config.read_text():
        raise AssertionError("Show IPX Netplay was not saved in zsnesl.cfg")
    print("PASS Misc Options: netplay kinds, NETPLAY menu, saved setting", flush=True)

def check_netmenu_none(args, work, font, convert):
    """With no netplay kinds shown, the NETPLAY menu is ZSNES 1.51's: one greyed-out INTERNET row that
    does nothing when chosen. One kind shows one bright row."""
    cfg = "ShowInternetNetplay = 0\nShowModemNetplay = 0\nShowIPXNetplay = 0\n"
    with ExitStack() as stack:
        window = open_window(stack, args.client, work, 2, font, args.screenshots, convert, cfg=cfg)
        window.click(165, 8)
        time.sleep(0.5)
        window.capture("netplay-menu-none")
        # INTERNET is 8 characters (48 pixels): greyed-out text there, no light text, no second row.
        wait_for(lambda: menu_text(window, 141, 18, 190, 25)[0] > 40, "greyed-out INTERNET row in the NETPLAY menu")
        if menu_text(window, 141, 18, 200, 25)[1] or bright(window, 141, 29, 170, 37):
            raise AssertionError("The INTERNET row is not greyed out, or there is a second row")
        window.click(150, 22)      # choosing it opens nothing
        time.sleep(0.5)
        window.capture("netplay-menu-none-chosen")
        if near(window, 51, 96, "SHOW INTERNET NETPLAY") or bright(window, 30, 60, 220, 120) > 200:
            raise AssertionError("The greyed-out INTERNET row opened a window")
    with ExitStack() as stack:
        window = open_window(stack, args.client, work, 2, font, args.screenshots, convert,
                             cfg="ShowInternetNetplay = 0\nShowModemNetplay = 1\nShowIPXNetplay = 0\n")
        window.click(165, 8)
        wait_for(lambda: menu_text(window, 141, 18, 172, 25)[1] > 20 and not menu_text(window, 172, 18, 200, 25)[1],
                 "MODEM as the only row, not greyed out")
        if bright(window, 141, 29, 170, 37):
            raise AssertionError("A second NETPLAY row with only Show Modem Netplay")
        window.capture("netplay-menu-modem")
    print("PASS NETPLAY menu: 1.51 greyed-out INTERNET row with no kinds shown, one bright row with one", flush=True)


def check_joypad_defaults(args, work, font, convert):
    """Misc Options Joypad1 defaults: MOUSE is saved, and Use Joypad1 then starts in mouse mode, where
    the pad owns the pointer and mouse clicks no longer open menus. NAVIGATION leaves clicks working."""
    for mode, clicks in ((2, False), (1, True)):
        with ExitStack() as stack:
            window = open_window(stack, args.client, work, 2, font, args.screenshots, convert)
            if mode == 2:
                window.click(208, 8)
                window.click(206, 82)
                window.click(175, 39)
                wait_for(lambda: near(window, 38, 132, "JOYPAD1 DEFAULT MODE"), "Misc Options")
                window.click(119, 143)     # MOUSE radio button
                window.click(119, 169)     # untick "keyboard off in MOUSE"
                window.capture("misc-options-joypad-mouse")
                window.click(208, 8)
                window.click(206, 62)      # Misc > Save CFG
                time.sleep(1)
                config = sorted(work.rglob("zsnesl.cfg"), key=lambda p: p.stat().st_mtime)[-1]
                text = config.read_text()
                for line in ("Joypad1Mode = 2", "Joypad1NavigationNoKeyboard = 0", "Joypad1MouseNoKeyboard = 0"):
                    if line not in text:
                        raise AssertionError(f"{line} was not saved in zsnesl.cfg")
        cfg = f"Joypad1Mode = {mode}\nJoypad1MouseNoKeyboard = 0\n"
        with ExitStack() as stack:
            window = open_window(stack, args.client, work, 2, font, args.screenshots, convert, cfg=cfg)
            window.click(208, 8)
            window.click(206, 32)          # Misc > GUI Opns
            time.sleep(0.5)
            window.capture(f"gui-opns-joypad-{mode}")
            window.click(25, 99)           # Use Joypad1
            time.sleep(0.5)
            window.click(99, 8)            # CHEAT menu
            time.sleep(0.5)
            window.capture(f"joypad-mode-{mode}-click")
            opened = bright(window, 101, 28, 140, 35) > 20    # BROWSE, the second CHEAT row
            if opened != clicks:
                raise AssertionError(f"Joypad1Mode = {mode}: a mouse click {'did not open' if clicks else 'opened'} the CHEAT menu")
    print("PASS Misc Options Joypad1 default mode saved and applied when Use Joypad1 is turned on", flush=True)


def check_video(args, work, font, convert):
    presets = ((2, "2x", 512, 448), (args.first_integer_mode, "3x", 768, 672))
    failures = []
    for exe, version in ((args.client137, "137"), (args.client, "138"), (args.client139, "139")):
        if exe is None:
            continue
        for mode, scale, width, height in presets:
            label = f"{version} SDL {scale} window (mode {mode})"
            with ExitStack() as stack:
                window = open_window(stack, exe, work, mode, font, args.screenshots, convert)
                def sized():
                    window.dump()
                    return (window.width, window.height) == (width, height)

                try:
                    wait_for(sized, label)
                except AssertionError:
                    window.capture(f"video-{scale}-{version}-size-mismatch")
                    failure = f"{label} expected {width}x{height}, got {window.width}x{window.height}"
                    print(f"FAIL {failure}", flush=True)
                    failures.append(failure)
                    continue
                window.capture(f"video-{scale}-{version}")
                print(f"PASS {label} at {width}x{height}", flush=True)
    if failures:
        raise AssertionError("SDL video size checks failed\n" + "\n".join(failures))


def check_ca_layout(args, work, font, convert):
    with ExitStack() as stack:
        window = open_window(stack, args.client139, work, 2, font, args.screenshots, convert)
        window.click(208, 8)
        window.click(206, 82)
        window.click(138, 114)
        wait_for(lambda: window.matches(38, 121, "USE CACERT.PEM") and
                 window.matches(26, 135, "CA UPDATE"), "managed CA checkbox above the update controls")
        window.capture("encryption-ca-layout")

        def saved_selection():
            config = next(work.rglob("ZNET.CFG"), None)
            return config.read_text().split()[-1] if config else None

        # The CA ROOTS line: the system store, or with Use CACERT.PEM the managed store's source.
        wait_for(lambda: near(window, 26, 189, "CA ROOTS: SYSTEM STORE"), "CA ROOTS: SYSTEM STORE")
        window.click(28, 122)
        wait_for(lambda: saved_selection() == "1", "managed CA checkbox enabled")
        wait_for(lambda: near(window, 26, 189, "CA ROOTS: BUILT-IN SNAPSHOT"), "CA ROOTS: BUILT-IN SNAPSHOT")
        config_dir = next(work.rglob("ZNET.CFG")).parent
        (config_dir / "CACERT.PEM").write_bytes(b"")
        wait_for(lambda: near(window, 26, 189, "CA ROOTS: CACERT.PEM"), "CA ROOTS: CACERT.PEM")
        window.capture("encryption-ca-roots-cacert")
        (config_dir / "CACERT.PEM").unlink()
        window.click(28, 122)
        wait_for(lambda: saved_selection() == "0", "managed CA checkbox disabled")
    print("PASS managed CA checkbox layout, click handling and CA ROOTS line", flush=True)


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


class LobbyRoster:
    def __init__(self, server):
        self.server = server
        self.lines = Queue()
        Thread(target=self.read_lines, daemon=True).start()

    def read_lines(self):
        for line in self.server.stdout:
            self.lines.put(line.decode(errors="replace").strip())
        self.lines.put(None)

    def users(self):
        self.server.stdin.write(b"roster\n")
        self.server.stdin.flush()
        deadline = time.monotonic() + 5
        users = {}
        while True:
            try:
                line = self.lines.get(timeout=max(0, deadline - time.monotonic()))
            except Empty:
                raise RuntimeError("ZLinker did not reply to the roster request") from None
            if line is None:
                raise RuntimeError("ZLinker closed its control pipe")
            if line == "op-begin":
                users.clear()
            elif line == "op-end":
                return users
            elif line.startswith("op-user #"):
                peer, _, name = line.removeprefix("op-user #").partition(" ")
                users[peer] = name.partition(" | ")[0]


def name_public_client(window, roster, previous_users, name):
    def new_peer():
        joined = roster.users().keys() - previous_users
        return next(iter(joined), None)

    try:
        peer = wait_for(new_peer, f"ZLinker did not complete the lobby handshake for {name}")
    except AssertionError:
        window.capture(f"nickname-{name.lower()}-connection")
        raise

    for attempt in range(2):
        window.type_line("/NICK " + name)
        try:
            wait_for(lambda: roster.users().get(peer) == name,
                     f"ZLinker did not accept {name} after SDL entered the nickname", seconds=3)
            return
        except AssertionError:
            if attempt == 1:
                window.capture(f"nickname-{name.lower()}-input")
                raise


def toggle_old_lobby(window):
    window.click(208, 8)
    window.click(206, 31)
    row = wait_for(lambda: next((y for y in (87, 97)
                                 if window.matches(147, y, "OLD NETPLAY UI")), None),
                   "Old Netplay UI setting")
    window.click(136, row + 1)
    window.click(245, row - 64)


def check_rom_transfer(window, observer, work):
    # ROM XFER is in Misc > About > MISC OPTIONS (the options window opens at 30,30).
    window.click(208, 8)
    window.click(206, 82)
    window.click(175, 39)
    wait_for(lambda: window.matches(101, 80, "ROM XFER"), "ROM XFER controls in Misc Options")
    window.click(175, 82)
    window.capture("noptions-rom-xfer")
    window.click(220, 34)    # close Misc Options
    window.click(234, 24)    # close About (1.38N position)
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
    print("PASS Misc Options ROM XFER opt-in, progress dialog and in-memory cartridge receipt", flush=True)


def check_netplay(args, work, font, convert):
    with ExitStack() as stack:
        config = work / "zlinker.conf"
        directory_port = None
        publication = ""
        if args.directory:
            directory_config = work / "directory.json"
            directory_config.write_text('{"netplay_port":0}')
            command = [str(args.directory.resolve())]
            if args.directory.suffix == ".py":
                command[:0] = [sys.executable, "-B"]
            directory = run_child(stack, [*command, "--port", "0",
                                          "--config", str(directory_config)], work)
            url = line(directory, "ZBattle II listening").split()[-1]
            directory_port = int(line(directory, "Netplay port").split()[-1])
            publication = "master_name=GUI FIXTURE\nmaster_url=" + url + "/heartbeat\n"
        config.write_text("require_rom=false\nrom_transfer=all\n" + publication)
        server = run_child(stack, [str(args.server), "--bind", "127.0.0.1:0", "--config", str(config),
                                   "--control"], work, stdin=subprocess.PIPE)
        port = int(line(server, "ZLinker listening").split()[3].rsplit(":", 1)[1])
        roster = LobbyRoster(server)
        observer = stack.enter_context(socket.create_connection(("127.0.0.1", port), timeout=5))
        observer.sendall(b"ID\xde138n\x01FOBS\0")
        query(observer, b"/CREATE GUI TEST", b"\x38J\0")
        lobby = f"zsnes://127.0.0.1:{port}"
        with ExitStack() as client:
            previous_users = roster.users()
            window = open_window(client, args.client, work, 2, font, args.screenshots, convert, lobby)
            name_public_client(window, roster, previous_users, "GUITCP")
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
            previous_users = roster.users()
            window = open_window(client, args.client, work, 2, font, args.screenshots, convert, lobby + "/game/0/udp")
            name_public_client(window, roster, previous_users, "GUIUDP")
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
                previous_users = roster.users()
                window.key("Return")
                name_public_client(window, roster, previous_users, "GUIDIR")
                wait_for(lambda: in_room(window), "directory handoff to game")
                window.capture("directory-joined")
            print("PASS ZBattle II server and game lists, details and handoff", flush=True)

        # A killed UDP client keeps its seat in room #0 until the server's ping
        # deadline, and a load waits for every seat. Use a fresh room so the
        # guest takes seat 1.
        host = stack.enter_context(socket.create_connection(("127.0.0.1", port), timeout=5))
        host.sendall(b"ID\xde138n\x01FROMHOST\0")
        query(host, b"/CREATE ROM TEST", b"\x38J\0")
        report = query(host, b"/GAMEINFO 1 N", b" ROM TEST\0")
        room = re.search(rb"GAME #(\d+) ROM TEST\0", report).group(1).decode()
        with ExitStack() as client:
            previous_users = roster.users()
            window = open_window(client, args.client, work, 2, font, args.screenshots, convert,
                                 lobby + "/game/" + room)
            name_public_client(window, roster, previous_users, "GUIROM")
            wait_for(lambda: in_room(window), "TCP room for ROM transfer")
            check_rom_transfer(window, host, work)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--client", type=Path, default=ROOT / "zsnes-1.38N/zsnes138n-linux")
    parser.add_argument("--client137", type=Path, help="also test a prebuilt 1.37N executable")
    parser.add_argument("--client139", type=Path, help="also test a prebuilt 1.39N executable")
    parser.add_argument("--first-integer-mode", type=int, default=4, help="use 17 if built with OpenGL")
    parser.add_argument("--server", type=Path, help="prebuilt public zlinker-rs binary")
    parser.add_argument("--directory", type=Path, help="ZBattle II directory executable")
    parser.add_argument("--screenshots", type=Path, help="save PNGs of the test windows")
    args = parser.parse_args()
    if args.directory and not args.server:
        parser.error("--directory requires --server")
    for name in ("client", "client137", "client139", "server", "directory"):
        path = getattr(args, name)
        if path:
            if not path.is_file():
                parser.error("Missing " + name + " file. Select a prebuilt client or server.")
            setattr(args, name, path.resolve())
    for path, version in ((args.client137, "137"), (args.client, "138"), (args.client139, "139")):
        if path:
            binary = path.read_bytes()
            if b"3X INTEGER WIN" not in binary or (version != "137" and b"ROM TRANSFER\0" not in binary):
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
        if args.server:
            check_netplay(args, work, font, convert)
        check_noptions(args, work, font, convert)
        check_netmenu_none(args, work, font, convert)
        check_joypad_defaults(args, work, font, convert)
        check_video(args, work, font, convert)
        if args.client139:
            check_ca_layout(args, work, font, convert)


if __name__ == "__main__":
    main()

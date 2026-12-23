"""A serial line for the Linux null-modem test: a pseudo terminal whose other end is a TCP
connection (DOSBox-X's nullmodem serial port with transparent:1). Writes the terminal's path to
argv[3] and copies bytes both ways. When DOSBox-X drops the connection (it does until the DOS
program opens the port), it connects again; the terminal stays the same.
    python3 pty-tcp.py HOST PORT PATHFILE"""
import os
import pty
import select
import socket
import sys
import time
import tty

host, port, path_file = sys.argv[1], int(sys.argv[2]), sys.argv[3]
master, slave = pty.openpty()
tty.setraw(slave)
with open(path_file, "w") as f:
    f.write(os.ttyname(slave))
# The slave stays open here, so the master never reports EIO while ZSNES opens and closes it.


def connect():
    while True:
        try:
            sock = socket.create_connection((host, port), timeout=2)
            sock.setblocking(False)
            print("pty-tcp: connected to %s:%d" % (host, port), file=sys.stderr, flush=True)
            return sock
        except OSError:
            time.sleep(0.5)


sock = connect()
pending = b""
while True:
    ready, _, _ = select.select([master, sock], [], [], 1)
    if master in ready:
        pending += os.read(master, 4096)
    if pending:
        try:
            sent = sock.send(pending)
            pending = pending[sent:]
        except BlockingIOError:
            pass
        except OSError:
            sock = connect()
    if sock in ready:
        try:
            data = sock.recv(4096)
        except BlockingIOError:
            data = None
        except OSError:
            data = b""
        if data == b"":
            print("pty-tcp: connection closed, connecting again", file=sys.stderr, flush=True)
            sock.close()
            sock = connect()
        elif data:
            os.write(master, data)

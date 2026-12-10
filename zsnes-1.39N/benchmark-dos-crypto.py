"""Measure the ZSNES netplay transports inside DOSBox-X on Windows."""
import argparse
import csv
import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import threading
import time


class ProcessMemory(ctypes.Structure):
    _fields_ = [
        ("size", wintypes.DWORD),
        ("faults", wintypes.DWORD),
        *[(name, ctypes.c_size_t) for name in (
            "peak_working", "working", "peak_paged", "paged",
            "peak_nonpaged", "nonpaged", "pagefile", "peak_pagefile",
        )],
    ]


def measure(process):
    handle = wintypes.HANDLE(int(process._handle))
    times = [wintypes.FILETIME() for _ in range(4)]
    if not ctypes.windll.kernel32.GetProcessTimes(handle, *[ctypes.byref(t) for t in times]):
        raise ctypes.WinError()
    cpu = sum((t.dwHighDateTime << 32) | t.dwLowDateTime for t in times[2:]) / 10_000
    memory = ProcessMemory()
    memory.size = ctypes.sizeof(memory)
    ok = ctypes.windll.psapi.GetProcessMemoryInfo(handle, ctypes.byref(memory), memory.size)
    return cpu, memory.peak_working // 1024 if ok else 0


def fields(path):
    if not path.exists():
        return {}
    return dict(line.split("=", 1) for line in path.read_text(errors="replace").splitlines()
                if "=" in line)


def sample_traffic(host, guest, messages, timing):
    for line in host.stdout:
        messages.append(line)
        signal = line.strip()
        if signal in ("traffic_start=1", "traffic_end=1"):
            timing[signal] = measure(guest)[0]


def profile(args, root, transport, name, number):
    with tempfile.TemporaryDirectory(prefix="bench-", dir=root) as path:
        root = Path(path)
        host_dir = root / "host"
        host_dir.mkdir()
        settings = [0] * 9
        if args.group is not None:
            settings[:6] = [2] * 6
            settings[args.group] = 0
        if args.cipher is not None:
            settings[6:] = [2] * 3
            settings[6 + args.cipher] = 0
        policy = f"ZNET1 {number} 1 0 0 " + " ".join(map(str, settings)) + " 2\n"
        for directory in (root, host_dir):
            (directory / "ZNET.CFG").write_text(policy, encoding="ascii")
        if number:
            (root / "ZSNES.RND").write_bytes(os.urandom(32))
        shutil.copyfile(args.client, root / "NETBENCH.EXE")
        shutil.copyfile(args.dpmi, root / "CWSDPMI.EXE")
        shutil.copyfile(args.driver, root / "NE2000.COM")
        (root / "WATTCP.CFG").write_text(
            "my_ip=10.0.2.15\nnetmask=255.255.255.0\ngateway=10.0.2.2\n",
            encoding="ascii",
        )
        with subprocess.Popen([args.host, "host", transport, "0", str(args.rounds)],
                              cwd=host_dir, stdout=subprocess.PIPE, text=True) as host:
            try:
                binding = host.stdout.readline().split()
                if len(binding) != 2 or binding[0] != "PORT":
                    raise RuntimeError(f"benchmark host failed to bind: {binding}")
                config = root / "DOSBOX.CONF"
                config.write_text(
                    "[sdl]\nautolock=false\noutput=surface\n"
                    f"[dosbox]\nmemsize={args.memsize}\n"
                    f"[cpu]\ncore=dynamic\ncputype=pentium_mmx\ncycles=fixed {args.cycles}\n"
                    "[dos]\nlfn=false\n"
                    "[ne2000]\nne2000=true\nnicbase=300\nnicirq=3\nbackend=slirp\n"
                    f"[autoexec]\nmount c \"{root}\"\nc:\nNE2000 0x60 3 0x300 > DRIVER.LOG\n"
                    f"set WATTCP.CFG=C:\\\nNETBENCH 10.0.2.2 {transport} {binding[1]} {args.rounds}\nexit\n",
                    encoding="ascii",
                )
                output = root / "BENCH.OUT"
                command = [args.dosbox, "-conf", config, "-nopromptfolder", "-fastlaunch", "-exit"]
                log = root / "DOSBOX.LOG"
                messages, timing = [], {}
                with log.open("wb") as stream, subprocess.Popen(
                        command, cwd=root, stdout=stream, stderr=subprocess.STDOUT) as guest:
                    reader = threading.Thread(target=sample_traffic, args=(host, guest, messages, timing),
                                              daemon=True)
                    reader.start()
                    peak = 0
                    deadline = time.monotonic() + 80
                    while guest.poll() is None:
                        if time.monotonic() >= deadline:
                            guest.kill()
                            raise RuntimeError(f"{transport} {name} timed out: {fields(output)}\n"
                                               f"{log.read_text(errors='replace')[-2500:]}")
                        _, current = measure(guest)
                        peak = max(peak, current)
                        time.sleep(0.02)
                    cpu, current = measure(guest)
                    peak = max(peak, current)
                    host.wait(timeout=15)
                    reader.join()
                values, host_output = fields(output), "".join(messages)
                if int(values.get("roundtrips", 0)) != args.rounds:
                    raise RuntimeError(f"{transport} {name} failed: {values}\n{host_output}\n"
                                       f"{log.read_text(errors='replace')[-2500:]}")
                if host.returncode:
                    raise RuntimeError(f"benchmark host failed: {host_output}")
                start_cpu, end_cpu = timing.get("traffic_start=1"), timing.get("traffic_end=1")
                initial = int(values["free_initial_kib"])
                connected = int(values["free_connected_kib"])
                final = int(values["free_final_kib"])
                return {
                    "transport": transport,
                    "mode": name,
                    "cipher": values["cipher"],
                    "group": values["group"],
                    "roundtrips": args.rounds,
                    "udp_retries": values.get("udp_retries", ""),
                    "handshake_guest_ms": values["handshake_ms"],
                    "traffic_guest_ms": values["traffic_ms"],
                    "dosbox_cpu_ms": round(cpu, 1),
                    "traffic_cpu_ms": round(end_cpu - start_cpu, 1)
                    if start_cpu is not None and end_cpu is not None and end_cpu > start_cpu else "",
                    "guest_free_initial_kib": initial,
                    "guest_free_connected_kib": connected,
                    "guest_free_final_kib": final,
                    "guest_used_delta_kib": initial - min(connected, final) if initial else "",
                    "dosbox_peak_working_kib": peak,
                }
            finally:
                if host.poll() is None:
                    host.terminate()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("dosbox", "client", "host", "dpmi", "driver"):
        parser.add_argument(f"--{name}", required=True, type=lambda s: Path(s).resolve(strict=True))
    parser.add_argument("--output", type=Path, default=Path("crypto-benchmark.csv"))
    parser.add_argument("--rounds", type=int, default=60)
    parser.add_argument("--memsize", type=int, default=32)
    parser.add_argument("--cycles", type=int, default=100000)
    parser.add_argument("--group", type=int, choices=range(6),
                        help="use only GUI key exchange method 0-5")
    parser.add_argument("--cipher", type=int, choices=range(3),
                        help="use only GUI cipher 0-2")
    parser.add_argument("--transport", choices=("tcp", "udp"), action="append")
    parser.add_argument("--mode", choices=("off", "all", "data"), action="append")
    args = parser.parse_args()
    output = args.output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("w", newline="", encoding="utf-8") as file:
        writer = None
        for transport in args.transport or ("tcp", "udp"):
            for name in args.mode or ("off", "all", "data"):
                row = profile(args, output.parent, transport, name, ("off", "all", "data").index(name))
                if writer is None:
                    writer = csv.DictWriter(file, fieldnames=row.keys())
                    writer.writeheader()
                writer.writerow(row)
                file.flush()
                print(row, flush=True)


if __name__ == "__main__":
    main()

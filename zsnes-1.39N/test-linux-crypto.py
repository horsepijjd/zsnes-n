"""Run loopback tests with the crypto object and wolfSSL library linked into ZSNES."""
import argparse
from contextlib import contextmanager
import os
from pathlib import Path
from queue import Empty, SimpleQueue
import shutil
import socket
import socketserver
import ssl
import subprocess
import tempfile
import threading


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def settings(folder, mode, verify=False, custom=False, managed=False, ca_interval=2):
    (folder / "ZNET.CFG").write_text(f"ZNET1 {mode} 1 {int(custom)} {int(verify)}" + " 0" * 9 +
                                    f" {ca_interval} 0 {int(managed)}\n",
                                    encoding="ascii")


@contextmanager
def listener(binary, folder, transport):
    # Read the listener's ephemeral port with a deadline.
    with subprocess.Popen([binary, "host", transport, "0", "64"], cwd=folder,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as host:
        try:
            first = SimpleQueue()
            threading.Thread(target=lambda: first.put(host.stdout.readline()), daemon=True).start()
            try:
                line = first.get(timeout=10)
            except Empty as error:
                raise RuntimeError("The loopback host did not report a port") from error
            fields = line.split()
            check(len(fields) == 2 and fields[0] == "PORT", f"Host startup failed: {line}")
            yield host, int(fields[1])
        finally:
            if host.poll() is None:
                host.kill()


def exchange(binary, root, transport, mode, verify=False):
    client_dir = root / "client"
    host_dir = root / "host"
    client_dir.mkdir(parents=True)
    host_dir.mkdir()
    settings(client_dir, mode, verify)
    settings(host_dir, mode)
    with listener(binary, host_dir, transport) as (host, port):
        guest = subprocess.run([binary, "127.0.0.1", transport, str(port), "64"], cwd=client_dir,
                               capture_output=True, text=True, timeout=18)
        report = (client_dir / "BENCH.OUT").read_text(encoding="ascii")
        host_report, _ = host.communicate(timeout=18)
        if verify:
            check(guest.returncode and host.returncode and "error=D/TLS HANDSHAKE FAILED" in report,
                  f"Host's self-signed leaf should fail client verification\n{report}\n{host_report}")
            print("PASS untrusted self-signed leaf rejected with certificate verification enabled")
            return
        label = ("PLAINTEXT", "ALL", "DATA")[mode]
        if mode:
            label += " - " + ("DTLS 1.3" if transport == "udp" else "TLS 1.3")
        check(guest.returncode == host.returncode == 0 and
              all(f"mode={label}\n" in log and "roundtrips=64\n" in log for log in (report, host_report)),
              f"{transport} {label} exchange failed\n{report}\n{host_report}\n{guest.stderr}")
        if mode:
            check(all("group=X25519MLKEM768\n" in log for log in (report, host_report)),
                  f"{transport} {label} did not negotiate the default hybrid group\n{report}\n{host_report}")
        print(f"PASS {transport.upper()} {label}, 64 validated round trips")


def reject_tls12(binary, folder):
    folder.mkdir()
    settings(folder, 1)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.check_hostname = False
    context.verify_mode = ssl.CERT_NONE
    context.minimum_version = context.maximum_version = ssl.TLSVersion.TLSv1_2
    with listener(binary, folder, "tcp") as (host, port):
        with socket.create_connection(("127.0.0.1", port), timeout=5) as raw:
            try:
                with context.wrap_socket(raw):
                    raise AssertionError("1.39N accepted TLS 1.2")
            except (ssl.SSLError, ConnectionResetError):
                pass
        report, _ = host.communicate(timeout=12)
        check(host.returncode and "error=D/TLS HANDSHAKE FAILED" in report, report)
    print("PASS TLS 1.2 rejected")


def roots(binary, folder):
    """The Encryption window's CA ROOTS line for the settings in folder."""
    return subprocess.run([binary, "--roots"], cwd=folder, capture_output=True, text=True,
                          timeout=18, check=True).stdout.strip()


def connect(binary, host, client):
    with listener(binary, host, "tcp") as (server, port):
        guest = subprocess.run([binary, "127.0.0.1", "tcp", str(port), "64"], cwd=client,
                               capture_output=True, text=True, timeout=18)
        report = (client / "BENCH.OUT").read_text(encoding="ascii")
        server_report, _ = server.communicate(timeout=18)
    return guest.returncode == server.returncode == 0 and "roundtrips=64" in report, report, server_report


def make_root(openssl, ip, key, bundle):
    subprocess.run([openssl, "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256",
                    "-nodes", "-days", "1", "-subj", "/CN=Managed root test",
                    "-addext", f"subjectAltName=IP:{ip}", "-keyout", str(key), "-out", str(bundle)],
                   capture_output=True, check=True)


def managed_trust(binary, root, openssl):
    client = root / "client"
    host = root / "host"
    client.mkdir(parents=True)
    host.mkdir()
    settings(client, 1, verify=True, managed=True)
    settings(host, 1, custom=True)
    bundle = client / "CACERT.PEM"
    key = host / "key.pem"
    check(roots(binary, client) == "CA ROOTS: BUILT-IN SNAPSHOT", roots(binary, client))
    for ip, trusted in (("127.0.0.1", True), ("127.0.0.2", False)):
        make_root(openssl, ip, key, bundle)
        (host / "ZSNES.PEM").write_bytes(bundle.read_bytes() + key.read_bytes())
        ok, report, server_report = connect(binary, host, client)
        if trusted:
            check(ok, f"Managed CA bundle rejected a trusted peer\n{report}\n{server_report}")
            check(roots(binary, client) == "CA ROOTS: CACERT.PEM", roots(binary, client))
        else:
            check(not ok and "error=D/TLS HANDSHAKE FAILED" in report,
                  f"Managed CA bundle accepted a mismatched IP address\n{report}\n{server_report}")
    print("PASS managed CA bundle trusts a local root and enforces the peer address")

    # The root is only in CACERT.PEM: without the file, the built-in snapshot rejects the peer.
    make_root(openssl, "127.0.0.1", key, bundle)
    (host / "ZSNES.PEM").write_bytes(bundle.read_bytes() + key.read_bytes())
    pem = bundle.read_bytes()
    bundle.unlink()
    check(roots(binary, client) == "CA ROOTS: BUILT-IN SNAPSHOT", roots(binary, client))
    ok, report, server_report = connect(binary, host, client)
    check(not ok and "error=D/TLS HANDSHAKE FAILED" in report,
          f"The built-in snapshot accepted a root that is only in CACERT.PEM\n{report}\n{server_report}")
    print("PASS without CACERT.PEM the built-in snapshot is used and does not trust the local root")

    # CACERT.PEM next to the program, not in the configuration directory.
    program = root / "program"
    program.mkdir()
    copy = str(program / Path(binary).name)
    shutil.copy2(binary, copy)
    (program / "CACERT.PEM").write_bytes(pem)
    check(roots(copy, client) == "CA ROOTS: CACERT.PEM (PROGRAM DIR)", roots(copy, client))
    ok, report, server_report = connect(copy, host, client)
    check(ok, f"CACERT.PEM in the program directory was not used\n{report}\n{server_report}")
    # The configuration directory's CACERT.PEM comes first, and one that cannot be loaded fails closed.
    bundle.write_bytes(b"not a certificate\n")
    check(roots(copy, client) == "CA ROOTS: CACERT.PEM", roots(copy, client))
    ok, report, server_report = connect(copy, host, client)
    check(not ok, f"An unreadable CACERT.PEM in the configuration directory was skipped\n{report}")
    bundle.unlink()
    print("PASS CACERT.PEM next to the program is used after the configuration directory's, before the built-in snapshot")


def ca_refresh_policy(binary, root):
    requests = []

    class Proxy(socketserver.StreamRequestHandler):
        def handle(self):
            requests.append(self.rfile.readline())
            while self.rfile.readline().strip():
                pass
            self.wfile.write(b"HTTP/1.1 502 Test proxy\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")

    host = root / "host"
    client = root / "client"
    host.mkdir(parents=True)
    client.mkdir()
    settings(host, 1)
    with socketserver.TCPServer(("127.0.0.1", 0), Proxy) as proxy:
        proxy_thread = threading.Thread(target=proxy.serve_forever, daemon=True)
        proxy_thread.start()
        env = {key: value for key, value in os.environ.items()
               if key.lower() not in {"https_proxy", "all_proxy", "no_proxy"}}
        env["https_proxy"] = f"http://127.0.0.1:{proxy.server_address[1]}"
        try:
            for managed in (False, True):
                settings(client, 1, verify=True, managed=managed, ca_interval=0)
                with listener(binary, host, "tcp") as (server, port):
                    guest = subprocess.run([binary, "127.0.0.1", "tcp", str(port), "64", "--check-ca"],
                                           cwd=client, env=env, capture_output=True, text=True, timeout=18)
                    server.communicate(timeout=18)
                report = (client / "BENCH.OUT").read_text(encoding="ascii")
                check(guest.returncode and "error=D/TLS HANDSHAKE FAILED" in report, report)
                check(len(requests) == int(managed), f"Unexpected CA refresh with managed roots {managed}: {requests}")
            settings(client, 1)
            subprocess.run([binary, "--download-ca"], cwd=client, env=env, check=True, timeout=18,
                           capture_output=True, text=True)
            check(len(requests) == 2 and all(line.startswith(b"CONNECT curl.se:443 ") for line in requests),
                  f"Manual CA refresh did not use the local proxy: {requests}")
        finally:
            proxy.shutdown()
            proxy_thread.join()
    print("PASS automatic downloads require Use CACERT.PEM and manual downloads remain available")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("--skip-system-trust", action="store_true",
                        help="run transport checks only on a host without access to its CA store")
    parser.add_argument("--openssl", default="openssl", help="OpenSSL CLI for the managed CA fixture")
    parser.add_argument("--offline", action="store_true",
                        help="a build without CA downloads (VC6 and Win32s): skip the download policy check")
    args = parser.parse_args()
    binary = str(args.probe.resolve(strict=True))
    with tempfile.TemporaryDirectory(prefix="zsnes-linux-crypto-") as temp:
        root = Path(temp)
        for transport in ("tcp", "udp"):
            for mode in range(3):
                exchange(binary, root / f"{transport}-{mode}", transport, mode)
        if not args.skip_system_trust:
            exchange(binary, root / "untrusted", "tcp", 1, verify=True)
        managed_trust(binary, root / "managed", args.openssl)
        if not args.offline:
            ca_refresh_policy(binary, root / "refresh")
        reject_tls12(binary, root / "tls12")


if __name__ == "__main__":
    main()

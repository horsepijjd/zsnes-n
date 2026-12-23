"""Exercise the DOS entropy and curl code through DOSTEST.EXE in DOSBox-X."""
import argparse
from contextlib import contextmanager
from email.utils import formatdate
from http.server import BaseHTTPRequestHandler, HTTPServer
import os
from pathlib import Path
import shutil
import ssl
import subprocess
import tempfile
import threading
import time


def check(condition, message):
    if not condition:
        raise AssertionError(message)


class Guest:
    def __init__(self, root, args):
        self.root, self.args = root, args
        root.mkdir()
        for source, dest in ((args.probe, 'DOSTEST.EXE'), (args.dpmi, 'CWSDPMI.EXE'),
                             (args.driver, 'NE2000.COM')):
            shutil.copyfile(source, root / dest)
        (root / 'WATTCP.CFG').write_text(
            'my_ip=10.0.2.15\nnetmask=255.255.255.0\ngateway=10.0.2.2\n'
            'DOMAIN.TIMEOUT=5\nHOSTS=C:\\HOSTS\n', encoding='ascii')

    def run(self, command, cpu='pentium_mmx', expect=True):
        output = self.root / 'RESULT.TXT'
        if output.exists():
            output.unlink()
        config = self.root / 'DOSBOX.CONF'
        config.write_text(
            f'[sdl]\nautolock=false\noutput=surface\n[dosbox]\nmemsize={self.args.memory}\n'
            f'[cpu]\ncore=dynamic\ncputype={cpu}\ncycles=fixed 100000\n[dos]\nlfn=false\n'
            '[ne2000]\nne2000=true\nnicbase=300\nnicirq=3\nbackend=slirp\n'
            f'[autoexec]\nmount c "{self.root}"\nc:\nNE2000 0x60 3 0x300 > DRIVER.TXT\n'
            f'set WATTCP.CFG=C:\\' '\n' f'set TZ={self.args.tz}\n'
            f'DOSTEST {command} > RESULT.TXT\nexit\n', encoding='ascii')
        log = self.root / 'DOSBOX.LOG'
        try:
            with log.open('wb') as stream:
                subprocess.run([str(self.args.dosbox), '-conf', str(config), '-nopromptfolder', '-fastlaunch', '-exit'],
                               cwd=self.root, stdout=stream, stderr=subprocess.STDOUT, timeout=40, check=True)
        except subprocess.TimeoutExpired as error:
            report = output.read_text(errors='replace') if output.exists() else ''
            raise RuntimeError(f'DOSBox-X timed out on {command}\n{report}\n'
                               f'{log.read_text(errors="replace")[-2200:]}') from error
        report = output.read_text(errors='replace') if output.exists() else ''
        if expect:
            check('RESULT=PASS' in report, f'{cpu} {command} failed\n{report}\n{log.read_text(errors="replace")[-1600:]}')
        return report


@contextmanager
def https_fixture(root, openssl, serve=True):
    def generate(*arguments):
        subprocess.run([openssl, *arguments], cwd=root, capture_output=True, check=True)

    generate('req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:P-256', '-nodes',
             '-days', '2', '-subj', '/CN=Test Root', '-addext', 'basicConstraints=critical,CA:TRUE',
             '-keyout', 'ca.key', '-out', 'ca.pem')
    generate('req', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:P-256', '-nodes',
             '-subj', '/CN=curl.se', '-keyout', 'host.key', '-out', 'host.csr')
    (root / 'leaf.ext').write_text('subjectAltName=DNS:curl.se\nextendedKeyUsage=serverAuth\n', encoding='ascii')
    generate('x509', '-req', '-in', 'host.csr', '-CA', 'ca.pem', '-CAkey', 'ca.key', '-CAcreateserial',
             '-days', '1', '-extfile', 'leaf.ext', '-out', 'host.pem')
    pem = (root / 'ca.pem').read_bytes()
    if not serve:
        yield pem, None, []
        return
    requests = []

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            requests.append((self.path, self.headers.get('If-Modified-Since'), self.connection.version()))
            self.send_response(self.server.code)
            if self.server.code == 200:
                self.send_header('Content-Length', str(len(self.server.body)))
                self.send_header('Last-Modified', self.server.modified)
            self.end_headers()
            if self.server.code == 200:
                self.wfile.write(self.server.body)

        def log_message(self, *args):
            pass

    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    context.load_cert_chain(root / 'host.pem', root / 'host.key')
    with HTTPServer(('127.0.0.1', 443), Handler) as server:
        server.socket = context.wrap_socket(server.socket, server_side=True)
        server.modified = formatdate((int(time.time()) - 60) & ~1, usegmt=True)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            yield pem, server, requests
        finally:
            server.shutdown()
            thread.join()


def local_cases(root, args):
    guest = Guest(root / 'guest', args)
    report = guest.run('trust')  # No CACERT.PEM. Load the embedded DER roots.
    check('SOURCE=CA ROOTS: BUILT-IN SNAPSHOT' in report, f'built-in snapshot not reported\n{report}')

    for cpu in ('486', 'pentium_mmx'):
        check('TIMING POOL' in guest.run('rng', cpu), f'{cpu} did not use unattended timing')
    seed = guest.root / 'ZSNES.RND'
    seed.write_bytes(os.urandom(32))
    guest.run('input')
    check(not seed.exists(), 'external seed was not consumed')
    print('PASS embedded trust and no-input RNG on 486 and Pentium, plus mouse and key changes after seeding')

    if args.offline:
        # A build without curl: the managed store still prefers CACERT.PEM, then CACERT.BAK.
        with https_fixture(root, args.openssl, serve=False) as (pem, _, _):
            (guest.root / 'CACERT.BAK').write_bytes(pem)
            report = guest.run('trust')
            check('SOURCE=CA ROOTS: CACERT.BAK' in report, f'CACERT.BAK not used\n{report}')
            (guest.root / 'CACERT.PEM').write_bytes(pem)
            report = guest.run('trust')
            check('SOURCE=CA ROOTS: CACERT.PEM' in report, f'CACERT.PEM not used\n{report}')
            (guest.root / 'CACERT.PEM').write_bytes(b'not a certificate\n')
            check('RESULT=FAIL' in guest.run('trust', expect=False), 'an unreadable CACERT.PEM fell back to other roots')
        print('PASS offline build: built-in snapshot without a file, CACERT.BAK, then CACERT.PEM; an unreadable CACERT.PEM fails')
        return

    with https_fixture(root, args.openssl) as (pem, server, requests):
        (guest.root / 'HOSTS').write_text('10.0.2.2 curl.se\n', encoding='ascii')
        bundle, stamp = guest.root / 'CACERT.PEM', guest.root / 'CACERT.TIM'
        bundle.write_bytes(pem)
        report = guest.run('trust')
        check('SOURCE=CA ROOTS: CACERT.PEM' in report, f'CACERT.PEM not used\n{report}')
        # The fixture's root is only in CACERT.PEM, so the TLS 1.3 download below verifies with it.
        # Old CA mtime makes the first request conditional while permitting an update.
        past = time.time() - 86400
        os.utime(bundle, (past, past))
        updated = b'Test certificate bundle\n\n' + pem
        server.code, server.body = 200, updated
        report = guest.run('update 2 1')
        check('STATUS=CACERT.PEM UPDATED' in report,
              f'manual update failed\n{report}\n{(guest.root / "DOSBOX.LOG").read_text(errors="replace")[-2500:]}')
        check(bundle.read_bytes() == updated and stamp.exists(), 'valid bundle was not installed')
        past = time.time() - 8 * 86400
        os.utime(stamp, (past, past))
        guest.run('update 0 0')
        guest.run('update 2 0')
        check(len(requests) == 1, 'fresh monthly schedule or manual-only mode made a request')
        server.code = 304
        check('STATUS=CACERT.PEM IS CURRENT' in guest.run('update 1 0'), 'weekly 304 handling failed')
        check(bundle.read_bytes() == updated and len(requests) == 2 and requests[-1][1],
              'weekly request must send the conditional header and preserve the bundle')
        server.code, server.body = 200, b'Invalid CA bundle\n'
        server.modified = formatdate(int(time.time()) + 60, usegmt=True)
        previous = stamp.stat().st_mtime
        check('STATUS=CA DOWNLOAD FAILED' in guest.run('update 2 1'), 'malformed bundle accepted')
        check(bundle.read_bytes() == updated and stamp.stat().st_mtime == previous and
              not (guest.root / 'CACERT.NEW').exists(), 'invalid download disturbed trusted roots or schedule')
        check(all(path == '/ca/cacert.pem' and tls == 'TLSv1.3' for path, _, tls in requests), requests)
    print('PASS curl TLS 1.3, manual and scheduled checks, HTTP 304, and malformed download recovery')


def public_cases(root, args):
    guest = Guest(root / 'live', args)
    with (guest.root / 'WATTCP.CFG').open('a', encoding='ascii') as config:
        config.write('nameserver=10.0.2.3\n')
    report = guest.run('update 2 1')
    check('STATUS=CACERT.PEM UPDATED' in report and (guest.root / 'CACERT.PEM').exists(),
          f'live curl.se download from embedded roots failed\n{report}')
    second = guest.run('update 2 1')
    check('STATUS=CACERT.PEM IS CURRENT' in second, f'live conditional update failed\n{second}')
    print('PASS public curl.se first download and conditional recheck')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('dosbox', 'probe', 'dpmi', 'driver'):
        parser.add_argument(f'--{name}', required=True, type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--openssl', default='openssl')
    parser.add_argument('--memory', type=int, default=32)
    parser.add_argument('--tz', default='UTC0', help='DOS TZ matching the DOSBox-X guest clock')
    parser.add_argument('--live', action='store_true', help='also test the public HTTPS endpoint')
    parser.add_argument('--live-only', action='store_true', help='test only the public endpoint')
    parser.add_argument('--offline', action='store_true',
                        help='a probe built with -OfflineCA (no curl): trust source checks only')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='dostest-', dir=Path.cwd()) as folder:
        root = Path(folder)
        if not args.live_only:
            local_cases(root, args)
        if args.live or args.live_only:
            public_cases(root, args)


if __name__ == '__main__':
    main()

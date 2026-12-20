"""Measure Linux loopback recovery on independently created short histories."""
import csv
from pathlib import Path
import secrets
import socket
import struct
import subprocess
import sys
import tempfile
from time import perf_counter_ns

from check_durable_gateway import require, send


def read_exact(sock, n):
    data = bytearray()
    while len(data) < n:
        chunk = sock.recv(n - len(data))
        require(chunk)
        data.extend(chunk)
    return data


def packet(kind, request, body):
    return struct.pack(">IBBHQ", len(body) + 16, 4, kind, 0, request) + body


def run(exe, paths, token, count, create):
    action = "--create" if create else "--resume"
    args = [exe, action, *paths, "0"]
    start = perf_counter_ns()
    proc = subprocess.Popen(args, stdout=subprocess.PIPE, text=True)
    try:
        identity = proc.stdout.readline()
        listening = proc.stdout.readline()
        ready = perf_counter_ns() - start
        epoch = bytes.fromhex(identity.strip().split("=")[1])
        port = int(listening.strip().split(":")[-1])
        require("127.0.0.1:" in listening)
        with socket.create_connection(("127.0.0.1", port), 5) as peer:
            peer.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            principal = struct.pack(">Q", 1)
            send(peer, 1, 0, principal + epoch + token)
            require(read_exact(peer, 24) == packet(2, 0, principal))
            # A rejected order records the request without generating reports.
            for i in range(1 if create else count, count + 1):
                request = packet(16, i, struct.pack(">QIBBqQ", i, 1, 0, 0, 100, 0))
                expected = packet(18, i, struct.pack(">QBQ", i, 11, 0))
                start = perf_counter_ns()
                peer.sendall(request)
                reply = read_exact(peer, len(expected))
                elapsed = perf_counter_ns() - start
                require(reply == expected)
    finally:
        proc.terminate()
        try:
            require(proc.wait(timeout=10) == 0)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
            raise
    return ready, elapsed, epoch


def measure(exe, count):
    with tempfile.TemporaryDirectory(prefix="chronos-timing-") as directory:
        paths = [Path(directory) / name for name in ("journal", "trust", "keys")]
        for path in paths[:2]:
            path.mkdir(mode=0o700)
        token = secrets.token_bytes(32)
        paths[2].touch(mode=0o600)
        paths[2].write_text("1 " + token.hex() + "\n")
        _, fresh, epoch = run(exe, paths, token, count, True)
        journal = paths[0] / "chronos-stor01.journal"
        size = journal.stat().st_size
        ready, retry, resumed = run(exe, paths, token, count, False)
        require(epoch == resumed)
        result = subprocess.check_output([exe, "--inspect", *paths], text=True, timeout=10)
        require(f"lsn={count+4} high_water=0 trades=0 " in result)
        require(journal.stat().st_size > size)
        return fresh, ready, retry, size, journal.stat().st_size, result.strip().split("state=")[1]


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: measure_live_restart.py M4_GATEWAY CANDIDATE_GATEWAY")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["sample", "version", "orders", "last_new_ns", "resume_ns",
                     "retry_ns", "before_bytes", "after_bytes", "state"])
    reference = {}
    for sample in range(11):
        for count in (4, 48):
            builds = [("m4", sys.argv[1]), ("candidate", sys.argv[2])]
            if sample % 2:
                builds.reverse()
            for name, binary in builds:
                values = measure(binary, count)
                require(reference.setdefault(count, values[3:]) == values[3:])
                writer.writerow([sample, name, count, *values])
                sys.stdout.flush()

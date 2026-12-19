"""Exercise only disposable Linux v4 storage with a separate wire client."""
import hashlib
import os
from pathlib import Path
import secrets
import socket
import struct
import subprocess
import sys
import tempfile
from contextlib import contextmanager, ExitStack


def require(ok):
    if not ok:
        raise RuntimeError("unexpected live gateway evidence")


def send(sock, kind, request, payload=b""):
    sock.sendall(struct.pack(">IBBHQ", 16 + len(payload), 4, kind, 0, request) + payload)


def receive(sock, kind, request):
    def exact(n):
        buf = bytearray()
        while len(buf) < n:
            chunk = sock.recv(n - len(buf))
            require(chunk)
            buf.extend(chunk)
        return bytes(buf)

    size, version, actual, flags, rid = struct.unpack(">IBBHQ", exact(16))
    require(16 <= size <= 4096 and (version, actual, flags, rid) == (4, kind, 0, request))
    body = exact(size - 16)
    print("rx", kind, request, body.hex())
    return body


@contextmanager
def service(exe, action, paths, tokens):
    proc = subprocess.Popen([exe, action, *paths, "0"], stdout=subprocess.PIPE, text=True)
    try:
        epoch = bytes.fromhex(proc.stdout.readline().strip().split("=")[1])
        port = int(proc.stdout.readline().split(":")[-1])
        with ExitStack() as clients:
            peers = []
            for i, key in enumerate(tokens, 1):
                sock = clients.enter_context(socket.create_connection(("127.0.0.1", port), 5))
                principal = struct.pack(">Q", i)
                send(sock, 1, 0, principal + epoch + key)
                require(receive(sock, 2, 0) == principal)
                peers.append(sock)
            yield peers
    finally:
        proc.terminate()
        try:
            require(proc.wait(timeout=5) == 0)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
            raise


def inspect(exe, paths, tokens, commands, high_water=2):
    journal = paths[0] / "chronos-stor01.journal"
    raw = journal.read_bytes()
    anchor = (paths[1] / "live.anchor").read_bytes()
    require(anchor[:8] == b"CHRLIV04")
    require(all(key not in raw + anchor for key in tokens))
    result = subprocess.check_output([exe, "--inspect", *paths], text=True)
    print(result.strip())
    require(f"high_water={high_water} trades=1 " in result and journal.read_bytes() == raw)
    offset = 132
    trades = []

    def record(kind, lsn):
        nonlocal offset
        length, version, tag, flags, seq = struct.unpack_from(">IHBBQ", raw, offset)
        require((version, tag, flags, seq) == (1, kind, 0, lsn))
        require(28 <= length <= len(raw) - offset)
        offset += length
        return raw[offset - length:offset]

    count = 0
    while offset < len(raw):
        count += 1
        previous = hashlib.sha256(raw[:offset]).digest()
        prepare = record(1, count)
        commit = record(2, count)
        require(commit[24:56] == hashlib.sha256(prepare).digest())
        prior = prepare[28:216]
        require(prior[:8] == b"CHRLIV04" and prior[-36:-4] == previous)
        command = prepare[216:-36]
        if command[0] == 3:
            trades.append((command, commit[-5]))
    require(trades == commands and anchor[-36:-4] == hashlib.sha256(raw).digest())
    require(f"lsn={count} " in result)


def run(exe, root):
    paths = [root / name for name in ("journal", "trust", "credentials")]
    for path in paths[:2]:
        path.mkdir()
    tokens = [secrets.token_bytes(32) for _ in range(3)]
    paths[2].write_text("".join(f"{i} {key.hex()}\n" for i, key in enumerate(tokens, 1)))
    commands = []

    def order(sock, principal, request, side, quantity, status, retry=False):
        payload = struct.pack(">QIBBqQ", request, 7, side, 0, 100, quantity)
        send(sock, 16, request, payload)
        require(receive(sock, 18, request) == struct.pack(">QBQ", request, status, 0))
        if not retry:
            commands.append((struct.pack(">BQBQ", 3, principal, 16, request) + payload, status))

    def market(feed, sequence, kind, bid, size, price=0, quantity=0):
        expected = struct.pack(">IQBqQqQqQ", 7, sequence, kind, bid, size, 0, 0, price, quantity)
        require(receive(feed, 23, 0) == expected)

    def report(sock, seq, cmd, internal, trade, kind, price, qty, remaining):
        expected = struct.pack(">QQQQQIBqQQ", seq, cmd, 1, internal, trade, 7, kind, price, qty, remaining)
        require(receive(sock, 19, 1) == expected)
        send(sock, 24, seq, expected[:8])
        require(receive(sock, 24, seq) == expected[:8])

    def subscribe(feed):
        send(feed, 20, 1, struct.pack(">I", 7))
        require(receive(feed, 22, 1) == struct.pack(">IB", 7, 0))

    with service(exe, "--create", paths, tokens) as (buyer, seller, feed):
        subscribe(feed)
        market(feed, 0, 0, 0, 0)
        order(buyer, 1, 1, 0, 5, 0)
        report(buyer, 1, 1, 1, 0, 0, 0, 0, 5)
        report(buyer, 2, 1, 1, 0, 3, 0, 0, 5)
        market(feed, 1, 1, 100, 5)
        order(seller, 2, 1, 1, 2, 0)
        report(seller, 3, 2, 2, 0, 0, 0, 0, 2)
        report(buyer, 4, 2, 1, 1, 1, 100, 2, 3)
        report(seller, 5, 2, 2, 1, 2, 100, 2, 0)
        market(feed, 2, 2, 0, 0, 100, 2)
        market(feed, 3, 1, 100, 3)
        order(buyer, 1, 2, 0, 0, 11)
    inspect(exe, paths, tokens, commands)
    with service(exe, "--resume", paths, tokens) as (buyer, seller, feed):
        order(seller, 2, 1, 1, 2, 0, True)
        order(buyer, 1, 2, 0, 0, 11, True)
        subscribe(feed)
        market(feed, 3, 0, 100, 3)
    inspect(exe, paths, tokens, commands)


if __name__ == "__main__":
    os.umask(0o077)
    with tempfile.TemporaryDirectory(prefix="chronos-v4-") as directory:
        run(sys.argv[1], Path(directory))

"""Tests payload/main.c, the resident payload, on a computer: on and off with
a second copy of it, strangers on its port, and rest mode.

    python3 tests/test_payload.py <test_payload>

Copyright (C) 2026 Kemal Sanlı
SPDX-License-Identifier: MIT
"""
import os
import re
import select
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.abspath(sys.argv[1])


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


PORT = free_port()


def shipped():
    with open(os.path.join(ROOT, "src", "stackfix.c")) as f:
        body = re.search(r"SIG\[STACKFIX_SIG_LEN\] = \{(.*?)\};", f.read(), re.S).group(1)
    body = body.replace("JUMP_1_STOCK", "0x3e").replace("JUMP_2_STOCK", "0x38")
    return bytes(int(b, 16) for b in re.findall(r"0x[0-9a-f]+", body))


STOCK = shipped()
FIXED = bytes({31: 0x06, 37: 0x00}.get(i, b) for i, b in enumerate(STOCK))


class Console:
    def __init__(self, fw="4030000"):
        self.dir = tempfile.TemporaryDirectory()
        self.env = {**os.environ, "TEST_DIR": self.dir.name, "TEST_FW": fw, "TEST_PORT": str(PORT)}
        self.running = []
        self.write("code", STOCK)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        for p in self.running:
            p.kill()
            p.wait()
        self.dir.cleanup()

    def path(self, name):
        return os.path.join(self.dir.name, name)

    def write(self, name, data=b""):
        with open(self.path(name), "wb") as f:
            f.write(data)

    def new_page(self):
        """The browser starts another process, with the code as shipped."""
        self.write("new", STOCK)
        os.replace(self.path("new"), self.path("code"))

    def code(self):
        with open(self.path("code"), "rb") as f:
            return f.read()

    def ticks(self):
        return os.path.getsize(self.path("ticks"))

    def send(self, **env):
        """Sends the payload, as to the ELF loader."""
        p = subprocess.Popen([EXE], env={**self.env, **env}, stdout=subprocess.PIPE, text=True)
        self.running.append(p)
        return p

    def said(self, p, timeout=15):
        out, _ = p.communicate(timeout=timeout)
        return out


def self_is_on(p):
    """It says so in its first line, which is waited for."""
    return " is on." in p.stdout.readline()


def until(what, seconds=3.0):
    end = time.time() + seconds
    while not what():
        assert time.time() < end, "waited too long"
        time.sleep(0.01)


def test_on_and_off():
    with Console() as c:
        first = c.send()
        until(lambda: c.code() == FIXED)
        assert first.poll() is None
        second = c.send()
        assert "stackfix is off" in c.said(second) and second.returncode == 0
        assert c.code() == STOCK
        assert " is on." in c.said(first, 2) and first.returncode == 0
        third = c.send()          # and on again, at once
        until(lambda: c.code() == FIXED)
        assert third.poll() is None


def test_not_needed():
    with Console(fw="6000000") as c:
        p = c.send()
        assert "not needed, the browser of firmware 6.00" in c.said(p) and p.returncode == 0
        assert c.code() == STOCK


def test_a_page_that_keeps_the_change():
    with Console() as c:
        first = c.send()
        until(lambda: c.code() == FIXED)
        c.write("locked")
        second = c.send()
        assert "still has the change" in c.said(second) and second.returncode == 1
        assert first.poll() is None and c.code() == FIXED
        third = c.send()
        time.sleep(0.5)
        os.remove(c.path("locked"))
        until(lambda: c.code() == STOCK)
        first.wait(3)
        assert "stackfix is off" in c.said(third) and third.returncode == 0


def test_strangers():
    with Console() as c:
        p = c.send()
        until(lambda: c.code() == FIXED)
        for text in (b"", b"o", b"GET / HTTP/1.0\r\n\r\n", b"OFF\n", b"on!\n"):
            with socket.create_connection(("127.0.0.1", PORT), 2) as s:
                s.sendall(text)
                s.settimeout(2)
                try:
                    assert s.recv(8) == b"", text
                except ConnectionResetError:
                    pass
        held = [socket.create_connection(("127.0.0.1", PORT), 2) for _ in range(5)]
        c.new_page()              # while they say nothing
        until(lambda: c.code() == FIXED)
        assert not select.select(held[-1:], [], [], 0)[0], "it waited for all of them"
        for s in held:
            s.close()
        assert p.poll() is None


def test_a_flood():
    """A page in the browser can ask for this port as often as it likes. It
    gets nothing, and the console no more work than otherwise."""
    with Console() as c:
        p = c.send()
        until(lambda: c.code() == FIXED)
        time.sleep(3)             # its later looks at the page are over
        before, start = c.ticks(), time.time()
        for _ in range(500):
            with socket.create_connection(("127.0.0.1", PORT), 2) as s:
                s.sendall(b"GET / HTTP/1.1\r\n\r\n")
        looks, seconds = c.ticks() - before, time.time() - start
        assert looks <= 10 * seconds + 2, f"{looks} looks in {seconds:.2f} seconds"
        assert p.poll() is None


def test_one_letter_at_a_time():
    with Console() as c:
        c.send()
        until(lambda: c.code() == FIXED)
        with socket.create_connection(("127.0.0.1", PORT), 2) as s:
            start = time.time()
            s.settimeout(0.01)
            while time.time() - start < 2:
                time.sleep(0.12)
                try:
                    s.sendall(b"o")
                    if not s.recv(1):
                        break
                except socket.timeout:
                    pass
                except OSError:
                    break
            assert time.time() - start < 0.5


def test_a_caller_that_hangs_up():
    """accept() fails once. Nobody else may get the port because of that."""
    with Console() as c:
        p = c.send()
        until(lambda: c.code() == FIXED)
        c.write("gone again")
        for _ in range(100):
            with socket.create_connection(("127.0.0.1", PORT), 2) as s:
                s.sendall(b"on!\n")
            time.sleep(0.01)
        assert not os.path.exists(c.path("gone again")) and p.poll() is None


def test_rest_mode():
    """The socket breaks. The browser is still looked after, without a rush,
    and afterwards the payload can be reached again."""
    with Console() as c:
        p = c.send()
        until(lambda: c.code() == FIXED)
        time.sleep(3)             # its later looks at the page are over
        c.write("asleep")
        time.sleep(0.3)
        before = c.ticks()
        time.sleep(2)
        looks = c.ticks() - before
        try:
            socket.create_connection(("127.0.0.1", PORT), 2).close()
            raise AssertionError("the socket did not break")
        except ConnectionRefusedError:
            pass
        assert 10 <= looks <= 30, f"{looks} looks in 2 seconds"
        os.remove(c.path("asleep"))
        time.sleep(1.5)
        assert p.poll() is None
        assert "stackfix is off" in c.said(c.send())
        assert c.code() == STOCK
        p.wait(3)


def test_another_copy_takes_over():
    """It is sent again while the first one has no port. One of them must go,
    or "off" would only be true for the other."""
    with Console() as c:
        first = c.send()
        until(lambda: c.code() == FIXED)
        c.write("asleep")
        time.sleep(1.5)
        second = c.send(TEST_AWAKE="1")
        until(lambda: self_is_on(second))
        os.remove(c.path("asleep"))
        first.wait(5)
        assert "> stackfix: something else has its port" in c.said(first)
        assert first.returncode == 0 and c.code() == FIXED and second.poll() is None
        assert "stackfix is off" in c.said(c.send())
        second.wait(3)
        assert c.code() == STOCK
        c.new_page()
        time.sleep(0.5)
        assert c.code() == STOCK


def test_the_port_is_taken_back_at_once():
    """The network is back. Whoever is sent now must find the first one, not a
    free port: it would start, be switched off, and the first be on still."""
    for wait in (0, 0.13, 0.31, 0.47, 0.6, 0.78):
        with Console() as c:
            first = c.send()
            until(lambda: c.code() == FIXED)
            c.write("asleep")
            time.sleep(1.5 + wait)
            os.remove(c.path("asleep"))
            time.sleep(0.2)
            second = c.send()
            assert "stackfix is off" in c.said(second), wait
            first.wait(3)
            assert c.code() == STOCK


def test_two_at_once():
    for _ in range(5):
        with Console() as c:
            both = [c.send(), c.send()]
            time.sleep(0.7)
            assert sum(p.poll() is None for p in both) <= 1


def test_it_says_when_it_can_do_nothing():
    with Console() as c:
        c.write("no list")
        p = c.send()
        time.sleep(13)
        p.kill()
        out = c.said(p)
        assert out.count("> stackfix: cannot see") == 1, out
    with Console() as c:
        c.write("locked")
        p = c.send()
        time.sleep(9)             # it tries for 6 seconds
        p.kill()
        out = c.said(p)
        assert out.count("> stackfix: a page could not be changed") == 1, out


def main():
    tests = [(n, f) for n, f in globals().items() if n.startswith("test_")]
    bad = 0
    for name, f in tests:
        try:
            f()
            print("ok  ", name)
        except Exception as e:  # noqa: BLE001
            bad += 1
            print("FAIL", name, type(e).__name__, e)
    print(f"test_payload: {len(tests) - bad} of {len(tests)} passed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

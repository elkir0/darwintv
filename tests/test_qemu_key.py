"""scripts/qemu-key.sh against a Unix socket server that answers as QEMU's monitor does.

The server stands where scripts/boot-tvos-qemu.sh puts the monitor with TVOS_USB=1
(``$TVOS_WORK/NAME.monitor``): it greets with a banner and a prompt, as QEMU 11.1's monitor
does, answers every line with a prompt, and keeps every line it receives until the client goes.
"""

import os
import shutil
import socket
import subprocess
import tempfile
import threading
import time
from collections.abc import Iterator
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "qemu-key.sh"

pytestmark = pytest.mark.skipif(shutil.which("nc") is None, reason="no nc")


class Monitor:
    """A Unix socket server: one connection, its lines kept in ``lines``."""

    def __init__(self, path: Path) -> None:
        self.path = path
        self.lines: list[str] = []
        self.server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.server.bind(str(path))
        self.server.listen(1)
        self.server.settimeout(10)
        self.thread = threading.Thread(target=self._serve, daemon=True)
        self.thread.start()

    def _serve(self) -> None:
        try:
            client, _ = self.server.accept()
        except OSError:
            return
        with client:
            client.settimeout(10)
            client.sendall(b"QEMU 11.1.0 monitor - type 'help' for more information\r\n(qemu) ")
            pending = b""
            while True:
                try:
                    data = client.recv(4096)
                except OSError:
                    break
                if not data:
                    break
                pending += data
                while b"\n" in pending:
                    line, pending = pending.split(b"\n", 1)
                    self.lines.append(line.decode())
                    client.sendall(line + b"\r\n(qemu) ")

    def close(self) -> list[str]:
        self.thread.join(timeout=10)
        self.server.close()
        return self.lines


@pytest.fixture
def work() -> Iterator[Path]:
    """A work directory with a short path: a Unix socket's path is at most 104 bytes on macOS."""
    base = tempfile.gettempdir()
    directory = Path(tempfile.mkdtemp(prefix="qk", dir=base if len(base) < 60 else "/tmp"))
    try:
        yield directory
    finally:
        shutil.rmtree(directory, ignore_errors=True)


def run(*args: str, env: dict[str, str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["bash", str(SCRIPT), *args],
        capture_output=True,
        text=True,
        env={**os.environ, **env},
        timeout=30,
        check=False,
    )


def test_sends_each_key_as_sendkey_100(work: Path) -> None:
    monitor = Monitor(work / "bench.monitor")
    ran = run("-d", "0", "bench", "a", "ret", "shift-a", env={"TVOS_WORK": str(work)})
    lines = monitor.close()
    assert ran.returncode == 0, ran.stderr
    assert lines == ["sendkey a 100", "sendkey ret 100", "sendkey shift-a 100"]


def test_keys_go_one_second_apart_by_default(work: Path) -> None:
    monitor = Monitor(work / "bench.monitor")
    start = time.monotonic()
    ran = run("bench", "x", "y", env={"TVOS_WORK": str(work)})
    elapsed = time.monotonic() - start
    lines = monitor.close()
    assert ran.returncode == 0, ran.stderr
    assert lines == ["sendkey x 100", "sendkey y 100"]
    assert elapsed >= 1.0, elapsed


def test_d_sets_the_delay(work: Path) -> None:
    monitor = Monitor(work / "bench.monitor")
    start = time.monotonic()
    ran = run("-d", "0.3", "bench", "1", "2", "3", env={"TVOS_WORK": str(work)})
    elapsed = time.monotonic() - start
    lines = monitor.close()
    assert ran.returncode == 0, ran.stderr
    assert lines == ["sendkey 1 100", "sendkey 2 100", "sendkey 3 100"]
    assert 0.6 <= elapsed < 3.0, elapsed


def test_the_default_work_directory_is_the_boot_scripts(work: Path) -> None:
    """Without TVOS_WORK, $TMPDIR/darwintv-tvos, as scripts/boot-tvos-qemu.sh has it."""
    (work / "darwintv-tvos").mkdir()
    monitor = Monitor(work / "darwintv-tvos" / "tv.monitor")
    env = {key: value for key, value in os.environ.items() if key != "TVOS_WORK"}
    env["TMPDIR"] = str(work)
    ran = subprocess.run(
        ["bash", str(SCRIPT), "-d", "0", "tv", "spc"],
        capture_output=True,
        text=True,
        env=env,
        timeout=30,
        check=False,
    )
    lines = monitor.close()
    assert ran.returncode == 0, ran.stderr
    assert lines == ["sendkey spc 100"]


def test_a_missing_socket_is_a_clear_error(work: Path) -> None:
    ran = run("-d", "0", "bench", "a", env={"TVOS_WORK": str(work)})
    assert ran.returncode == 1
    assert f"no monitor socket at {work}/bench.monitor" in ran.stderr
    assert "TVOS_USB=1" in ran.stderr


@pytest.mark.parametrize("key", ["a b", "a;quit", "quit\n", ""])
def test_a_key_that_is_not_a_key_name_is_refused(work: Path, key: str) -> None:
    """Nothing but a sendkey of one key name reaches the monitor."""
    monitor = Monitor(work / "bench.monitor")
    ran = run("-d", "0", "bench", "a", key, env={"TVOS_WORK": str(work)})
    monitor.server.close()
    assert ran.returncode == 2
    assert "is not a key name" in ran.stderr
    assert monitor.lines == []


@pytest.mark.parametrize("args", [[], ["bench"], ["-d", "x", "bench", "a"], ["-z", "bench", "a"]])
def test_usage_errors_exit_2(work: Path, args: list[str]) -> None:
    ran = run(*args, env={"TVOS_WORK": str(work)})
    assert ran.returncode == 2
    assert ran.stderr

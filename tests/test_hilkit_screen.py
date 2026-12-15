"""hil-screen: the streamer's state decides a capture before its content does.

An offline streamer (capture stick off the PiKVM's USB bus) draws a placeholder
that is lit like a picture; fifteen captures of the bench said "signal" over it
between 2026-12-11 and 2026-12-14.
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import pytest

from hil_tools.hilkit import screen
from hil_tools.hilkit.config import HilError

STATE = "/api/streamer"
SNAPSHOT = "/api/streamer/snapshot"
NO_PICTURE = "pas de signal (le stick ne fournit aucune image)"
ALL_BLACK = "pas de signal (image toute noire)"

# Two frames, told apart by `analyze` below: the JPEG marker is what the tool checks.
PLACEHOLDER = b"\xff\xd8< NO LIVE VIDEO >"
BLACK = b"\xff\xd8black"


def analyze(data: bytes) -> dict[str, float]:
    """What the real `analyze` said of the two frames on the bench."""
    lit = 0.0178 if data == PLACEHOLDER else 0.0
    return {"width": 1920, "height": 1080, "max": 108.0, "mean": 1.8, "lit": lit}


class PiKVM:
    """The two answers of the PiKVM: the streamer's state, then its snapshot."""

    def __init__(self, online: bool | None, api_ok: bool, picture: bytes) -> None:
        self.online = online
        self.api_ok = api_ok
        self.picture = picture
        self.socket = 0

    def api_get(self, cfg: dict[str, str], path: str, *, retries: int = 2) -> bytes:
        if path == STATE:
            if self.online is None:
                raise HilError(f"PiKVM API {path}: HTTP 503")
            state = {"streamer": {"source": {"online": self.online}}}
            return json.dumps({"result": state}).encode()
        assert path == SNAPSHOT
        if not self.api_ok:
            raise HilError(f"PiKVM API {path}: HTTP 503")
        return self.picture

    def socket_snapshot(
        self, cfg: dict[str, str], command: str, *, binary: bool
    ) -> subprocess.CompletedProcess[bytes]:
        assert binary and "ustreamer.sock" in command
        self.socket += 1
        return subprocess.CompletedProcess([], 0, stdout=self.picture)


def fake_pikvm(
    monkeypatch: pytest.MonkeyPatch, online: bool | None, api_ok: bool, picture: bytes
) -> PiKVM:
    """`hil-screen` talks to a PiKVM of the test instead of the bench's."""
    kvm = PiKVM(online, api_ok, picture)
    monkeypatch.setattr(screen.pikvm, "api_get", kvm.api_get)
    monkeypatch.setattr(screen.ssh, "pikvm", kvm.socket_snapshot)
    monkeypatch.setattr(screen, "analyze", analyze)
    return kvm


@pytest.mark.parametrize(
    ("online", "api_ok", "picture", "signal", "verdict"),
    [
        (True, True, PLACEHOLDER, True, "signal"),
        (False, False, PLACEHOLDER, False, NO_PICTURE),
        (None, False, PLACEHOLDER, False, NO_PICTURE),
        (None, True, PLACEHOLDER, True, "signal"),
        (True, False, PLACEHOLDER, True, "signal"),
        (True, True, BLACK, False, ALL_BLACK),
    ],
    ids=["frame", "offline", "state-lost-api-lost", "state-lost", "socket", "black"],
)
def test_the_state_of_the_streamer_decides(
    monkeypatch: pytest.MonkeyPatch,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
    online: bool | None,
    api_ok: bool,
    picture: bytes,
    signal: bool,
    verdict: str,
) -> None:
    fake_pikvm(monkeypatch, online, api_ok, picture)
    out = tmp_path / "screen.jpg"

    assert screen.capture({}, out) is signal

    assert verdict in capsys.readouterr().out
    assert out.read_bytes() == picture


def test_an_offline_streamer_is_read_through_its_socket(monkeypatch, tmp_path: Path) -> None:
    kvm = fake_pikvm(monkeypatch, online=False, api_ok=False, picture=PLACEHOLDER)

    assert screen.capture({}, tmp_path / "screen.jpg") is False

    assert kvm.socket == 1


def test_an_online_streamer_is_left_alone(monkeypatch, tmp_path: Path, capsys) -> None:
    kvm = fake_pikvm(monkeypatch, online=True, api_ok=True, picture=BLACK)

    screen.capture({}, tmp_path / "screen.jpg")

    assert kvm.socket == 0
    assert "unreadable" not in capsys.readouterr().out


def test_something_that_is_not_a_jpeg_is_refused(monkeypatch, tmp_path: Path) -> None:
    fake_pikvm(monkeypatch, online=True, api_ok=True, picture=b"<html>")

    with pytest.raises(HilError, match="not a JPEG"):
        screen.capture({}, tmp_path / "screen.jpg")

"""hil-screen: HDMI snapshot of the DUT through the PiKVM capture stick.

Without a signal (DUT off or halted) the stick still delivers a black frame
and the stream stays online, so the presence of a signal is decided from the
image content, not from the stream state. When the streamer itself is offline
it receives nothing (the stick off the PiKVM's USB bus), refuses its snapshot
and draws a placeholder, "< NO LIVE VIDEO >", which is lit like a picture: the
streamer's state is read first and decides alone.
"""

from __future__ import annotations

import argparse
import io
import time
from pathlib import Path

from . import pikvm, ssh
from .config import LOG_DIR, HilError, load_config

# Above this luma a pixel counts as lit; JPEG noise on black stays well below.
LIT = 40
# At least this fraction of the picture must be lit to call it a signal
# (0.05 % of a 1080p frame = ~1000 pixels: a text cursor or one line of text).
MIN_LIT = 0.0005


def streamer_online(cfg: dict[str, str]) -> bool | None:
    """Whether the PiKVM's streamer receives frames; None when its state is unreadable."""
    try:
        state = pikvm.api_json(cfg, "/api/streamer")
    except HilError as exc:
        print(f"[hil-screen] streamer state unreadable ({exc})", flush=True)
        return None
    return bool(state.get("streamer", {}).get("source", {}).get("online", False))


def snapshot(cfg: dict[str, str], out: Path) -> tuple[bytes, bool]:
    """Fetch a JPEG into ``out``; API first, ustreamer socket over SSH as fallback.

    The second value says whether the API produced the picture. An offline
    streamer refuses the snapshot (HTTP 503) and its socket answers with the
    streamer's own placeholder.
    """
    from_api = True
    try:
        data = pikvm.api_get(cfg, "/api/streamer/snapshot", retries=0)
    except HilError as exc:
        print(f"[hil-screen] API snapshot failed ({exc}); using the ustreamer socket", flush=True)
        cp = ssh.pikvm(
            cfg,
            "curl -sf --unix-socket /run/kvmd/ustreamer.sock http://localhost/snapshot",
            binary=True,
        )
        data = cp.stdout
        from_api = False
    if not data.startswith(b"\xff\xd8"):
        raise HilError("the PiKVM returned something that is not a JPEG")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    return data, from_api


def analyze(data: bytes) -> dict[str, float]:
    from PIL import Image

    with Image.open(io.BytesIO(data)) as im:
        width, height = im.size
        hist = im.convert("L").histogram()
    total = width * height
    lit = sum(hist[LIT:]) / total
    return {
        "width": width,
        "height": height,
        "max": max(i for i, n in enumerate(hist) if n),
        "mean": sum(i * n for i, n in enumerate(hist)) / total,
        "lit": lit,
    }


def capture(cfg: dict[str, str], out: Path) -> bool:
    """Grab a frame, report the verdict; True when the DUT outputs a signal."""
    online = streamer_online(cfg)
    data, from_api = snapshot(cfg, out)
    st = analyze(data)
    lit = st["lit"] >= MIN_LIT
    if online is False or (online is None and not from_api):
        signal, verdict = False, "pas de signal (le stick ne fournit aucune image)"
    else:
        signal = lit
        verdict = "signal" if lit else "pas de signal (image toute noire)"
    print(
        f"[hil-screen] {out} ({len(data) // 1024} KiB, {st['width']}x{st['height']}): {verdict}; "
        f"lit={st['lit'] * 100:.2f}% max={st['max']:.0f} mean={st['mean']:.2f}",
        flush=True,
    )
    return signal


def cmd_screen(args: argparse.Namespace) -> int:
    cfg = load_config()
    out = (
        Path(args.output)
        if args.output
        else LOG_DIR / f"screen_{time.strftime('%Y%m%d-%H%M%S')}.jpg"
    )
    capture(cfg, out)
    return 0


def add_parser(sub: argparse._SubParsersAction) -> None:  # noqa: SLF001
    p = sub.add_parser("screen", help="HDMI snapshot of the DUT")
    p.add_argument("output", nargs="?", help="JPEG path (default logs/screen_<ts>.jpg)")
    p.set_defaults(func=cmd_screen)

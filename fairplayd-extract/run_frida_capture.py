#!/usr/bin/env python3
"""
Attach Frida hooks for FairPlay key capture.

Targets (in order):
  1. USB iOS device (jailbroken + frida-server, 32-bit userspace for fairplayd.O2)
  2. Local process name `fairplayd` (macOS CoreFP — different binary than fairplayd.O2)

Usage:
  .venv/bin/python run_frida_capture.py
  .venv/bin/python run_frida_capture.py --usb --duration 60
  .venv/bin/python run_frida_capture.py --local-macos --duration 15
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def get_device(usb: bool):
    import frida

    if usb:
        return frida.get_usb_device(timeout=10)
    return frida.get_local_device()


def load_js(usb_ios: bool) -> str:
    if usb_ios:
        return (ROOT / "hook_fairplayd_armv7.js").read_text()
    return (ROOT / "hook_fairplayd_macos_probe.js").read_text()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--usb", action="store_true", help="Use USB iOS device (fairplayd.O2 offsets)")
    parser.add_argument(
        "--local-macos",
        action="store_true",
        help="Attach to macOS CoreFP fairplayd (smoke test only)",
    )
    parser.add_argument("--duration", type=int, default=30, help="Seconds to keep hooks attached")
    parser.add_argument("--output", type=Path, default=ROOT / "frida_capture_log.json")
    parser.add_argument(
        "--spawn-test",
        action="store_true",
        help="Spawn sleep(1) to verify Frida inject (no fairplayd)",
    )
    args = parser.parse_args()

    if not args.usb and not args.local_macos:
        # default: try USB, fall back to local probe
        try:
            import frida

            frida.get_usb_device(timeout=2)
            args.usb = True
        except Exception:
            args.local_macos = True

    import frida

    device = get_device(args.usb)

    if args.spawn_test:
        pid = device.spawn(["/bin/sleep", "120"])
        session = device.attach(pid)
        device.resume(pid)
        print("spawn-test: attached to sleep pid", pid)
        args.local_macos = True
    else:
        target = "fairplayd"
        print(f"device={device.name} type={device.type} target={target} ios_o2_hooks={args.usb}")
        try:
            session = device.attach(target)
        except frida.ProcessNotFoundError:
            print(f"Process {target!r} not running on {device.name}.", file=sys.stderr)
            if args.usb:
                print("On device: ensure fairplayd is up; trigger activation/FairPlay.", file=sys.stderr)
            return 2
        except frida.PermissionDeniedError:
            print(
                f"Permission denied attaching to {target} (pid protected — SIP / root).",
                file=sys.stderr,
            )
            print(
                "macOS: run manually in Terminal:\n"
                f"  cd {ROOT} && sudo .venv/bin/python run_frida_capture.py --local-macos\n"
                "iOS (fairplayd.O2): jailbroken device + frida-server, USB, then:\n"
                f"  cd {ROOT} && .venv/bin/python run_frida_capture.py --usb --duration 120",
                file=sys.stderr,
            )
            return 3

    log: list[str] = []

    def on_message(message, _data):
        if message["type"] == "send":
            line = message["payload"]
            print(line)
            log.append(str(line))
        elif message["type"] == "error":
            print("JS error:", message.get("stack", message), file=sys.stderr)
            log.append("error:" + json.dumps(message))

    script = session.create_script(load_js(args.usb))
    script.on("message", on_message)
    script.load()

    print(f"Hooks active for {args.duration}s …")
    time.sleep(args.duration)

    try:
        exp = script.exports
        caps = exp.listcaptures() if hasattr(exp, "listcaptures") else []
    except Exception:
        caps = []

    session.detach()
    args.output.write_text(json.dumps({"log": log, "captures": caps}, indent=2))
    print(f"Wrote {args.output}")

    if args.local_macos:
        print(
            "\nNote: macOS CoreFP fairplayd is NOT your armv7 fairplayd.O2.\n"
            "For leaf key E3F56EA1… use a USB 32-bit iOS device + hook_fairplayd_armv7.js.\n"
            "Then: python bellcore_recover_rsa.py --m … --sig-correct … --sig-faulty …"
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
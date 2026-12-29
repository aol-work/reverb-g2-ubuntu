#!/usr/bin/env python3
"""Classify HMD vs desktop outputs. Does not assume a Philips or DP-2.

Prints JSON by default. --export prints sh assignments for g2_keep_desktop.sh.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path

HMD_NAME_RE = re.compile(
    r"HP Inc|Reverb|VR3000|HoloLens|QHMD|MSFT.?VR|\bHPN\b|Virtual Reality Headset",
    re.I,
)
HMD_MODE_HINT = {"4320x2160", "2880x1440"}
XORG_DFP_RE = re.compile(
    r"NVIDIA\(GPU-\d+\):\s+(?P<name>.+?)\s+\((?P<dfp>DFP-\d+)\):\s+(?P<state>connected|disconnected)",
)


def _run(cmd, env=None):
    try:
        return subprocess.run(
            cmd, check=False, capture_output=True, text=True, env=env, timeout=15
        )
    except (OSError, subprocess.TimeoutExpired):
        return None


def find_x_env():
    display = os.environ.get("DISPLAY")
    xauth = os.environ.get("XAUTHORITY")
    uid = os.getuid()
    candidates_auth = []
    if xauth:
        candidates_auth.append(xauth)
    runtime = os.environ.get("XDG_RUNTIME_DIR", f"/run/user/{uid}")
    candidates_auth += [
        f"{runtime}/gdm/Xauthority",
        f"{runtime}/.Xauthority",
        os.path.expanduser("~/.Xauthority"),
    ]
    displays = []
    if display:
        displays.append(display)
    x11 = Path("/tmp/.X11-unix")
    if x11.is_dir():
        for sock in sorted(x11.glob("X*")):
            displays.append(f":{sock.name[1:]}")
    for dpy in displays:
        for auth in candidates_auth:
            if auth and not os.access(auth, os.R_OK):
                continue
            env = os.environ.copy()
            env["DISPLAY"] = dpy
            if auth:
                env["XAUTHORITY"] = auth
            r = _run(["xrandr", "--query"], env)
            if r and r.returncode == 0 and "connected" in r.stdout:
                return env
    return None


def edid_monitor_name(edid: bytes) -> str:
    if len(edid) < 128:
        return ""
    names = []
    for off in (54, 72, 90, 108):
        block = edid[off : off + 18]
        if len(block) < 18:
            continue
        if block[0] == 0 and block[1] == 0 and block[3] == 0xFC:
            raw = block[5:18].split(b"\n", 1)[0].split(b"\x00", 1)[0]
            names.append(raw.decode("latin-1", "replace").strip())
    return names[0] if names else ""


def parse_xrandr_prop(text: str):
    outputs = []
    cur = None
    edid_hex = []
    in_edid = False
    for line in text.splitlines():
        m = re.match(r"^(\S+)\s+(connected|disconnected)(.*)$", line)
        if m:
            if cur:
                if edid_hex:
                    try:
                        cur["edid"] = bytes.fromhex("".join(edid_hex))
                    except ValueError:
                        cur["edid"] = b""
                outputs.append(cur)
            rest = m.group(3)
            modes = re.findall(r"(\d+x\d+)", rest)
            geom = re.search(r"(\d+x\d+)\+(\d+)\+(\d+)", rest)
            mm = re.search(r"(\d+)mm\s+x\s+(\d+)mm", rest)
            cur = {
                "output": m.group(1),
                "connected": m.group(2) == "connected",
                "primary": "primary" in rest,
                "current_mode": geom.group(1) if geom else (modes[0] if modes else ""),
                "mm_w": int(mm.group(1)) if mm else None,
                "mm_h": int(mm.group(2)) if mm else None,
                "modes": [],
                "edid": b"",
                "name": "",
                "non_desktop": None,
            }
            edid_hex = []
            in_edid = False
            continue
        if cur is None:
            continue
        if re.match(r"^\s+EDID:", line):
            in_edid = True
            edid_hex = []
            continue
        if in_edid:
            hexline = line.strip()
            if re.fullmatch(r"[0-9a-fA-F]+", hexline):
                edid_hex.append(hexline)
                continue
            in_edid = False
        nd = re.search(r"non-desktop:\s*(\d+)", line)
        if nd:
            cur["non_desktop"] = int(nd.group(1))
        mm = re.match(r"^\s+(\d+x\d+)\s+", line)
        if mm:
            cur["modes"].append(mm.group(1))
    if cur:
        if edid_hex:
            try:
                cur["edid"] = bytes.fromhex("".join(edid_hex))
            except ValueError:
                cur["edid"] = b""
        outputs.append(cur)
    for o in outputs:
        o["name"] = edid_monitor_name(o.get("edid") or b"")
        o.pop("edid", None)
    return outputs


def parse_xorg_dfp():
    names = {}
    logs = [
        Path("/var/log/Xorg.0.log"),
        Path("/var/log/Xorg.1.log"),
        Path.home() / ".local/share/xorg/Xorg.0.log",
        Path.home() / ".local/share/xorg/Xorg.1.log",
    ]
    for p in logs:
        if not p.is_file():
            continue
        try:
            text = p.read_text(errors="replace")
        except OSError:
            continue
        for m in XORG_DFP_RE.finditer(text):
            names[m.group("name").strip()] = {
                "dfp": m.group("dfp"),
                "connected": m.group("state") == "connected",
            }
    return names


def is_hmd(o: dict) -> bool:
    blob = " ".join([o.get("name") or "", o.get("output") or ""])
    if HMD_NAME_RE.search(blob):
        return True
    modes = set(o.get("modes") or [])
    if "4320x2160" in modes and "2880x1440" in modes:
        return True
    return False


def is_aux(o: dict) -> bool:
    """BMC / dummy 0mm panels — not the user desktop."""
    if not o.get("connected"):
        return False
    if is_hmd(o):
        return False
    if o.get("mm_w") == 0 and o.get("mm_h") == 0:
        return True
    return False


def match_dfp(o: dict, dfp_map: dict):
    name = o.get("name") or ""
    if name and name in dfp_map:
        return dfp_map[name]["dfp"]
    for n, info in dfp_map.items():
        if name and name in n:
            return info["dfp"]
        if n and name and n.split("(")[0].strip() in name:
            return info["dfp"]
    # NVIDIA often maps DP-N <-> DFP-N
    m = re.match(r"DP-(\d+)$", o.get("output") or "")
    if m:
        return f"DFP-{m.group(1)}"
    return ""


def detect(env=None):
    env = env or find_x_env()
    outputs = []
    display = (env or {}).get("DISPLAY", os.environ.get("DISPLAY", ""))
    if env:
        r = _run(["xrandr", "--prop"], env)
        if r and r.returncode == 0:
            outputs = parse_xrandr_prop(r.stdout)
    dfp_map = parse_xorg_dfp()
    hmds, desktops, aux = [], [], []
    for o in outputs:
        o["dfp"] = match_dfp(o, dfp_map) if o.get("connected") else ""
        o["kind"] = "disconnected"
        if not o.get("connected"):
            continue
        if is_hmd(o):
            o["kind"] = "hmd"
            hmds.append(o)
        elif is_aux(o):
            o["kind"] = "aux"
            aux.append(o)
        else:
            o["kind"] = "desktop"
            desktops.append(o)

    desktop = None
    for o in desktops:
        if o.get("primary"):
            desktop = o
            break
    if desktop is None and desktops:
        def area(o):
            m = re.match(r"(\d+)x(\d+)", o.get("current_mode") or "")
            return int(m.group(1)) * int(m.group(2)) if m else 0

        desktop = max(desktops, key=area)
    hmd = hmds[0] if hmds else None

    desktop_dfps = [o["dfp"] for o in desktops if o.get("dfp")]
    use_display = ", ".join(dict.fromkeys(desktop_dfps))

    hmd_vk = "HP Inc."
    if hmd and hmd.get("name"):
        # Vulkan names look like "HP Inc. (DP-0)" — allowlist match is a prefix.
        hmd_vk = hmd["name"].split("(")[0].strip() or "HP Inc."
        if hmd_vk.lower().startswith("hp"):
            hmd_vk = "HP Inc."

    return {
        "display": display,
        "desktop_output": (desktop or {}).get("output", ""),
        "desktop_mode": (desktop or {}).get("current_mode", ""),
        "desktop_dfp": (desktop or {}).get("dfp", ""),
        "desktop_name": (desktop or {}).get("name", ""),
        "hmd_output": (hmd or {}).get("output", ""),
        "hmd_dfp": (hmd or {}).get("dfp", ""),
        "hmd_name": (hmd or {}).get("name", ""),
        "hmd_vk_name": hmd_vk,
        "use_display_device": use_display,
        "outputs": [
            {
                "output": o["output"],
                "connected": o["connected"],
                "kind": o["kind"],
                "name": o.get("name", ""),
                "mode": o.get("current_mode", ""),
                "dfp": o.get("dfp", ""),
                "primary": o.get("primary", False),
            }
            for o in outputs
        ],
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--export", action="store_true")
    args = ap.parse_args()
    info = detect()
    if args.export:
        pairs = {
            "REVERB_DISPLAY": info["display"],
            "REVERB_DESKTOP_OUTPUT": info["desktop_output"],
            "REVERB_DESKTOP_MODE": info["desktop_mode"],
            "REVERB_DESKTOP_DFP": info["desktop_dfp"],
            "REVERB_HMD_OUTPUT": info["hmd_output"],
            "REVERB_HMD_VK_NAME": info["hmd_vk_name"],
            "REVERB_USE_DISPLAY_DEVICE": info["use_display_device"],
        }
        for k, v in pairs.items():
            print(f"{k}={shlex.quote(str(v))}")
        return 0
    json.dump(info, sys.stdout, indent=2)
    print()
    return 0


if __name__ == "__main__":
    sys.exit(main())

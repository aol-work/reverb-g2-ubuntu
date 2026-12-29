#!/bin/bash
# Keep the Reverb G2 off the GNOME desktop. Desktop output is detected
# (not assumed to be Philips / DP-2).
set -u
SRC=$(cd "$(dirname "$0")/.." && pwd)

export DISPLAY="${DISPLAY:-:0}"
if [[ -z ${XAUTHORITY:-} ]]; then
  if [[ -r /run/user/${UID}/gdm/Xauthority ]]; then
    export XAUTHORITY=/run/user/${UID}/gdm/Xauthority
  elif [[ -r /run/user/${UID}/.Xauthority ]]; then
    export XAUTHORITY=/run/user/${UID}/.Xauthority
  fi
fi

eval "$(python3 "$SRC/scripts/detect_displays.py" --export 2>/dev/null || true)"
DESKTOP_OUTPUT=${REVERB_DESKTOP_OUTPUT:-}
DESKTOP_MODE=${REVERB_DESKTOP_MODE:-}
HMD_OUTPUT=${REVERB_HMD_OUTPUT:-}

once() {
  local out
  out=$(xrandr --query 2>/dev/null) || return 1
  if [[ -n $DESKTOP_OUTPUT ]] && echo "$out" | grep -q "^${DESKTOP_OUTPUT} connected"; then
    if [[ -n $DESKTOP_MODE ]]; then
      xrandr --output "$DESKTOP_OUTPUT" --primary --mode "$DESKTOP_MODE" --pos 0x0 2>/dev/null || \
        xrandr --output "$DESKTOP_OUTPUT" --primary --pos 0x0 2>/dev/null || true
    else
      xrandr --output "$DESKTOP_OUTPUT" --primary --pos 0x0 2>/dev/null || true
    fi
  fi
  if [[ -z $HMD_OUTPUT ]]; then
    # HMD may only appear after USB wake; treat HP EDID / 4320x2160 as HMD.
    eval "$(python3 "$SRC/scripts/detect_displays.py" --export 2>/dev/null || true)"
    HMD_OUTPUT=${REVERB_HMD_OUTPUT:-}
  fi
  if [[ -n $HMD_OUTPUT ]] && echo "$out" | grep -qE "^${HMD_OUTPUT} connected"; then
    if xrandr --output "$HMD_OUTPUT" --prop 2>/dev/null | grep -q 'non-desktop'; then
      xrandr --output "$HMD_OUTPUT" --prop --set non-desktop 1 2>/dev/null || true
    fi
    xrandr --output "$HMD_OUTPUT" --off 2>/dev/null || true
  fi
}

if [[ ${1:-} == --loop ]]; then
  while true; do
    once || true
    sleep 0.5
  done
else
  once
fi

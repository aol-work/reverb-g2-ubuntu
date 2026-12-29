#!/bin/bash
# Run the OpenXR cube test or the space demo from a desktop terminal.
# Does NOT stop GDM. Put the headset on when the log says HMD ready.
# Ctrl-C stops hello_xr and tears down Monado (no hang).
set -u
if (( EUID == 0 )); then
  echo "Run from an ordinary desktop session without sudo." >&2
  exit 1
fi
# Also suppress inherited file capabilities from older installations.
if ! grep -Eq '^NoNewPrivs:[[:space:]]+1$' /proc/self/status; then
  exec setpriv --no-new-privs bash "$0" "$@"
fi
SRC=$(cd "$(dirname "$0")/.." && pwd)
cd "$SRC" || exit 1
case ${1:-cubes} in
  cubes) client=(hello_xr -g Vulkan) ;;
  space) client=("$SRC/build/space_flight") ;;
  *) echo "Usage: $0 [cubes|space]" >&2; exit 2 ;;
esac
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$UID}"
LOGDIR="$XDG_RUNTIME_DIR/reverb-g2"
umask 077
mkdir -p "$LOGDIR" || exit 1
exec 9>"$LOGDIR/session.lock" || exit 1
flock -n 9 || { echo "A headset demo is already running."; exit 1; }
if pgrep -u "$UID" -x monado-service >/dev/null; then
  echo "Close existing VR apps and stop the running Monado service first."
  exit 1
fi
RESTORE_SOCKET=0
MONADO_BUILD="$SRC/build/monado-integration"
MONADO_BIN="$MONADO_BUILD/src/xrt/targets/service/monado-service"
XR_JSON="$MONADO_BUILD/openxr_monado_local.json"
if [[ ! -r $XR_JSON || ! -x $MONADO_BIN ]]; then
  echo "Run bash scripts/install_desktop_openxr.sh first." >&2
  exit 1
fi
HELLO_SECS=${HELLO_XR_TIMEOUT:-90}

export XDG_CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"
export XDG_DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
unset XRT_COMPOSITOR_NULL
export DISPLAY="${DISPLAY:-:0}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
if [[ -z ${XAUTHORITY:-} ]]; then
  if [[ -r $XDG_RUNTIME_DIR/gdm/Xauthority ]]; then
    export XAUTHORITY=$XDG_RUNTIME_DIR/gdm/Xauthority
  elif [[ -r $XDG_RUNTIME_DIR/.Xauthority ]]; then
    export XAUTHORITY=$XDG_RUNTIME_DIR/.Xauthority
  fi
fi
export XDG_SESSION_TYPE=x11
export XR_RUNTIME_JSON="$XR_JSON"
export XRT_NO_STDIN=1
export XRT_COMPOSITOR_FORCE_NVIDIA=1
export XRT_COMPOSITOR_FORCE_NVIDIA_DISPLAY="HP Inc."
export XRT_COMPOSITOR_DESIRED_MODE="${XRT_COMPOSITOR_DESIRED_MODE:-0}"
export XRT_COMPOSITOR_COMPUTE=1
export XRT_COMPOSITOR_LOG=debug
export XRT_COMPOSITOR_PRINT_MODES=1
export XRT_LOG=info
export WMR_LOG=debug
export WMR_SKIP_FW_CONFIG="${WMR_SKIP_FW_CONFIG:-0}"
export WMR_SLAM=false
export WMR_HANDTRACKING=false

SOCK="$XDG_RUNTIME_DIR/monado_comp_ipc"
HELLO_IN="$LOGDIR/hello_xr.stdin"
KEEP_PID=""
AUDIO_PID=""
MPID=""
HELLO_FD=""
CLEANED=0

say() { printf '%s\n' "$*"; }
log() { printf '%s\n' "$*" | tee -a "$LOGDIR/run.log" >/dev/null; say "$*"; }

kill_pid() {
  local pid=${1:-}
  [[ -n $pid ]] || return 0
  kill "$pid" 2>/dev/null || true
  local i
  for i in 1 2 3 4 5; do
    kill -0 "$pid" 2>/dev/null || return 0
    sleep 0.1
  done
  kill -9 "$pid" 2>/dev/null || true
}

cleanup() {
  [[ $CLEANED -eq 1 ]] && return 0
  CLEANED=1
  trap - INT TERM EXIT
  say "Stopping…"
  if [[ -n $HELLO_FD ]]; then
    eval "exec ${HELLO_FD}>&-" 2>/dev/null || true
    HELLO_FD=""
  fi
  rm -f "$HELLO_IN"
  kill_pid "$AUDIO_PID"
  kill_pid "$KEEP_PID"
  KEEP_PID=""
  kill_pid "$MPID"
  MPID=""
  (( RESTORE_SOCKET )) && timeout 3 systemctl --user start monado.socket >/dev/null 2>&1 || true
  say "Stopped. log: $LOGDIR/run.log"
}

on_int() {
  say ""
  cleanup
  exit 130
}

: >"$LOGDIR/run.log"
trap on_int INT TERM
trap cleanup EXIT

{
  echo "=== start $(date -Is) ==="
  echo "DISPLAY=$DISPLAY XAUTHORITY=${XAUTHORITY:-unset}"
  echo "XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR"
  echo "MONADO_BIN=$MONADO_BIN"
} >>"$LOGDIR/run.log"

if [[ ! -r ${XAUTHORITY:-/dev/null} ]]; then
  say "XAUTHORITY not readable — is a GNOME/X11 session up?"
  exit 1
fi
if ! xrandr --query >/dev/null 2>&1; then
  say "xrandr failed (DISPLAY=$DISPLAY)"
  exit 1
fi

say "Starting Monado (GDM stays up). Wear the headset when it says ready."
if systemctl --user is-active --quiet monado.socket; then
  systemctl --user stop monado.socket || exit 1
  RESTORE_SOCKET=1
fi

bash "$SRC/scripts/g2_keep_desktop.sh" >/dev/null 2>&1 || true
bash "$SRC/scripts/g2_keep_desktop.sh" --loop >"$LOGDIR/keep_desktop.out" 2>&1 &
KEEP_PID=$!

stdbuf -oL -eL "$MONADO_BIN" >"$LOGDIR/monado.out" 2>&1 &
MPID=$!
echo "monado_pid=$MPID" >>"$LOGDIR/run.log"

SOCK_OK=0
for i in $(seq 1 180); do
  if [[ -S $SOCK ]]; then
    say "IPC socket ready."
    SOCK_OK=1
    break
  fi
  if ! kill -0 "$MPID" 2>/dev/null; then
    say "monado-service exited before socket — see $LOGDIR/monado.out"
    exit 1
  fi
  sleep 0.5
done

HMD_READY=0
if [[ $SOCK_OK -eq 1 ]]; then
  for i in $(seq 1 120); do
    if ! kill -0 "$MPID" 2>/dev/null; then
      say "monado died while creating HMD — see $LOGDIR/monado.out"
      break
    fi
    if grep -q 'WMR HMD create complete' "$LOGDIR/monado.out" 2>/dev/null; then
      say "HMD ready. Put the headset on."
      HMD_READY=1
      break
    fi
    if grep -q 'XRT_ERROR_DEVICE_CREATION_FAILED' "$LOGDIR/monado.out" 2>/dev/null; then
      say "HMD create failed — see $LOGDIR/monado.out"
      break
    fi
    sleep 0.5
  done
fi

if [[ $HMD_READY -ne 1 ]] || ! kill -0 "$MPID" 2>/dev/null; then
  say "HMD not ready"
  exit 1
fi

sleep 1
if [[ ${1:-} == space && ${SPACE_VOLUME:-0.65} != 0 ]]; then
  if sink=$(python3 "$SRC/demo/space/speaker.py"); then
    say "Playing ambience on Reverb speakers (PipeWire serial $sink)"
    ffmpeg -nostdin -loglevel error -stream_loop -1 -i "$SRC/demo/space/cabin.flac" \
      -af afade=t=in:d=2 -f s16le -ar 48000 -ac 2 - 2>"$LOGDIR/audio.log" | \
      pw-play --raw --rate=48000 --channels=2 --format=s16 --target="$sink" \
        --properties='{"node.dont-fallback":true,"node.dont-reconnect":true}' \
        --volume="${SPACE_VOLUME:-0.65}" - &
    AUDIO_PID=$!
  fi
fi
duration="up to ${HELLO_SECS}s"
if [[ $HELLO_SECS == 0 ]]; then duration="no timeout"; fi
say "Running ${client[0]} ($duration). Ctrl-C to stop."
rm -f "$HELLO_IN"
mkfifo "$HELLO_IN"
# Hold the FIFO open without `sleep infinity` (that process hung wait on Ctrl-C).
exec {HELLO_FD}<>"$HELLO_IN"
# --foreground: Ctrl-C stops hello_xr immediately; EXIT/INT trap cleans Monado.
timeout --foreground "$HELLO_SECS" env XR_RUNTIME_JSON="$XR_JSON" \
  XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR" \
  stdbuf -oL -eL "${client[@]}" <"$HELLO_IN" >"$LOGDIR/hello_xr.out" 2>&1 || status=$?
if [[ ${status:-0} != 0 && ${status:-0} != 124 ]]; then
  tail "$LOGDIR/hello_xr.out"
  exit "$status"
fi

say "Client finished."
if [[ -f $LOGDIR/hello_xr.out ]]; then
  grep -E 'OrientationTracking|XR_SESSION_STATE_FOCUSED|Error|ERROR' "$LOGDIR/hello_xr.out" | tail -8 || true
fi
echo "=== end $(date -Is) ===" >>"$LOGDIR/run.log"
# EXIT trap runs cleanup

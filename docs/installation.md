# Installation and troubleshooting

## What runs where

Ansible targets localhost. The two playbooks have separate responsibilities.

| Step | Changes |
|---|---|
| `ansible/system.yml` | Installs Ubuntu packages and the active-seat udev rule. Uses administrator privileges. |
| `ansible/site.yml` | Checks the existing NVIDIA driver, fetches and builds Monado, detects displays and writes per-user configuration. |
| Demo launcher | Starts the local service and one client, keeps the headset off the desktop with xrandr and restores the user socket if previously active. |

To run only one part of system setup, use either command from the repo root.

```bash
(cd ansible && ansible-playbook -K system.yml --tags packages)
(cd ansible && ansible-playbook -K system.yml --tags devices)
```

The rule grants active-seat access to the HoloLens Sensors HID and camera
USB device (045e:0659) and the HP companion HID (03f0:0580). It adds
no group memberships. When upgrading from older rules, reboot to clear
temporary device ACLs. Review old group memberships and capabilities
separately. The installer leaves them unchanged.

## Runtime source and files

[The pin](../ansible/group_vars/all.yml) selects
`88f77e66234646036d3dbe8c557d279321bf67de` from the Reverb integration
branch based on [upstream Monado](https://gitlab.freedesktop.org/monado/monado)
revision `911f0a1c4`. The patches include NVIDIA direct display build support,
bounded headset startup waits and orientation-only fallback. The build uses
the exact commit even when the branch advances.

- Checkout and output live in `build/monado-source` and `build/monado-integration`.
- Demo launchers select `build/monado-integration/openxr_monado_local.json`.
- Desktop setup writes `~/.config/openxr/1/active_runtime.json` and
  `~/.config/systemd/user/monado.service.d/reverb-g2.conf`. Save any prior
  versions before setup. Run `bash scripts/install_desktop_openxr.sh --tags monado`
  to build for the demos without writing either user file.
- The service uses `NoNewPrivileges=yes`. The desktop launcher also enables
  the equivalent process flag. A scheduling priority warning alone does
  not indicate failure.
- Keep the checkout in place. If you move it, start from a clean checkout
  and run desktop setup again to regenerate paths.

## Troubleshooting

Run these checks in a terminal in your active desktop session.

```bash
python3 scripts/detect_displays.py
xrandr --query
vulkaninfo --summary
lsusb
loginctl session-status
```

**Repository not found.** Confirm the SSH account has access to
`aol-work/monado` and can read the pinned commit. Ansible disables interactive
Git prompts. Load your key into the SSH agent before starting.

**Monado already running.** Close other VR applications. If an idle service
remains, run `systemctl --user stop monado.service` before retrying.

**Black panels or no rotation.** Check power, GPU DisplayPort and USB.
Try a different USB host controller if the headset lights up without IMU
packets. Keep the desktop's DISPLAY and XAUTHORITY. The default display
mode is 2880 × 1440 at 90 Hz. Mode availability depends on the display link.

**Check logs.** Files for the latest run are private to the user session
and may disappear at logout.

```bash
cd "$XDG_RUNTIME_DIR/reverb-g2"
tail -30 run.log
grep -E 'WMR HMD create complete|IMU packets|ERROR' monado.out | tail
tail -20 hello_xr.out
```

Look for a focused OpenXR session or increasing stereo frame counts.
For audio, check `pw-dump` and `audio.log` if present.

## Undo desktop setup

Quit the demo and stop the user service. Restore your saved configuration
files, or remove only the two user files listed above if the installer
created them. Run `systemctl --user daemon-reload` before removing the
checkout. To undo device access, an administrator can restore the previous
rule or remove the installed `/etc/udev/rules.d/70-reverb-g2.rules`, reload
rules with `sudo udevadm control --reload` and reconnect the headset.
Ubuntu packages remain installed.

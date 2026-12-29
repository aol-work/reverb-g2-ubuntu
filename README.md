# HP Reverb G2 on Ubuntu

Install a pinned Monado OpenXR runtime for NVIDIA desktops. Check stereo
rendering and head rotation with OpenXR cubes, then take a flight through
space with sound on the headset speakers. Both demos run from a desktop
terminal. Controllers are optional.

**Access requirement.** This installer is public. The [patched Monado
repository](https://github.com/aol-work/monado/tree/reverb-g2/integration)
currently requires read access. Check access before installing packages.
You can also use an authorized local Git mirror containing the pinned
commit. The installer does not include Monado source or binaries.

## Before you start

- Use Ubuntu 24.04 or newer with a working NVIDIA driver, Vulkan and an
  active graphical session. The reference machine ran Ubuntu 26.04.1,
  GNOME Wayland with Xwayland and the Ubuntu NVIDIA 580.196.07 open driver.
  A fresh OS install has not yet been validated.
- Connect the headset power supply, DisplayPort directly to the GPU and
  USB 3 to the PC. Close other VR applications.
- Use your ordinary desktop account. Keep the checkout in a permanent,
  writable path without spaces. The generated runtime uses absolute paths.

## Install

### 1. Get the installer and check access

With Git and SSH available, run

```bash
git clone https://github.com/aol-work/reverb-g2-ubuntu.git
cd reverb-g2-ubuntu
nvidia-smi
xrandr --query
git ls-remote --exit-code git@github.com:aol-work/monado.git refs/heads/reverb-g2/integration
```

If SSH prompts for a new host key, check it against
[GitHub's fingerprints](https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/githubs-ssh-key-fingerprints).
For an authorized local mirror, check the mirror instead.

### 2. Install dependencies and headset permissions once

Review [system.yml](ansible/system.yml), [the package list](ansible/tasks/packages.yml)
and [the device rules](udev/70-reverb-g2.rules) before running this step.

```bash
sudo apt update
sudo apt install ansible
(cd ansible && ansible-playbook -K system.yml)
```

Reconnect the headset after installation. The rules request access for the
active local seat. This step also retires the older project rule named
`90-reverb-g2.rules`. See [installation details](docs/installation.md)
for upgrades and selective installation.

### 3. Build and configure the user runtime

```bash
bash scripts/install_desktop_openxr.sh
```

For a local mirror, use the following command instead.

```bash
bash scripts/install_desktop_openxr.sh -e reverb_monado_url=/absolute/path/to/monado.git
```

This selects the local runtime for your user account. Back up any existing
OpenXR configuration first. No NVIDIA driver replacement, kernel patches,
system-wide Xorg edits or privileged Monado binary are required.

## Try the demos

| Demo | Command | Expected result |
|---|---|---|
| OpenXR cubes | `bash scripts/desktop_hello_xr.sh` | Stereo cubes that stay in place as you turn your head. Exits after 90 seconds. |
| Periapsis | `bash scripts/space.sh` | A continuous flight past planets with stereo ambience. Look around independently of the flight path. |

Wait for **HMD ready**, then put on the headset. Use these demos seated.
They use head rotation and stereo eye offsets. Positional tracking and
play-area boundaries are disabled. Press **Ctrl+C** in the terminal to exit.

For a quiet one-minute flight, run

```bash
SPACE_VOLUME=0 HELLO_XR_TIMEOUT=60 bash scripts/space.sh
```

The default flight runs until stopped, at volume 0.65. The sound loop
plays through the Reverb PipeWire sink when available. The flight continues
silently if the sink cannot be found.

See [installation details and troubleshooting](docs/installation.md) for
logs, device access, uninstall steps and the pinned source revision.

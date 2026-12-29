#!/bin/bash
# Dependencies and device rules are separate. See README.md.
set -euo pipefail
if (( EUID == 0 )); then
  echo "Run this as your desktop user without sudo." >&2
  exit 1
fi
cd "$(dirname "$0")/../ansible"
exec ansible-playbook site.yml "$@"

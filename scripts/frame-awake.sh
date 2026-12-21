#!/usr/bin/env bash
# Keeps the Frame awake and tracking while nobody wears it, so pose tests can run over SSH.
# Usage: scripts/frame-awake.sh on|off [SSH_HOST]   (default host: frame)
# "on" raises SteamVR's screen-off timeout to 1 hour and wakes the headset.
# "off" puts the timeout back to SteamVR's default of 5 s, and the headset sleeps soon after.
# Run "off" when done, because the headset stays awake for an hour after "on".
set -euo pipefail

mode="${1:-}"
host="${2:-frame}"
case "$mode" in
    on) timeout=3600 ;;
    off) timeout=5 ;;
    *) echo "Usage: scripts/frame-awake.sh on|off [SSH_HOST]" >&2; exit 2 ;;
esac

ssh "$host" bash -s -- "$mode" "$timeout" <<'EOF'
set -euo pipefail
cd /opt/steamvr/bin/linuxarm64
./vrcmd --set-settings-float power.turnOffScreensTimeout "$2" >/dev/null
# The headset can take about 10 s to leave standby.
if [ "$1" = on ]; then timeout 15 ./vrcmd --handlewakeup >/dev/null 2>&1 || true; fi
./vrcmd --settings-float power.turnOffScreensTimeout
EOF

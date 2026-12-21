#!/usr/bin/env bash
# Checks the KnockThru dev install on the Frame over SSH, with nobody wearing the headset.
# Usage: scripts/frame-check.sh passthrough|cpu|snap [SSH_HOST]   (default host: frame)
#   passthrough  switches Room View off and on, then the style translucent and opaque, and reads each back
#   cpu          runs scripts/measure.sh for 20 s with the panel closed, then 20 s with it open on Home
#   snap         saves each sidebar page of the panel as a PNG in /tmp/knockthru-snaps on this PC
# cpu and snap drive the panel through the test hook, so they need a KNOCKTHRU_TEST_HOOK=1 build.
# Run scripts/frame-awake.sh on first, or the headset sleeps 5 s after the last knock.
set -euo pipefail

mode="${1:-}"
host="${2:-frame}"
here="$(dirname "$0")"

# ssh joins its arguments with spaces, so each one is quoted to survive the remote shell.
frame() { ssh "$host" "bash -s -- $(printf '%q ' "$@")"; }

# Appends test hook commands, then waits for the app to log the last one.
drive() {
    frame "$@" <<'EOF'
set -euo pipefail
log=~/.config/knockthru/application.log
before="$(wc -l < "$log")"
printf '%s\n' "$@" >> ~/.config/knockthru/test-commands
for _ in $(seq 50); do
    sleep 0.1
    tail -n +"$((before + 1))" "$log" | grep -qF "Test: ${*: -1}" && exit 0
done
echo "The app did not run \"${*: -1}\". Is a KNOCKTHRU_TEST_HOOK=1 build running?" >&2
exit 1
EOF
}

case "$mode" in
passthrough)
    frame <<'EOF'
set -uo pipefail
ctl=~/knockthru-dev/knockthru-ctl
vrcmd=/opt/steamvr/bin/linuxarm64/vrcmd
room_view() { "$ctl" --status | sed -n 's/^Room View: //p'; }
style() { "$vrcmd" --settings-int camera.roomViewStyle | sed 's/.*=//'; }

start="$(room_view)"
echo "Room View: $start"
if out="$("$ctl" --toggle 2>&1)"; then
    echo "Room View after one switch: $(room_view)"
    "$ctl" --toggle >/dev/null 2>&1
    echo "Room View after two switches: $(room_view)"
    [ "$(room_view)" = "$start" ] || { echo "FAIL: Room View did not come back to $start"; exit 1; }
elif grep -q "state did not change" <<<"$out"; then
    # SteamVR keeps Room View as it is while nobody wears the headset.
    echo "SKIP: SteamVR ignored the click. It does while nobody wears the headset."
else
    echo "FAIL: $out"; exit 1
fi

first="$(style)"
"$ctl" --style >/dev/null && second="$(style)"
"$ctl" --style >/dev/null && third="$(style)"
echo "Style: $first, then $second, then $third (3 is translucent, 4 is opaque)"
[ "$first" != "$second" ] && [ "$first" = "$third" ] || { echo "FAIL: the style did not switch and come back"; exit 1; }
EOF
    ;;
cpu)
    timeout="$(frame <<<'/opt/steamvr/bin/linuxarm64/vrcmd --settings-float power.turnOffScreensTimeout | sed "s/.*=//"')"
    [ "${timeout%.*}" -gt 60 ] || echo "The headset may sleep during the run. Run scripts/frame-awake.sh on first." >&2
    drive close
    sleep 2
    echo "Panel closed:"
    "$here/measure.sh" 20 "$host" | grep -E "^KnockThru|total|plugged|Battery"
    drive open "click 148 158"
    sleep 2
    echo "Panel open on Home:"
    "$here/measure.sh" 20 "$host" | grep -E "^KnockThru|total|plugged|Battery"
    drive close
    ;;
snap)
    rm -rf /tmp/knockthru-snaps
    mkdir -p /tmp/knockthru-snaps
    frame <<<'rm -rf /tmp/knockthru-snaps && mkdir -p /tmp/knockthru-snaps'
    drive open
    # The sidebar items, at x 148 (see App::run_test_commands in src/app.cpp)
    for page in home:158 knocks:250 actions:326 general:418 updates:494 advanced:586; do
        drive "click 148 ${page#*:}"
        sleep 1
        drive "snapshot /tmp/knockthru-snaps/${page%:*}.png"
    done
    drive close
    sleep 1
    scp -q "$host:/tmp/knockthru-snaps/*.png" /tmp/knockthru-snaps/
    ls /tmp/knockthru-snaps
    ;;
*)
    echo "Usage: scripts/frame-check.sh passthrough|cpu|snap [SSH_HOST]" >&2
    exit 2
    ;;
esac

#!/usr/bin/env bash
# Checks the KnockThru dev install on the Frame over SSH.
# Usage: scripts/frame-check.sh MODE [SSH_HOST]   (default host: frame)
# With nobody wearing the headset:
#   deploy       installs build-arm64/bin (or $KNOCKTHRU_BUILD/bin) as the dev install in ~/knockthru-dev
#   passthrough  switches Room View off and on, then the style translucent and opaque, and reads each back
#   cpu          runs scripts/measure.sh for 20 s with the panel closed, then 20 s with it open on Home
#   snap         saves each sidebar page of the panel as a PNG in /tmp/knockthru-snaps on this PC
#   actions      runs the Dashboard, style, and Peek knock actions through the test hook
#   rollback     updates to a version that stops at start, checks the old one comes back, then redeploys
# With someone wearing the headset:
#   guided       asks for each kind of knock in turn, checks the log, and saves the results to
#                /tmp/knockthru-guided.txt on this PC
# Every mode but deploy and passthrough drives the app through the test hook, so it needs a
# KNOCKTHRU_TEST_HOOK=1 build. actions and guided restore your config.json when they finish.
# Run scripts/frame-awake.sh on first, or an unworn headset sleeps 5 s after the last knock.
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

log_lines() { frame <<<'wc -l < ~/.config/knockthru/application.log'; }

# Waits up to SECONDS for a log line after line FROM that matches PATTERN (grep -E), and prints it.
wait_log() {
    frame "$@" <<'EOF'
from=$1 pattern=$2 seconds=$3
for _ in $(seq $((seconds * 10))); do
    tail -n +"$((from + 1))" ~/.config/knockthru/application.log | grep -E -m1 -- "$pattern" && exit 0
    sleep 0.1
done
exit 1
EOF
}

# Restarts the app, so it reads config.json again, and waits until it takes test commands.
restart() {
    local from
    from="$(log_lines)"
    frame <<<'~/knockthru-dev/knockthru-ctl --install >/dev/null'
    wait_log "$from" "KnockThru .* starting" 30 >/dev/null
    sleep 3
    drive close
}

# Merges JSON into config.json, after keeping the first copy, then restarts the app.
set_config() {
    frame "$1" <<'EOF'
cd ~/.config/knockthru
[ -e config.json.frame-check ] || cp config.json config.json.frame-check
python3 - "$1" <<'PY'
import json, sys
config = json.load(open("config.json"))
for key, value in json.loads(sys.argv[1]).items():
    config[key] = {**config.get(key, {}), **value} if isinstance(value, dict) else value
json.dump(config, open("config.json", "w"), indent=2)
PY
EOF
    restart
}

restore_config() {
    frame <<<'cd ~/.config/knockthru && [ -e config.json.frame-check ] && mv config.json.frame-check config.json' \
        && restart || true
}

failures=0
# Runs one test command and checks the first log line it causes against PATTERN. Leaves that line in `line`.
expect() {
    local from
    from="$(log_lines)"
    drive "$1"
    if line="$(wait_log "$from" "$2|not changed|Ignored" 5)" && grep -qE -- "$2" <<<"$line"; then
        echo "PASS  $1: ${line#*  }"
    else
        echo "FAIL  $1: ${line#*  }"
        failures=$((failures + 1))
    fi
}

deploy() {
    local build from
    build="${KNOCKTHRU_BUILD:-$here/../build-arm64}"
    [ -x "$build/bin/knockthru" ] || { echo "No Frame build in $build. Run scripts/build-arm64.sh" >&2; exit 1; }
    frame <<<'[ -x ~/knockthru-dev/knockthru-ctl ] && ~/knockthru-dev/knockthru-ctl --uninstall >/dev/null; mkdir -p ~/knockthru-dev'
    from="$(log_lines)"
    tar -C "$build/bin" -cf - . | ssh "$host" 'tar -C ~/knockthru-dev -xf -'
    frame <<<'cd ~/knockthru-dev && ./knockthru >/dev/null'
    wait_log "$from" "KnockThru .* starting" 30 | sed 's/^[^ ]* [^ ]*  /Running: /'
}

case "$mode" in
deploy) deploy ;;
actions)
    trap restore_config EXIT
    set_config '{"knock_actions": {"headset": {"2": "dashboard"}, "surface_left": {"2": "style"},
        "surface_right": {"2": "dashboard"}, "finger": {"2": "peek"}}, "peek_seconds": 3}'
    # The dashboard may start open or closed, so the second knock of each pair must give the other state.
    for kind in headset surface_right; do
        expect "action $kind 2" "Dashboard (open|closed)"
        case "$line" in *"Dashboard open"*) expect "action $kind 2" "Dashboard closed" ;;
        *) expect "action $kind 2" "Dashboard open" ;; esac
    done
    expect "action surface 2" "surface knock twice"
    expect "action surface 2" "surface knock twice"
    from="$(log_lines)"
    drive "action finger 2"
    if line="$(wait_log "$from" "Passthrough|Ignored" 10)"; then
        case "$line" in
        *"Passthrough on"*)
            wait_log "$from" "the peek ended" 10 >/dev/null && echo "PASS  Peek: on, then off after 3 s" \
                || { echo "FAIL  Peek did not end"; failures=$((failures + 1)); } ;;
        *"did not change"*) echo "SKIP  Peek: SteamVR ignores Room View clicks while nobody wears the headset" ;;
        *"already on"*) echo "SKIP  Peek: passthrough is on, and it stays on while nobody wears the headset" ;;
        *) echo "FAIL  Peek: ${line#*  }"; failures=$((failures + 1)) ;;
        esac
    else
        echo "FAIL  Peek: no log line"; failures=$((failures + 1))
    fi
    echo "Recenter runs only in guided mode, because it moves the play area to wherever the headset sits."
    exit "$((failures > 0))"
    ;;
rollback)
    next=9.9.9
    out=/tmp/knockthru-rollback
    current="$(frame <<<'grep -aoP "KnockThru \K\S+(?= starting)" ~/.config/knockthru/application.log | tail -1')"
    echo "Building test version $next"
    rm -rf "$out"
    KNOCKTHRU_VERSION=$next KNOCKTHRU_TEST_HOOK=1 "$here/build-arm64.sh" "$out/build" >/dev/null
    python3 "$here/package.py" --build-dir "$out/build" --version $next --output-dir "$out" \
        --base-url https://example.invalid/ >/dev/null
    remote="$(frame <<<'echo $HOME')/knockthru-rollback"
    python3 - "$out/knockthru.framedrop.json" "file://$remote/" <<'PY'
import json, sys
manifest = json.load(open(sys.argv[1]))
for file in manifest["files"]:
    file["url"] = sys.argv[2] + file["url"].rsplit("/", 1)[1]
json.dump(manifest, open(sys.argv[1], "w"))
PY
    frame <<<"rm -rf '$remote' && mkdir -p '$remote'"
    scp -q "$out"/knockthru-$next-linux-arm64.zip "$out/knockthru.framedrop.json" "$host:$remote/"
    update="KNOCKTHRU_UPDATE_MANIFEST=file://$remote/knockthru.framedrop.json ~/knockthru-dev/knockthru-ctl --update"

    echo "Update to $next, which stops at start (about 40 s)"
    frame <<<"echo $next > ~/.config/knockthru/test-fail-start"
    from="$(log_lines)"
    frame <<<"$update" || true
    if wait_log "$from" "Back on $current after $next did not start" 30 >/dev/null \
        && frame <<<'[ ! -e ~/knockthru-dev/.previous ]'; then
        echo "PASS  $current came back after $next did not start"
    else
        echo "FAIL  $current did not come back"; failures=$((failures + 1))
    fi

    echo "Update to $next, which starts this time"
    frame <<<'rm -f ~/.config/knockthru/test-fail-start'
    from="$(log_lines)"
    frame <<<"$update" || true
    if wait_log "$from" "Keeping the update: KnockThru $next is running" 30 >/dev/null \
        && frame <<<'sleep 1; [ ! -e ~/knockthru-dev/.previous ]'; then
        echo "PASS  $next kept, and the old files deleted"
    else
        echo "FAIL  $next was not kept"; failures=$((failures + 1))
    fi
    frame <<<"rm -rf '$remote'"
    deploy
    exit "$((failures > 0))"
    ;;
guided)
    results=/tmp/knockthru-guided.txt
    : >"$results"
    trap restore_config EXIT
    note() { echo "$1" | tee -a "$results"; }
    # Asks for a knock, then waits for it and the action it ran. PATTERN must match the action's line.
    # Leaves the log line count from before the knock in `from`, and the action's line in `line`.
    ask() {
        local prompt="$1" pattern="$2" heard
        while :; do
            from="$(log_lines)"
            echo
            echo ">> $prompt"
            if heard="$(wait_log "$from" "knock (twice|thrice)\)" 30)"; then
                sleep 2
                line="$(frame "$from" <<<'tail -n +"$(($1 + 1))" ~/.config/knockthru/application.log' | grep -E -m1 -- "$pattern|not changed|Ignored" || true)"
                if grep -qE -- "$pattern" <<<"$line"; then note "PASS  $prompt: ${line#*  }"; return; fi
                echo "   Heard: ${heard#*  }"
                echo "   Got:   ${line#*  }"
            else
                echo "   No knock heard in 30 s."
            fi
            read -rp "   r to retry, s to skip: " answer
            [ "$answer" = s ] && { note "FAIL  $prompt: ${line:-no knock heard}"; return; }
        done
    }
    # Asks a yes or no question about what the headset shows, with an optional note.
    look() {
        local answer text
        echo
        read -rp ">> $1 [y/n] " answer
        [ "$answer" = y ] && note "PASS  $1" && return
        read -rp "   What is wrong? " text
        note "FAIL  $1: $text"
    }
    # Every kind is turned on, because the Knocks page may have some off.
    set_config '{"knock_types": ["together", "surface", "headset", "finger"],
        "knock_actions": {"together": {"2": "passthrough", "3": "style"},
        "surface": {"2": "passthrough", "3": "style"}, "headset": {"2": "passthrough", "3": "style"},
        "finger": {"2": "passthrough", "3": "style"}}}'
    echo "Put on the headset. Each step waits 30 s for your knock."
    ask "Knock twice, any way" "Passthrough (on|off)"
    ask "Knock twice again" "Passthrough (on|off)"
    ask "Knock thrice" "knock thrice\)"
    ask "Knock thrice again, to switch the style back" "knock thrice\)"
    ask "Knock twice with a finger on the side of the headset" "Passthrough (on|off)"
    ask "Knock twice with a finger again" "Passthrough (on|off)"

    set_config '{"knock_actions": {"headset": {"2": "dashboard", "3": "recenter"},
        "surface_left": {"2": "peek"}, "surface_right": {"2": "style"}}, "peek_seconds": 10}'
    echo
    echo "Now the headset knocks open the dashboard and recenter, and the hands differ on a surface."
    # The dashboard may start open or closed, so the second knock must give the other state.
    ask "Knock twice on the headset with a controller" "Dashboard (open|closed)"
    case "$line" in *"Dashboard open"*) next=closed ;; *) next=open ;; esac
    ask "Knock twice on the headset again" "Dashboard $next"
    ask "Turn your head to one side, then knock thrice on the headset" "Recentered"
    look "Did the view recenter the way the Frame's own recenter does?"
    ask "With passthrough off, knock twice on a surface with the left controller (Peek)" "Passthrough on"
    echo "   Wait about 10 s."
    if wait_log "$from" "the peek ended" 15 >/dev/null; then note "PASS  Peek ended by itself"
    else note "FAIL  Peek did not end after 10 s"; fi
    ask "Knock twice on a surface with the left controller, to peek again" "Passthrough on"
    ask "Within 10 s, knock twice more to end the peek early" "Ending the peek"
    ask "Knock twice on a surface with the right controller (style)" "surface knock twice\)"
    ask "Knock twice on a surface with the right controller again" "surface knock twice\)"

    echo
    echo "Last, a look at the new screens. Open the KnockThru tab."
    look "Actions: are there two surface rows, Left hand and Right hand?"
    look "Actions: does the picker list Dashboard, Recenter, and Peek for 10 s?"
    look "Advanced, Live: knock softly with a finger. Do near misses say why, such as Head changed course?"
    look "Do the dividers and the rest of the panel look right?"
    look "Updates: do the 1.4.0 notes read well?"
    echo
    echo "Results saved to $results:"
    cat "$results"
    ;;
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
    echo "Usage: scripts/frame-check.sh deploy|passthrough|cpu|snap|actions|rollback|guided [SSH_HOST]" >&2
    exit 2
    ;;
esac

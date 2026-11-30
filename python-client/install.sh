#!/bin/bash
# Manage scheduled BLE PWM commands as two macOS LaunchAgents.
set -euo pipefail

# ---- Schedule configuration ----
LABEL="com.ble-pwm-auto"
PYTHON_SCRIPT_NAME="ble_pwm_client.py"
WEEKDAYS=(1 2 3 4 5)  # Sunday=0, Monday=1, ... Saturday=6
MORNING_TIME="09:15"
MORNING_ARG="25"
EVENING_TIME="18:30"
EVENING_ARG="0"
# --------------------------------

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
PYTHON_SCRIPT="$SCRIPT_DIR/$PYTHON_SCRIPT_NAME"
LAUNCH_AGENTS_DIR="$HOME/Library/LaunchAgents"
LOG_DIR="$HOME/Library/Logs/BLE_PWM_Client"
DOMAIN="gui/$(id -u)"
JOBS=(morning evening)

usage() {
    cat <<USAGE
Usage: $(basename "$0") COMMAND [morning|evening]
  generate    Generate JSON and plist files locally (no registration)
  install     Generate and register both scheduled jobs
  start       Enable and register both jobs (no immediate execution)
  stop        Disable and unload both jobs
  restart     Stop and start both jobs
  status      Show registration status and installed schedules
  run         Execute one installed job now (morning or evening required)
  logs        Show stdout and stderr logs
  follow      Follow logs
  unlogs      Clear logs
  uninstall   Disable, unload and remove installed plists
  plist       Show installed plist paths
  schedule    Show configured schedule
Environment: PYTHON_BIN=/path/to/python3
USAGE
}
die() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf '==> %s\n' "$*"; }
service() { printf '%s/%s.%s\n' "$DOMAIN" "$LABEL" "$1"; }
installed_plist() { printf '%s/%s.%s.plist\n' "$LAUNCH_AGENTS_DIR" "$LABEL" "$1"; }
is_loaded() { launchctl print "$(service "$1")" >/dev/null 2>&1; }
resolve_python() {
    local candidate="${PYTHON_BIN:-}"
    if [[ -z "$candidate" ]]; then
        candidate="$(command -v python3 || true)"
    fi
    [[ -n "$candidate" && -x "$candidate" ]] || die 'Set PYTHON_BIN to an executable Python interpreter.'
    printf '%s/%s\n' "$(cd -- "$(dirname -- "$candidate")" && pwd)" "$(basename -- "$candidate")"
}
check_python_environment() {
    "$1" -c 'import bleak' >/dev/null 2>&1 || die "bleak is unavailable in $1; install with: $1 -m pip install bleak"
}
show_schedule() {
    printf 'Weekdays (0=Sun): %s\n' "${WEEKDAYS[*]}"
    printf 'Morning: %s  %s %s\n' "$MORNING_TIME" "$PYTHON_SCRIPT_NAME" "$MORNING_ARG"
    printf 'Evening: %s  %s %s\n' "$EVENING_TIME" "$PYTHON_SCRIPT_NAME" "$EVENING_ARG"
}
generate_files() {
    local python_bin="$1"
    [[ -f "$PYTHON_SCRIPT" ]] || die "Python script not found: $PYTHON_SCRIPT"
    mkdir -p "$LOG_DIR"
    # Python handles JSON/XML escaping, including paths with spaces.
    "$python_bin" - "$LABEL" "$python_bin" "$PYTHON_SCRIPT" "$SCRIPT_DIR" "$LOG_DIR" \
        "$MORNING_TIME" "$MORNING_ARG" "$EVENING_TIME" "$EVENING_ARG" "${WEEKDAYS[@]}" <<'PY'
import json
import plistlib
import re
import sys
from pathlib import Path

label, interpreter, script, workdir, logdir, mt, ma, et, ea, *days = sys.argv[1:]
weekdays = list(dict.fromkeys(map(int, days)))
if not weekdays or any(d not in range(7) for d in weekdays):
    raise SystemExit("Invalid WEEKDAYS: use integers 0 through 6")
configs = []
for job, time, arg in (("morning", mt, ma), ("evening", et, ea)):
    if not re.fullmatch(r"(?:[01][0-9]|2[0-3]):[0-5][0-9]", time):
        raise SystemExit(f"Invalid time: {time}")
    if not re.fullmatch(r"[0-9]+", arg) or not 0 <= int(arg) <= 100:
        raise SystemExit(f"Invalid PWM percentage: {arg}")
    hour, minute = map(int, time.split(":"))
    name = f"{label}.{job}"
    config = {
        "Label": name,
        "ProgramArguments": [interpreter, script, arg],
        "WorkingDirectory": workdir,
        "StartCalendarInterval": [
            {"Weekday": day, "Hour": hour, "Minute": minute} for day in weekdays
        ],
        "ProcessType": "Background",
        "StandardOutPath": str(Path(logdir) / f"{job}.stdout.log"),
        "StandardErrorPath": str(Path(logdir) / f"{job}.stderr.log"),
    }
    configs.append((name, config))
for name, config in configs:
    base = Path(workdir) / name
    json_path = Path(str(base) + ".json")
    plist_path = Path(str(base) + ".plist")
    json_path.write_text(json.dumps(config, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
    with plist_path.open("wb") as fp:
        plistlib.dump(config, fp, sort_keys=False)
    plist_path.chmod(0o600)
    print(f"Generated {json_path}\nGenerated {plist_path}")
PY
    local job
    for job in "${JOBS[@]}"; do
        plutil -lint "$SCRIPT_DIR/$LABEL.$job.plist" >/dev/null
    done
}
bootout_if_loaded() {
    if is_loaded "$1"; then launchctl bootout "$(service "$1")"; fi
}
start_service() {
    local job path
    for job in "${JOBS[@]}"; do
        [[ -f "$(installed_plist "$job")" ]] || die "Not installed. Run: $0 install"
    done
    for job in "${JOBS[@]}"; do
        path="$(installed_plist "$job")"
        launchctl enable "$(service "$job")"
        if ! is_loaded "$job"; then launchctl bootstrap "$DOMAIN" "$path"; fi
        info "Scheduled: $(service "$job")"
    done
}
install_service() {
    local python_bin job path
    python_bin="$(resolve_python)"
    check_python_environment "$python_bin"
    generate_files "$python_bin"
    mkdir -p "$LAUNCH_AGENTS_DIR"
    for job in "${JOBS[@]}"; do
        bootout_if_loaded "$job"
        path="$(installed_plist "$job")"
        # Remove old symlinks before copying to avoid overwriting their targets.
        if [[ -L "$path" ]]; then rm "$path"; fi
        /usr/bin/install -m 600 "$SCRIPT_DIR/$LABEL.$job.plist" "$path"
    done
    start_service
    show_schedule
}
stop_service() {
    local job
    for job in "${JOBS[@]}"; do
        launchctl disable "$(service "$job")"
        bootout_if_loaded "$job"
        info "Disabled: $(service "$job")"
    done
}
status_service() {
    local job path
    for job in "${JOBS[@]}"; do
        path="$(installed_plist "$job")"
        printf '\n===== %s =====\n' "$job"
        if is_loaded "$job"; then launchctl print "$(service "$job")"; else printf 'Not loaded\n'; fi
        if [[ -f "$path" ]]; then
            printf '\nInstalled schedule and arguments:\n'
            plutil -extract StartCalendarInterval json -o - "$path"
            printf '\n'
            plutil -extract ProgramArguments json -o - "$path"
            printf '\n'
        fi
    done
}
run_service() {
    local job="${1:-}"
    case "$job" in morning|evening) ;; *) die 'Specify morning or evening';; esac
    is_loaded "$job" || die "Job not loaded: $job"
    launchctl kickstart "$(service "$job")"
}
logs() {
    local job stream file
    mkdir -p "$LOG_DIR"
    local files=()
    for job in "${JOBS[@]}"; do
        for stream in stdout stderr; do
            file="$LOG_DIR/$job.$stream.log"
            touch "$file"
            files+=("$file")
        done
    done
    if [[ "$1" == follow ]]; then tail -n 50 -F "${files[@]}"; else tail -n 50 "${files[@]}"; fi
}
unlogs() {
    local job stream file
    for job in "${JOBS[@]}"; do
        for stream in stdout stderr; do
            file="$LOG_DIR/$job.$stream.log"
            if [[ -f "$file" ]]; then : > "$file"; fi
        done
    done
}
uninstall_service() {
    local job
    stop_service
    for job in "${JOBS[@]}"; do rm -f "$(installed_plist "$job")"; done
    info 'Uninstalled; project configuration and logs retained.'
}
case "${1:-}" in
    generate) generate_files "$(resolve_python)";;
    install) install_service;;
    start) start_service;;
    stop) stop_service;;
    restart) stop_service; start_service;;
    status) status_service;;
    run) run_service "${2:-}";;
    log|logs) logs show;;
    follow) logs follow;;
    unlog|unlogs) unlogs;;
    uninstall|remove) uninstall_service;;
    plist) for job in "${JOBS[@]}"; do installed_plist "$job"; done;;
    schedule) show_schedule;;
    help|-h|--help|'') usage;;
    *) usage >&2; exit 2;;
esac

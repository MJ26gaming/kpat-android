#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

if (( $# < 3 || $# > 4 )); then
    printf 'Usage: %s SERIAL|auto APK OUTPUT_DIR [PACKAGE]\n' "$0" >&2
    exit 2
fi
apk=$2
output=$3
package=${4:-org.kde.kpat.mobile}
if [[ ! -f $apk ]]; then
    printf 'APK does not exist: %s\n' "$apk" >&2
    exit 2
fi
case "$package" in
    org.kde.kpat.mobile|org.kde.kpat.widgetssmoke) ;;
    *) printf 'Expected the KPat Mobile or Widgets smoke package.\n' >&2; exit 2 ;;
esac

adb_command=${ADB:-adb}
serial=$1
if [[ $serial == auto ]]; then
    devices=$("$adb_command" devices -l)
    mapfile -t wireless < <(awk '$2 == "device" && ($1 ~ /[.]_adb-tls-connect[.]_tcp[.]?$/ || $1 ~ /:[0-9]+$/) {print $1}' <<< "$devices")
    if (( ${#wireless[@]} != 1 )); then
        printf 'Expected one authorized wireless device, found %s. Select its serial explicitly.\n' "${#wireless[@]}" >&2
        exit 1
    fi
    serial=${wireless[0]}
fi
adb=("$adb_command" -s "$serial")
"${adb[@]}" get-state
"${adb[@]}" install -r "$apk"
activity=$("${adb[@]}" shell cmd package resolve-activity --brief \
    -a android.intent.action.MAIN -c android.intent.category.LAUNCHER "$package" | tail -n 1 | tr -d '\r')
if [[ $activity != "$package/"* ]]; then
    printf 'No launcher activity resolved for %s.\n' "$package" >&2
    exit 1
fi
mkdir -p "$output"
"${adb[@]}" shell am start -W -n "$activity" | tee "$output/launch.txt"
grep -Fxq 'Status: ok' "$output/launch.txt"
# Filter on the phone so only the KPat foreground check reaches the host.
if ! "${adb[@]}" shell "dumpsys activity activities | grep -F topResumedActivity | grep -Fq '$package/'"; then
    printf 'KPat is not the resumed activity. Unlock the device and retry the capture.\n' >&2
    exit 1
fi
pid=$("${adb[@]}" shell pidof -s "$package" | tr -d '\r')
[[ $pid =~ ^[0-9]+$ ]]
"${adb[@]}" exec-out screencap -p > "$output/screen.png"
"${adb[@]}" logcat --pid="$pid" -d > "$output/logcat.txt"
"${adb[@]}" shell 'wm size; wm density; getconf PAGE_SIZE' > "$output/display.txt"
printf 'Captured launch, screenshot, logcat and display data in %s.\n' "$output"

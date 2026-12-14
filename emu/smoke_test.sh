#!/bin/sh
# Emulator smoke test: boot ./dpsemu and drive it with dpsctl over UDP, as
# described in README.md. Needs python3 with pyserial (for dpsctl).
# Usage: emu/smoke_test.sh [emulator binary, default ./dpsemu]
set -u
cd "$(dirname "$0")"
${1:-./dpsemu} -u < /dev/null > dpsemu.log 2>&1 &
EMU=$!
trap 'kill $EMU 2>/dev/null' EXIT
sleep 1

DPSCTL="python3 ../dpsctl.py -d 127.0.0.1"
fail=0
check() { # check <description> <expected text> <command...>
    desc=$1; expected=$2; shift 2
    out=$("$@" 2>&1)
    if printf '%s\n' "$out" | grep -q "$expected"; then
        echo "ok   - $desc"
    else
        echo "FAIL - $desc: expected '$expected', got:"; printf '%s\n' "$out" | sed 's/^/       /'
        fail=1
    fi
}

check "lists the functions" "cv and cc" $DPSCTL -F
check "selects CV and sets voltage" "voltage: ok" $DPSCTL -f cv -p voltage=5000 current=500
check "enables the output" "" $DPSCTL -o on
check "reports the settings" "voltage  : 5000" $DPSCTL -q
check "reports the output as on" "cv (on)" $DPSCTL -q
check "disables the output" "" $DPSCTL -o off
check "reports the output as off" "cv (off)" $DPSCTL -q
exit $fail

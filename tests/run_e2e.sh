#!/bin/sh
# run_e2e.sh <switchsim_host binary> <script file>
#
# Pipes a script of console commands into the real program and checks the
# transcript. The checks depend on which script it is (chosen by file name):
#   e2e_session.txt  autoname on; plugs, pings, a VLAN move, unplug
#   e2e_prompts.txt  autoname off; the identity prompts are answered from the
#                    script (one custom name, one default accepted with Enter)
# Fails (non-zero exit) unless the program exits with status 0 and every
# expected marker is present.

if [ $# -ne 2 ]; then
    echo "usage: $0 <binary> <script>" >&2
    exit 2
fi
bin=$1
script=$2

out=$(mktemp "${TMPDIR:-/tmp}/switchsim_e2e.XXXXXX") || exit 2
trap 'rm -f "$out"' EXIT

"$bin" < "$script" > "$out" 2>&1
status=$?
failed=0

fail() { echo "E2E FAIL: $1"; failed=1; }
has()  { grep -Fq -- "$1" "$out" || fail "missing: $1"; }
count_at_least() {   # count_at_least <min> <fixed string>
    n=$(grep -Fc -- "$2" "$out")
    [ "$n" -ge "$1" ] || fail "expected at least $1 x '$2', found $n"
}

[ "$status" -eq 0 ] || fail "exit status $status (expected 0)"

case "$(basename "$script")" in
e2e_session.txt)
    # three devices came up, each narrated by the physical layer
    count_at_least 3 "link UP (simulated)"
    # same-VLAN ping, routed ping, and ping after moving port 2 to VLAN 20
    has "result: ping 192.168.10.12 succeeded"
    has "result: ping 192.168.20.13 succeeded"
    count_at_least 2 "result: ping 192.168.20.13 succeeded"
    # the one ping that must fail (nobody owns .99)
    has "result: ping 192.168.10.99 got NO reply"
    # flooding stays inside the broadcast domain
    has "not sent to  : port 3, VLAN 20 is a different broadcast domain"
    has "not sent to  : port 1, VLAN 10 is a different broadcast domain"
    # routing: the TTL goes down by one
    has "TTL 64 -> 63"
    # the VLAN move happened
    has "Port 2 moves to VLAN 20"
    # unplug removed the host and flushed its MAC
    has "MAC table: flushed 1 dynamic entry learned on port 1"
    has "link light for port 1 switched off"
    # a line containing raw arrow-key escape bytes around "ports" must still run
    # "ports" (its table header appears after the unplug) and must not be
    # reported as an unknown command
    has "switch> ports"
    awk '/^switch> ports/{f=1} f' "$out" | grep -Fq "simulated    down" \
        || fail "the escape-sequence line did not run 'ports' (no table after it)"
    grep -Fq "unknown command" "$out" && fail "an escape-sequence line was reported as an unknown command"
    # after the last prompt ('mac' table), the unplugged MAC must be gone
    # while the other two remain
    tail_part=$(awk '/^switch> mac/{found=1} found' "$out")
    echo "$tail_part" | grep -Fq "0E:E2:DF:91:4C:EF" && fail "unplugged MAC still in the table"
    echo "$tail_part" | grep -Fq "dynamic" || fail "no dynamic entries left in the final table"
    echo "$tail_part" | grep -Fq "B6:D8:D2:95:D8:92" || fail "port 2's MAC missing in the final table"
    ;;
e2e_prompts.txt)
    has "Manufacturer [Apple]: Acme"
    has "Device name: \"Acme Widget 9000\""
    # port 2: both prompts answered with an empty line -> the presets
    has "Device name: \"Dell Latitude 7440\""
    has "Attached hosts"
    ;;
*)
    fail "unknown script name: $script"
    ;;
esac

if [ "$failed" -ne 0 ]; then
    echo "---- transcript (last 60 lines) ----"
    tail -n 60 "$out"
    exit 1
fi
echo "E2E OK: $(basename "$script")"

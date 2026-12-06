#!/bin/sh
# host-tap.sh up|down - a persistent tap 'aros0' in the host's own network namespace, owned by the
# user, 192.168.166.1/24, no bridge to anything (as aros-matter's tools/tap-up.sh). Used by
# run_amiga.py with AROS_HOST_TAP=1 when the host's own services must see the emulated AROS: Avahi
# for discovery, an agent with Internet access (ISSUE-0014). Needs sudo. See docs/test-benches.md.
set -eu
case "${1:-up}" in
up)
    ip link show aros0 >/dev/null 2>&1 || sudo ip tuntap add dev aros0 mode tap user "$(id -un)"
    ip -4 addr show dev aros0 | grep -q 192.168.166.1 || sudo ip addr add 192.168.166.1/24 dev aros0
    sudo ip link set aros0 up
    ip -6 addr show dev aros0 scope link | grep -q inet6 || sudo ip -6 addr add fe80::1/64 dev aros0 nodad
    ip -br addr show aros0 ;;
down)
    sudo ip link del aros0 ;;
esac

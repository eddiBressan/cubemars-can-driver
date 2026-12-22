#!/usr/bin/env bash
set -e
IFACE="${1:-can0}"
BITRATE="${2:-1000000}"

SUDO=""
if [ "$(id -u)" -ne 0 ]; then
    SUDO="sudo"
fi

$SUDO ip link set "$IFACE" down 2>/dev/null || true
$SUDO ip link set "$IFACE" type can bitrate "$BITRATE" restart-ms 100
$SUDO ip link set "$IFACE" txqueuelen 64
$SUDO ip link set "$IFACE" up
echo "$IFACE attivo a $BITRATE bps (txqueuelen 64, restart-ms 100)."

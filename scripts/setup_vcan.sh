#!/usr/bin/env bash
set -e

sudo modprobe vcan
sudo ip link add dev vcan0 type vcan 2>/dev/null || true
sudo ip link set up vcan0
echo "vcan0 attivo e pronto per i test."

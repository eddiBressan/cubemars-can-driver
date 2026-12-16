#!/usr/bin/env bash
set -e
sudo ip link set can0 down 2>/dev/null || true
sudo ip link set can0 type can bitrate 1000000
sudo ip link set can0 up
echo "can0 attivo a 1 Mbps."
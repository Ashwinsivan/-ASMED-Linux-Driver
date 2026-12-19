#!/usr/bin/env bash

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEV="/dev/asmed"
MODULE="asmed_driver"

MODULE_WAS_LOADED=0

# Check root privileges
if [[ $EUID -ne 0 ]]; then
    echo "ERROR: Run using sudo: sudo $0" >&2
    exit 1
fi

echo "======================================"
echo " ASMED DRIVER SMOKE TEST"
echo "======================================"

# Check whether the module is already loaded
if lsmod | grep -q "^${MODULE}[[:space:]]"; then
    MODULE_WAS_LOADED=1
    echo "[INFO] ASMED driver is already loaded."
else
    echo "[INFO] Building kernel module..."
    make -C "$ROOT/driver"

    echo "[INFO] Loading ASMED driver..."
    insmod "$ROOT/driver/asmed_driver.ko"
fi

# Cleanup only if this script loaded the module
cleanup() {
    if [[ $MODULE_WAS_LOADED -eq 0 ]]; then
        echo "[INFO] Unloading ASMED driver..."
        rmmod "$MODULE" 2>/dev/null || true
    fi
}

trap cleanup EXIT

# Wait for device node
echo "[INFO] Waiting for /dev/asmed..."

for _ in $(seq 1 30); do
    if [[ -c "$DEV" ]]; then
        break
    fi
    sleep 0.1
done

if [[ ! -c "$DEV" ]]; then
    echo "[FAIL] Device node /dev/asmed not found."
    exit 1
fi

echo "[PASS] Character device detected."

# Build userspace application
echo "[INFO] Building userspace utility..."
make -C "$ROOT/userspace"

# Configure thresholds
echo "[INFO] Configuring sensor thresholds..."

"$ROOT/userspace/asmedctl" config 70000 11500

# Monitor sensor events
echo "[INFO] Reading sensor events..."

"$ROOT/userspace/asmedctl" monitor 3

# Read statistics
echo "[INFO] Reading driver statistics..."

"$ROOT/userspace/asmedctl" stats

# Verify sysfs attributes
echo "[INFO] Checking sysfs attributes..."

TEMP_LIMIT=$(cat /sys/class/asmed/asmed/temperature_limit_mc)
BATT_LIMIT=$(cat /sys/class/asmed/asmed/battery_low_mv)

echo "Temperature limit: $TEMP_LIMIT"
echo "Battery low limit: $BATT_LIMIT"

if [[ "$TEMP_LIMIT" != "70000" ]]; then
    echo "[FAIL] Temperature threshold verification failed."
    exit 1
fi

if [[ "$BATT_LIMIT" != "11500" ]]; then
    echo "[FAIL] Battery threshold verification failed."
    exit 1
fi

echo "[PASS] Sysfs threshold verification successful."

# Reset driver
echo "[INFO] Resetting driver counters and event queue..."

"$ROOT/userspace/asmedctl" reset

echo
echo "======================================"
echo "       ASMED SMOKE TEST PASSED"
echo "======================================"

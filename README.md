# ASMED – Automotive Sensor Monitoring and Event Driver

ASMED is an educational Linux kernel character-device driver that models an automotive sensor interface. It is deliberately a **virtual sensor**: it generates deterministic temperature, battery-voltage and motor-speed samples so the kernel/user-space interface can be developed and tested without a physical board.

## Features

- Out-of-tree loadable kernel module and dynamically allocated character-device number.
- `/dev/asmed` character device with `read`, `write`, `poll` and `unlocked_ioctl` operations.
- Periodic virtual sensor producer using delayed work.
- Fixed-size ring buffer with drop-oldest policy.
- Blocking and non-blocking reads (`O_NONBLOCK`).
- Mutex-protected shared state and wait-queue notification.
- IOCTL commands to configure thresholds, query counters and reset the queue/counters.
- Sysfs threshold attributes under `/sys/class/asmed/asmed/`.
- C user-space utility and smoke-test script.

## Requirements

- Ubuntu or another Linux distribution with a matching kernel build tree/headers.
- GCC, make and standard development tools.
- Permission to load kernel modules (root/sudo).

On Ubuntu:

```sh
sudo apt update
sudo apt install build-essential linux-headers-$(uname -r)
```

Check the build tree:

```sh
uname -r
ls -ld /lib/modules/$(uname -r)/build
```

## Build

```sh
make -C driver
make -C userspace
```

## Run

```sh
sudo insmod driver/asmed_driver.ko
ls -l /dev/asmed
./userspace/asmedctl monitor 10
./userspace/asmedctl config 85000 11500
./userspace/asmedctl stats
./userspace/asmedctl reset
```

Unload:

```sh
sudo rmmod asmed_driver
```

Kernel log:

```sh
dmesg | tail -n 30
```

## Sysfs

```sh
cat /sys/class/asmed/asmed/temperature_limit_mc
cat /sys/class/asmed/asmed/battery_low_mv
sudo sh -c 'echo 90000 > /sys/class/asmed/asmed/temperature_limit_mc'
```

## Smoke test

```sh
sudo ./tests/smoke_test.sh
```

The script builds the module and utility, loads the module, configures thresholds, reads sample events, checks statistics and sysfs, then unloads the module. Run only in a disposable development VM because kernel modules execute with kernel privileges.

## Device interface

`read()` returns one `struct asmed_event` per call. Each event contains a monotonically increasing sequence number, temperature in milli-degrees Celsius, battery voltage in millivolts, motor speed in RPM and fault flags. Reads block when the queue is empty unless the file was opened with `O_NONBLOCK`. `poll()` reports readability when at least one event is queued.

`write()` accepts exactly one `struct asmed_config`. The same configuration is available through `ASMED_IOC_SET_CONFIG` and sysfs. IOCTL commands are defined in `driver/asmed.h`:

- `ASMED_IOC_SET_CONFIG`
- `ASMED_IOC_GET_CONFIG`
- `ASMED_IOC_GET_STATS`
- `ASMED_IOC_RESET`

## Important limitations and engineering notes

- This is a software-only demonstration, not a production automotive driver and not safety-certified.
- The sensor source is simulated in delayed work; no I2C/SPI/GPIO hardware is controlled.
- A production driver would normally bind to a real device through the device model (often platform/I2C/SPI), use Device Tree where applicable, and consider the Linux driver subsystem best suited to the hardware (for example hwmon, IIO or input) rather than inventing a private interface.
- The current event queue is shared by all readers: events are consumed by whichever reader reads first.
- Kernel APIs can vary across versions. The class creation API has a compatibility branch for kernels before/after 6.4; build against the exact target kernel headers.
- Review and test on your own Ubuntu VM before claiming the project as completed or hardware-validated.

## Suggested GitHub repository description

Educational Linux kernel character-device driver demonstrating user/kernel communication, IOCTL, sysfs, buffering, synchronization, wait queues and poll-based event notification using a simulated automotive sensor source.

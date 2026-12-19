# ASMED architecture and interview notes

## Data path

1. Delayed work creates a virtual sensor sample once per second.
2. Thresholds are evaluated and fault bits are attached to the sample.
3. The sample is appended to a fixed-size ring buffer. If full, the oldest sample is discarded and the dropped counter increments.
4. The driver wakes processes waiting on the data wait queue.
5. A user process calls `poll()` and then `read()` to retrieve one event.

## Synchronization

A mutex protects ring indices, queue count, statistics and configuration. The producer and consumer both take this mutex when touching shared state. The wait queue is used to sleep while no data is available; `wake_up_interruptible()` notifies readers after an event is inserted. The delayed-work callback reschedules itself unless module teardown has started.

## Interview topics to be ready for

- Why use a character device for this teaching project, and when would IIO/hwmon be more appropriate?
- Difference between user space and kernel space; why `copy_to_user()`/`copy_from_user()` are required.
- What `file_operations` does and how `open`, `read`, `write`, `poll` and `unlocked_ioctl` are dispatched.
- Why a mutex is used, and why sleeping locks are suitable in process context but not hard interrupt context.
- How wait queues avoid busy polling.
- How `poll()` integrates with `select()`/`epoll()` in user space.
- What happens when the ring buffer is full.
- Why module exit must cancel delayed work before freeing driver resources.
- Why a real automotive driver needs hardware-specific error handling, lifecycle management, validation and safety analysis.

## Validation checklist

- [ ] Build against the exact running kernel headers.
- [ ] Load and unload repeatedly without warnings.
- [ ] Verify `/dev/asmed` appears and disappears.
- [ ] Confirm events arrive approximately once per second.
- [ ] Verify configured thresholds change fault flags.
- [ ] Verify `poll()` wakes when data arrives.
- [ ] Verify statistics and reset behavior.
- [ ] Test multiple readers and document shared-consumer semantics.
- [ ] Inspect `dmesg` for warnings, faults or lockdep reports.

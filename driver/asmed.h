#ifndef ASMED_H
#define ASMED_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define ASMED_DEVICE_NAME "asmed"
#define ASMED_CLASS_NAME  "asmed"
#define ASMED_RING_SIZE   128
#define ASMED_IOC_MAGIC   'A'

/* Temperatures are represented in milli-degrees Celsius. */
struct asmed_event {
    __u64 sequence;
    __s32 temperature_mc;
    __u32 battery_mv;
    __u32 motor_rpm;
    __u32 flags;
};

struct asmed_config {
    __s32 temperature_limit_mc;
    __u32 battery_low_mv;
};

struct asmed_stats {
    __u64 generated;
    __u64 delivered;
    __u64 dropped;
    __u32 buffered;
    __u32 fault_active;
};

#define ASMED_IOC_SET_CONFIG _IOW(ASMED_IOC_MAGIC, 1, struct asmed_config)
#define ASMED_IOC_GET_CONFIG _IOR(ASMED_IOC_MAGIC, 2, struct asmed_config)
#define ASMED_IOC_GET_STATS  _IOR(ASMED_IOC_MAGIC, 3, struct asmed_stats)
#define ASMED_IOC_RESET      _IO(ASMED_IOC_MAGIC, 4)

#define ASMED_EVENT_TEMP_HIGH (1U << 0)
#define ASMED_EVENT_BATT_LOW  (1U << 1)

#endif

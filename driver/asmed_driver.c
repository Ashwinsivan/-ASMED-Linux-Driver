// SPDX-License-Identifier: GPL-2.0
/*
 * ASMED: Automotive Sensor Monitoring and Event Driver
 *
 * Educational virtual-sensor character driver.
 * No physical hardware is accessed.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/workqueue.h>
#include <linux/slab.h>
#include <linux/version.h>
#include <linux/atomic.h>

#include "asmed.h"

#define ASMED_SAMPLE_PERIOD msecs_to_jiffies(1000)

/* Device information */
static dev_t asmed_devno;
static struct cdev asmed_cdev;
static struct class *asmed_class;
static struct device *asmed_device;

/*
 * ring_lock protects:
 * - Event ring buffer
 * - Ring buffer indices and count
 * - Statistics counters
 * - Sensor configuration
 * - Current fault state
 */
static DEFINE_MUTEX(ring_lock);

static DECLARE_WAIT_QUEUE_HEAD(data_waitq);

static struct asmed_event ring[ASMED_RING_SIZE];

static unsigned int head;
static unsigned int tail;
static unsigned int count;

/* Statistics */
static u64 sequence_no;
static u64 generated_count;
static u64 delivered_count;
static u64 dropped_count;

/* Sensor configuration */
static struct asmed_config config = {
    .temperature_limit_mc = 95000,
    .battery_low_mv = 11000,
};

/* Sensor worker */
static struct delayed_work sensor_work;

/* Module shutdown state */
static bool shutting_down;

/* Latest sensor fault flags */
static u32 current_fault_flags;


/*
 * push_event_locked()
 *
 * Adds an event to the ring buffer.
 *
 * IMPORTANT:
 * Caller must hold ring_lock.
 */
static void push_event_locked(const struct asmed_event *event)
{
    /* Handle full buffer by dropping the oldest event. */
    if (count == ASMED_RING_SIZE) {
        tail = (tail + 1) % ASMED_RING_SIZE;
        count--;
        dropped_count++;
    }

    ring[head] = *event;

    head = (head + 1) % ASMED_RING_SIZE;

    count++;
    generated_count++;
}


/*
 * sensor_worker()
 *
 * Generates simulated automotive sensor readings
 * every one second.
 */
static void sensor_worker(struct work_struct *work)
{
    struct asmed_event event = { 0 };
    u64 n;

    mutex_lock(&ring_lock);

    /* Generate sequence number. */
    n = sequence_no++;

    event.sequence = n;

    /* Generate simulated sensor values. */
    event.temperature_mc =
        42000 + (s32)((n * 1700) % 61000);

    event.battery_mv =
        12400 - (u32)((n * 37) % 1900);

    event.motor_rpm =
        800 + (u32)((n * 113) % 5200);

    /* Temperature fault detection. */
    if (event.temperature_mc >= config.temperature_limit_mc)
        event.flags |= ASMED_EVENT_TEMP_HIGH;

    /* Battery fault detection. */
    if (event.battery_mv <= config.battery_low_mv)
        event.flags |= ASMED_EVENT_BATT_LOW;

    /*
     * Update current fault state independently
     * of the ring buffer.
     */
    current_fault_flags = event.flags;

    /* Add event to the ring buffer. */
    push_event_locked(&event);

    mutex_unlock(&ring_lock);

    /* Wake up processes waiting for sensor events. */
    wake_up_interruptible(&data_waitq);

    /* Schedule next sensor sample. */
    if (!READ_ONCE(shutting_down))
        schedule_delayed_work(&sensor_work, ASMED_SAMPLE_PERIOD);
}


/*
 * asmed_open()
 */
static int asmed_open(struct inode *inode, struct file *file)
{
    return 0;
}


/*
 * asmed_release()
 */
static int asmed_release(struct inode *inode, struct file *file)
{
    return 0;
}


/*
 * asmed_read()
 *
 * Reads one sensor event from the ring buffer.
 *
 * Supports:
 * - Blocking reads
 * - Non-blocking reads
 * - Interrupted reads
 * - Safe user-space copying
 */
static ssize_t asmed_read(struct file *file,
                          char __user *buffer,
                          size_t length,
                          loff_t *offset)
{
    struct asmed_event event;
    int ret;

    if (length < sizeof(event))
        return -EINVAL;

    for (;;) {

        ret = mutex_lock_interruptible(&ring_lock);

        if (ret)
            return ret;

        if (count) {

            event = ring[tail];

            /*
             * Copy event to user space before
             * removing it from the queue.
             */
            if (copy_to_user(buffer, &event, sizeof(event))) {
                mutex_unlock(&ring_lock);
                return -EFAULT;
            }

            /* Remove successfully delivered event. */
            tail = (tail + 1) % ASMED_RING_SIZE;

            count--;
            delivered_count++;

            mutex_unlock(&ring_lock);

            return sizeof(event);
        }

        mutex_unlock(&ring_lock);

        /* Non-blocking read returns EAGAIN if empty. */
        if (file->f_flags & O_NONBLOCK)
            return -EAGAIN;

        /* Wait until an event becomes available. */
        ret = wait_event_interruptible(
            data_waitq,
            READ_ONCE(count) > 0 ||
            READ_ONCE(shutting_down)
        );

        if (ret)
            return ret;

        /* Return EOF when shutting down and queue is empty. */
        if (READ_ONCE(shutting_down) && !READ_ONCE(count))
            return 0;
    }
}


/*
 * asmed_write()
 *
 * Updates sensor configuration from user space.
 */
static ssize_t asmed_write(struct file *file,
                           const char __user *buffer,
                           size_t length,
                           loff_t *offset)
{
    struct asmed_config new_config;

    if (length != sizeof(new_config))
        return -EINVAL;

    if (copy_from_user(&new_config, buffer, sizeof(new_config)))
        return -EFAULT;

    if (new_config.temperature_limit_mc < 0 ||
        new_config.temperature_limit_mc > 200000 ||
        new_config.battery_low_mv > 60000)
        return -ERANGE;

    mutex_lock(&ring_lock);

    config = new_config;

    mutex_unlock(&ring_lock);

    return sizeof(new_config);
}


/*
 * asmed_ioctl()
 *
 * Supports:
 * - SET_CONFIG
 * - GET_CONFIG
 * - GET_STATS
 * - RESET
 */
static long asmed_ioctl(struct file *file,
                        unsigned int cmd,
                        unsigned long arg)
{
    struct asmed_config cfg;
    struct asmed_stats stats;

    switch (cmd) {

    case ASMED_IOC_SET_CONFIG:

        if (copy_from_user(&cfg,
                           (void __user *)arg,
                           sizeof(cfg)))
            return -EFAULT;

        if (cfg.temperature_limit_mc < 0 ||
            cfg.temperature_limit_mc > 200000 ||
            cfg.battery_low_mv > 60000)
            return -ERANGE;

        mutex_lock(&ring_lock);

        config = cfg;

        mutex_unlock(&ring_lock);

        return 0;


    case ASMED_IOC_GET_CONFIG:

        mutex_lock(&ring_lock);

        cfg = config;

        mutex_unlock(&ring_lock);

        return copy_to_user(
            (void __user *)arg,
            &cfg,
            sizeof(cfg)
        ) ? -EFAULT : 0;


    case ASMED_IOC_GET_STATS:

        mutex_lock(&ring_lock);

        stats.generated = generated_count;
        stats.delivered = delivered_count;
        stats.dropped = dropped_count;
        stats.buffered = count;

        /* Fault state is independent of queue contents. */
        stats.fault_active = (current_fault_flags != 0);

        mutex_unlock(&ring_lock);

        return copy_to_user(
            (void __user *)arg,
            &stats,
            sizeof(stats)
        ) ? -EFAULT : 0;


    case ASMED_IOC_RESET:

        mutex_lock(&ring_lock);

        /* Clear ring buffer. */
        head = 0;
        tail = 0;
        count = 0;

        /* Reset statistics. */
        generated_count = 0;
        delivered_count = 0;
        dropped_count = 0;

        /* Clear current fault state. */
        current_fault_flags = 0;

        mutex_unlock(&ring_lock);

        return 0;


    default:

        return -ENOTTY;
    }
}


/*
 * asmed_poll()
 *
 * Supports poll() and select() system calls.
 */
static __poll_t asmed_poll(struct file *file,
                           poll_table *wait)
{
    __poll_t mask = 0;

    poll_wait(file, &data_waitq, wait);

    mutex_lock(&ring_lock);

    if (count)
        mask |= POLLIN | POLLRDNORM;

    mutex_unlock(&ring_lock);

    return mask;
}


/*
 * File operations
 */
static const struct file_operations asmed_fops = {

    .owner          = THIS_MODULE,
    .open           = asmed_open,
    .release        = asmed_release,
    .read           = asmed_read,
    .write          = asmed_write,
    .unlocked_ioctl = asmed_ioctl,
    .poll           = asmed_poll,
    .llseek         = no_llseek,
};


/*
 * SYSFS: Temperature threshold
 */
static ssize_t temperature_limit_mc_show(
    struct device *dev,
    struct device_attribute *attr,
    char *buf)
{
    s32 value;

    mutex_lock(&ring_lock);

    value = config.temperature_limit_mc;

    mutex_unlock(&ring_lock);

    return sysfs_emit(buf, "%d\n", value);
}


static ssize_t temperature_limit_mc_store(
    struct device *dev,
    struct device_attribute *attr,
    const char *buf,
    size_t count_in)
{
    s32 value;

    int ret = kstrtoint(buf, 10, &value);

    if (ret)
        return ret;

    if (value < 0 || value > 200000)
        return -ERANGE;

    mutex_lock(&ring_lock);

    config.temperature_limit_mc = value;

    mutex_unlock(&ring_lock);

    return count_in;
}

static DEVICE_ATTR_RW(temperature_limit_mc);


/*
 * SYSFS: Battery threshold
 */
static ssize_t battery_low_mv_show(
    struct device *dev,
    struct device_attribute *attr,
    char *buf)
{
    u32 value;

    mutex_lock(&ring_lock);

    value = config.battery_low_mv;

    mutex_unlock(&ring_lock);

    return sysfs_emit(buf, "%u\n", value);
}


static ssize_t battery_low_mv_store(
    struct device *dev,
    struct device_attribute *attr,
    const char *buf,
    size_t count_in)
{
    u32 value;

    int ret = kstrtouint(buf, 10, &value);

    if (ret)
        return ret;

    if (value > 60000)
        return -ERANGE;

    mutex_lock(&ring_lock);

    config.battery_low_mv = value;

    mutex_unlock(&ring_lock);

    return count_in;
}

static DEVICE_ATTR_RW(battery_low_mv);


/*
 * SYSFS attribute group
 */
static struct attribute *asmed_attrs[] = {

    &dev_attr_temperature_limit_mc.attr,
    &dev_attr_battery_low_mv.attr,

    NULL,
};

ATTRIBUTE_GROUPS(asmed);


/*
 * asmed_init()
 *
 * Module initialization.
 */
static int __init asmed_init(void)
{
    int ret;

    /* Allocate character device number. */
    ret = alloc_chrdev_region(
        &asmed_devno,
        0,
        1,
        ASMED_DEVICE_NAME
    );

    if (ret)
        return ret;

    /* Initialize character device. */
    cdev_init(&asmed_cdev, &asmed_fops);

    asmed_cdev.owner = THIS_MODULE;

    ret = cdev_add(&asmed_cdev, asmed_devno, 1);

    if (ret)
        goto err_unregister;


    /* Create device class. */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)

    asmed_class = class_create(ASMED_CLASS_NAME);

#else

    asmed_class = class_create(
        THIS_MODULE,
        ASMED_CLASS_NAME
    );

#endif

    if (IS_ERR(asmed_class)) {

        ret = PTR_ERR(asmed_class);

        goto err_cdev;
    }


    /* Create device and sysfs attributes. */
    asmed_device = device_create_with_groups(
        asmed_class,
        NULL,
        asmed_devno,
        NULL,
        asmed_groups,
        ASMED_DEVICE_NAME
    );

    if (IS_ERR(asmed_device)) {

        ret = PTR_ERR(asmed_device);

        goto err_class;
    }


    /* Initialize and schedule sensor worker. */
    INIT_DELAYED_WORK(&sensor_work, sensor_worker);

    schedule_delayed_work(
        &sensor_work,
        ASMED_SAMPLE_PERIOD
    );

    pr_info(
        "asmed: loaded, device /dev/%s (major=%d minor=%d)\n",
        ASMED_DEVICE_NAME,
        MAJOR(asmed_devno),
        MINOR(asmed_devno)
    );

    return 0;


err_class:

    class_destroy(asmed_class);

err_cdev:

    cdev_del(&asmed_cdev);

err_unregister:

    unregister_chrdev_region(asmed_devno, 1);

    return ret;
}


/*
 * asmed_exit()
 *
 * Module cleanup.
 */
static void __exit asmed_exit(void)
{
    WRITE_ONCE(shutting_down, true);

    /* Stop background sensor worker. */
    cancel_delayed_work_sync(&sensor_work);

    /* Wake up any blocked readers. */
    wake_up_interruptible(&data_waitq);

    /* Remove device and class. */
    device_destroy(asmed_class, asmed_devno);

    class_destroy(asmed_class);

    /* Remove character device. */
    cdev_del(&asmed_cdev);

    unregister_chrdev_region(asmed_devno, 1);

    pr_info("asmed: unloaded\n");
}


module_init(asmed_init);
module_exit(asmed_exit);


MODULE_LICENSE("GPL");
MODULE_AUTHOR("Ashwin Sivan");
MODULE_DESCRIPTION(
    "Automotive Sensor Monitoring and Event character driver (virtual sensor)"
);
MODULE_VERSION("1.0");

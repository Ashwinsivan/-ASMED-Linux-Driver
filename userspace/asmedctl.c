// SPDX-License-Identifier: MIT
/* User-space monitor and configuration utility for /dev/asmed. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "../driver/asmed.h"

static void usage(const char *p)
{
    fprintf(stderr, "Usage: %s [monitor [count]|config <temp_mC> <battery_mV>|stats|reset]\n", p);
}

int main(int argc, char **argv)
{
    int fd;
    if (argc < 2) { usage(argv[0]); return 2; }
    fd = open("/dev/asmed", O_RDWR | O_CLOEXEC);
    if (fd < 0) { perror("open /dev/asmed"); return 1; }

    if (!strcmp(argv[1], "monitor")) {
        long limit = argc > 2 ? strtol(argv[2], NULL, 10) : 0;
        long seen = 0;
        while (!limit || seen < limit) {
            struct pollfd pfd = { .fd = fd, .events = POLLIN };
            int pr = poll(&pfd, 1, 3000);
            if (pr < 0) { if (errno == EINTR) continue; perror("poll"); break; }
            if (pr == 0) { puts("No event within 3 seconds"); continue; }
            struct asmed_event ev;
            ssize_t n = read(fd, &ev, sizeof(ev));
            if (n != sizeof(ev)) { perror("read"); break; }
            printf("seq=%llu temp=%.1f C battery=%u mV motor=%u rpm flags=0x%x%s%s\n",
                   (unsigned long long)ev.sequence, ev.temperature_mc / 1000.0,
                   ev.battery_mv, ev.motor_rpm, ev.flags,
                   ev.flags & ASMED_EVENT_TEMP_HIGH ? " TEMP_HIGH" : "",
                   ev.flags & ASMED_EVENT_BATT_LOW ? " BATT_LOW" : "");
            seen++;
        }
    } else if (!strcmp(argv[1], "config") && argc == 4) {
        struct asmed_config cfg = {
            .temperature_limit_mc = (int32_t)strtol(argv[2], NULL, 10),
            .battery_low_mv = (uint32_t)strtoul(argv[3], NULL, 10),
        };
        if (ioctl(fd, ASMED_IOC_SET_CONFIG, &cfg) < 0) perror("ioctl SET_CONFIG");
        else printf("Thresholds updated: temperature=%d mC battery=%u mV\n",
                    cfg.temperature_limit_mc, cfg.battery_low_mv);
    } else if (!strcmp(argv[1], "stats")) {
        struct asmed_stats s;
        if (ioctl(fd, ASMED_IOC_GET_STATS, &s) < 0) perror("ioctl GET_STATS");
        else printf("generated=%llu delivered=%llu dropped=%llu buffered=%u fault=%u\n",
                    (unsigned long long)s.generated, (unsigned long long)s.delivered,
                    (unsigned long long)s.dropped, s.buffered, s.fault_active);
    } else if (!strcmp(argv[1], "reset")) {
        if (ioctl(fd, ASMED_IOC_RESET) < 0) perror("ioctl RESET");
        else puts("Driver counters and event queue reset");
    } else {
        usage(argv[0]);
        close(fd);
        return 2;
    }
    close(fd);
    return 0;
}


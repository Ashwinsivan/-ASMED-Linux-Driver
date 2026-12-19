#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <errno.h>

#include "driver/asmed.h"

int main(void)
{
    int fd;
    int ret;
    int total = 0;

    struct asmed_event event;
    struct pollfd pfd;

    /* Open device in non-blocking mode */
    fd = open("/dev/asmed", O_RDONLY | O_NONBLOCK);

    if (fd < 0) {
        perror("open");
        return 1;
    }

    printf("ASMED device opened.\n");

    /* Drain existing events */
    printf("Clearing existing events...\n");

    while (1) {
        ssize_t n = read(fd, &event, sizeof(event));

        if (n == sizeof(event)) {
            total++;
        }
        else if (n < 0 && errno == EAGAIN) {
            break;
        }
        else {
            perror("read");
            close(fd);
            return 1;
        }
    }

    printf("Existing events cleared: %d\n", total);

    /* Configure poll */
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    printf("Waiting for next ASMED event...\n");

    /* Wait up to 3 seconds */
    ret = poll(&pfd, 1, 3000);

    if (ret < 0) {
        perror("poll");
        close(fd);
        return 1;
    }

    if (ret == 0) {
        printf("TIMEOUT: No event received within 3 seconds.\n");
        close(fd);
        return 1;
    }

    if (pfd.revents & POLLIN) {

        ssize_t n = read(fd, &event, sizeof(event));

        if (n == sizeof(event)) {
            printf("\nSUCCESS: poll() detected an event!\n");

            printf("Sequence     : %llu\n",
                   (unsigned long long)event.sequence);

            printf("Temperature  : %.1f C\n",
                   event.temperature_mc / 1000.0);

            printf("Battery      : %u mV\n", event.battery_mv);

            printf("Motor RPM    : %u\n", event.motor_rpm);

            printf("Fault flags  : 0x%x\n", event.flags);
        }
        else {
            perror("read");
            close(fd);
            return 1;
        }
    }
    else {
        printf("Unexpected poll events: 0x%x\n", pfd.revents);
    }

    close(fd);

    return 0;
}

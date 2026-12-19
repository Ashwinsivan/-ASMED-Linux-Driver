#define _GNU_SOURCE

#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

#include "driver/asmed.h"

int main(void)
{
    int fd;
    struct asmed_event event;
    ssize_t n;

    printf("Opening ASMED in blocking mode...\n");

    fd = open("/dev/asmed", O_RDONLY);

    if (fd < 0) {
        perror("open");
        return 1;
    }

    printf("Waiting for sensor event...\n");

    n = read(fd, &event, sizeof(event));

    if (n == sizeof(event)) {
        printf("\nSUCCESS: Blocking read received an event!\n");

        printf("Sequence    : %llu\n",
               (unsigned long long)event.sequence);

        printf("Temperature : %.1f C\n",
               event.temperature_mc / 1000.0);

        printf("Battery     : %u mV\n", event.battery_mv);

        printf("Motor RPM   : %u\n", event.motor_rpm);

        printf("Fault flags : 0x%x\n", event.flags);
    }
    else if (n < 0) {
        perror("read");
        close(fd);
        return 1;
    }
    else {
        printf("Unexpected read size: %zd\n", n);
        close(fd);
        return 1;
    }

    close(fd);

    return 0;
}

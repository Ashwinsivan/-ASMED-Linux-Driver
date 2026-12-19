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
    int total = 0;

    fd = open("/dev/asmed", O_RDONLY | O_NONBLOCK);

    if (fd < 0) {
        perror("open");
        return 1;
    }

    printf("Device opened in non-blocking mode.\n");

    while (1) {

        n = read(fd, &event, sizeof(event));

        if (n == sizeof(event)) {

            total++;

            printf("Event %d: seq=%llu, temperature=%.1f C\n",
                   total,
                   (unsigned long long)event.sequence,
                   event.temperature_mc / 1000.0);

        } else if (n < 0 && errno == EAGAIN) {

            printf("\nSUCCESS: EAGAIN received.\n");
            printf("Total events read: %d\n", total);

            break;

        } else if (n < 0) {

            perror("read");
            close(fd);
            return 1;

        } else {

            printf("Unexpected read result: %zd\n", n);
            close(fd);
            return 1;
        }
    }

    close(fd);

    return 0;
}

#include <errno.h>
#include <fcntl.h>
#include <linux/uhid.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static unsigned char rdesc[] = {
    0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x09, 0x01,
    0xa1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03,
    0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01,
    0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81,
    0x25, 0x7f, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0xc0, 0xc0
};

static int send_ev(int fd, struct uhid_event *ev) {
    ssize_t ret = write(fd, ev, sizeof(*ev));
    if (ret < 0) return -errno;
    return (ret != sizeof(*ev)) ? -EFAULT : 0;
}

int main(void) {
    int fd = open("/dev/uhid", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        perror("open /dev/uhid");
        return 1;
    }

    struct uhid_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = UHID_CREATE;
    strcpy((char *)ev.u.create.name, "ecchan-uhid-mouse");
    ev.u.create.rd_data = rdesc;
    ev.u.create.rd_size = sizeof(rdesc);
    ev.u.create.bus = BUS_USB;
    ev.u.create.vendor = 0x1234;
    ev.u.create.product = 0x5678;
    ev.u.create.version = 1;
    ev.u.create.country = 0;

    if (send_ev(fd, &ev) < 0) {
        perror("UHID_CREATE");
        close(fd);
        return 1;
    }

    sleep(1);

    for (int step = 0; step < 3; step++) {
        for (int i = 0; i < 20; i++) {
            memset(&ev, 0, sizeof(ev));
            ev.type = UHID_INPUT;
            ev.u.input.size = 3;
            ev.u.input.data[0] = 0;
            ev.u.input.data[1] = 5;
            ev.u.input.data[2] = 0;
            send_ev(fd, &ev);
            usleep(15000);
        }
        for (int i = 0; i < 20; i++) {
            memset(&ev, 0, sizeof(ev));
            ev.type = UHID_INPUT;
            ev.u.input.size = 3;
            ev.u.input.data[0] = 0;
            ev.u.input.data[1] = (unsigned char)-5;
            ev.u.input.data[2] = 0;
            send_ev(fd, &ev);
            usleep(15000);
        }
    }

    memset(&ev, 0, sizeof(ev));
    ev.type = UHID_DESTROY;
    send_ev(fd, &ev);
    close(fd);
    return 0;
}

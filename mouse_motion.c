#define _POSIX_C_SOURCE 200809L
#include <X11/Xlib.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uhid.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define MAX_TRIALS 256

typedef struct { double x, y, t; } Pt;
typedef struct { int n; Pt *pts; } Trial;

static Trial trials[MAX_TRIALS];
static int trial_count = 0;

static unsigned char rdesc[] = {
    0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x09, 0x01,
    0xa1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03,
    0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01,
    0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81,
    0x25, 0x7f, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
    0xc0, 0xc0
};

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    if (size <= 0) { fclose(f); return NULL; }
    char *buf = malloc((size_t)size + 1);
    if (buf && fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        buf = NULL;
    }
    if (buf) buf[size] = '\0';
    fclose(f);
    return buf;
}

static int next_value(const char **p, const char *end, const char *key, double *out) {
    const char *k = strstr(*p, key);
    if (!k || k >= end) return 0;
    k += strlen(key);
    while (*k == ' ' || *k == ':') k++;
    char *after;
    *out = strtod(k, &after);
    if (after == k) return 0;
    *p = after;
    return 1;
}

static void load_trials(const char *json) {
    const char *p = json;
    while (trial_count < MAX_TRIALS && (p = strstr(p, "\"points\"")) != NULL) {
        const char *end = strchr(p, ']');
        if (!end) break;
        Trial tr = {0, NULL};
        int cap = 0;
        Pt pt;
        while (next_value(&p, end, "\"x\"", &pt.x) &&
               next_value(&p, end, "\"y\"", &pt.y) &&
               next_value(&p, end, "\"t\"", &pt.t)) {
            if (tr.n == cap) {
                cap = cap ? cap * 2 : 128;
                Pt *grown = realloc(tr.pts, (size_t)cap * sizeof(Pt));
                if (!grown) { free(tr.pts); return; }
                tr.pts = grown;
            }
            tr.pts[tr.n++] = pt;
        }
        if (tr.n >= 2) trials[trial_count++] = tr;
        else free(tr.pts);
        p = end;
    }
}

static int send_ev(int fd, const struct uhid_event *ev) {
    return write(fd, ev, sizeof(*ev)) == (ssize_t)sizeof(*ev) ? 0 : -1;
}

static void send_rel(int fd, int dx, int dy) {
    struct uhid_event ev;
    if (dx == 0 && dy == 0) return;
    dx = dx > 127 ? 127 : dx < -127 ? -127 : dx;
    dy = dy > 127 ? 127 : dy < -127 ? -127 : dy;
    memset(&ev, 0, sizeof(ev));
    ev.type = UHID_INPUT;
    ev.u.input.size = 3;
    ev.u.input.data[1] = (unsigned char)(signed char)dx;
    ev.u.input.data[2] = (unsigned char)(signed char)dy;
    if (send_ev(fd, &ev) < 0) perror("UHID_INPUT");
}

static void sleep_ms(double ms) {
    if (ms <= 0) return;
    struct timespec ts = { .tv_sec = (time_t)(ms / 1000.0),
                           .tv_nsec = (long)(fmod(ms, 1000.0) * 1000000.0) };
    nanosleep(&ts, NULL);
}

static int has_bit(const unsigned long *bits, int bit) {
    int w = 8 * (int)sizeof(long);
    return (bits[bit / w] >> (bit % w)) & 1UL;
}

static int open_keyboard(void) {
    DIR *d = opendir("/dev/input");
    if (!d) return -1;
    struct dirent *ent;
    int found = -1;
    while (found < 0 && (ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        char path[512];
        snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
        unsigned long rels[REL_MAX / (8 * sizeof(long)) + 1] = {0};
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys);
        ioctl(fd, EVIOCGBIT(EV_REL, sizeof(rels)), rels);
        if (has_bit(keys, KEY_SPACE) && !has_bit(rels, REL_X)) found = fd;
        else close(fd);
    }
    closedir(d);
    return found;
}

static int wait_space(int kbd) {
    struct input_event ie;
    while (read(kbd, &ie, sizeof(ie)) == (ssize_t)sizeof(ie)) {
        if (ie.type == EV_KEY && ie.code == KEY_SPACE && ie.value == 1) return 1;
    }
    return 0;
}

static int cursor_pos(Display *dpy, int *x, int *y) {
    Window root, child;
    int wx, wy;
    unsigned int mask;
    return XQueryPointer(dpy, DefaultRootWindow(dpy), &root, &child,
                         x, y, &wx, &wy, &mask);
}

/* Ikuti bentuk trial dari posisi (sx,sy) ke (tx,ty) dengan umpan balik. */
static void run_trial_to(int fd, Display *dpy, const Trial *tr,
                         int sx, int sy, int tx, int ty) {
    double rx = tr->pts[tr->n - 1].x - tr->pts[0].x;
    double ry = tr->pts[tr->n - 1].y - tr->pts[0].y;
    double len2 = rx * rx + ry * ry;
    if (len2 < 1.0) return;
    double gx = tx - sx, gy = ty - sy;
    double a = (rx * gx + ry * gy) / len2;
    double b = (rx * gy - ry * gx) / len2;
    int cx, cy;

    for (int i = 1; i < tr->n; i++) {
        double px = tr->pts[i].x - tr->pts[0].x;
        double py = tr->pts[i].y - tr->pts[0].y;
        double wantx = sx + a * px - b * py;
        double wanty = sy + b * px + a * py;
        double dt = tr->pts[i].t - tr->pts[i - 1].t;
        if (dt > 24.0) dt = 24.0;
        cursor_pos(dpy, &cx, &cy);
        send_rel(fd, (int)llround((wantx - cx) * 0.5),
                     (int)llround((wanty - cy) * 0.5));
        sleep_ms(dt);
    }

    /* koreksi akhir dengan langkah kecil */
    for (int i = 0; i < 600; i++) {
        cursor_pos(dpy, &cx, &cy);
        int ex = tx - cx, ey = ty - cy;
        if (abs(ex) <= 1 && abs(ey) <= 1) break;
        send_rel(fd, ex > 3 ? 3 : ex < -3 ? -3 : ex,
                     ey > 3 ? 3 : ey < -3 ? -3 : ey);
        sleep_ms(8);
    }
    cursor_pos(dpy, &cx, &cy);
    printf("Sisa selisih: %d, %d px\n", tx - cx, ty - cy);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "mouse-motion-dataset.json";
    char *json = read_file(path);
    if (!json) { perror(path); return 1; }
    load_trials(json);
    free(json);
    if (trial_count == 0) { fprintf(stderr, "Tidak ada trial\n"); return 1; }

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) { fprintf(stderr, "Tidak bisa buka display X11\n"); return 1; }
    int kbd = open_keyboard();
    if (kbd < 0) { fprintf(stderr, "Keyboard tidak ditemukan\n"); return 1; }
    int uhid = open("/dev/uhid", O_RDWR | O_CLOEXEC);
    if (uhid < 0) { perror("/dev/uhid"); return 1; }

    struct uhid_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = UHID_CREATE;
    strcpy((char *)ev.u.create.name, "ecchan-uhid-mouse");
    ev.u.create.rd_data = rdesc;
    ev.u.create.rd_size = sizeof(rdesc);
    ev.u.create.bus = BUS_USB;
    ev.u.create.vendor = 0x1234;
    ev.u.create.product = 0x5678;
    if (send_ev(uhid, &ev) < 0) { perror("UHID_CREATE"); return 1; }

    srand((unsigned)time(NULL));
    int tx, ty, sx, sy;
    printf("Tahap 1: Arahkan kursor ke TARGET lalu tekan SPASI.\n");
    if (wait_space(kbd) && cursor_pos(dpy, &tx, &ty)) {
        printf("Tahap 2: Arahkan ke POSISI AWAL lalu tekan SPASI.\n");
        if (wait_space(kbd) && cursor_pos(dpy, &sx, &sy)) {
            printf("Dari (%d,%d) ke (%d,%d)\n", sx, sy, tx, ty);
            run_trial_to(uhid, dpy, &trials[rand() % trial_count], sx, sy, tx, ty);
        }
    }

    memset(&ev, 0, sizeof(ev));
    ev.type = UHID_DESTROY;
    send_ev(uhid, &ev);
    close(uhid);
    close(kbd);
    XCloseDisplay(dpy);
    return 0;
}

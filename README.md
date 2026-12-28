
# UHID Virtual Mouse & Mouse Motion

Implementasi virtual mouse pada Linux menggunakan UHID (`/dev/uhid`).

Terdapat dua program:

- **UHID Mouse Test** — untuk memastikan UHID bekerja dan perangkat mouse virtual berhasil dibuat.
- **Mouse Motion** — program final untuk menjalankan gerakan mouse berdasarkan dataset JSON.

Alur kerja:

`train_mouse.html` → `mouse-motion-dataset.json` → `mouse_motion`

---

## 1. Periksa Perangkat UHID

Pastikan `/dev/uhid` tersedia:

```bash
ls -la /dev/uhid
```

Contoh output:

```text
crw------- 1 root root 10, 239 Dec 28 05:58 /dev/uhid
```

## 2. Berikan Akses ke Grup input

Buat aturan udev:

```bash
echo 'KERNEL=="uhid", GROUP="input", MODE="0660"' | sudo tee /etc/udev/rules.d/99-uhid.rules
```

Tambahkan pengguna ke grup input:

```bash
sudo usermod -aG input "$USER"
```

Muat ulang aturan udev:

```bash
sudo udevadm control --reload-rules && sudo udevadm trigger
```

Aktifkan grup input:

```bash
newgrp input
```

Periksa grup pengguna:

```bash
id
```

Periksa header kernel:

```bash
ls -la /usr/include/linux/uhid.h
```

## 3. Buat Direktori Proyek

```bash
mkdir -p ~/hid_mouse
cd ~/hid_mouse
```

## 4. Buat UHID Mouse Test

Buat file `uhid_mouse_test.c`:

```bash
cat << 'EOF' > uhid_mouse_test.c
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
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
    memcpy(ev.u.create.rd_data, rdesc, sizeof(rdesc));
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
EOF
```

## 5. Kompilasi dan Jalankan UHID Mouse Test

Kompilasi:

```bash
gcc -O2 -Wall -Wextra uhid_mouse_test.c -o uhid_mouse_test
```

Jalankan:

```bash
./uhid_mouse_test
```

**Fungsi:**

- Membuat perangkat mouse virtual melalui `/dev/uhid`.
- Mengirim gerakan mouse ke kanan dan kiri.
- Mengulangi gerakan sebanyak tiga siklus.
- Menghapus perangkat virtual menggunakan `UHID_DESTROY`.

Program ini hanya digunakan untuk memastikan UHID sudah bekerja.

---

## 6. Training Mouse dan Membuat Dataset

Dataset `mouse-motion-dataset.json` diperoleh melalui proses training menggunakan `train_mouse.html`.

### A. Buka Training Tool

Pastikan file `train_mouse.html` tersedia di direktori proyek.

Buka menggunakan Firefox:

```bash
firefox train_mouse.html
```

### B. Lakukan Training

1. Mulai proses training pada halaman.
2. Lakukan percobaan gerakan mouse mengikuti target yang tersedia.
3. Simpan percobaan yang diterima.
4. Ulangi sampai memperoleh data gerakan yang diinginkan.

### C. Export Dataset

Setelah training selesai, gunakan fitur export JSON yang tersedia pada `train_mouse.html`.

Simpan hasil export dengan nama:

```text
mouse-motion-dataset.json
```

Pastikan file JSON berada di direktori proyek:

```text
~/hid_mouse/
```

**Catatan:** Dataset harus berasal dari hasil export training, bukan dibuat secara manual.

---

## 7. Mouse Motion (Versi Final)

Program `mouse_motion.c` merupakan implementasi utama untuk menjalankan gerakan mouse berdasarkan dataset hasil training.

### Kompilasi

```bash
gcc -O2 -Wall -Wextra mouse_motion.c -lm -o mouse_motion
```

### Jalankan

```bash
sudo ./mouse_motion mouse-motion-dataset.json
```

Program menggunakan `mouse-motion-dataset.json` sebagai sumber data gerakan mouse.

---

## 8. Struktur Direktori

Contoh struktur proyek:

```text
hid_mouse/
├── train_mouse.html
├── mouse-motion-dataset.json
├── uhid_mouse_test.c
├── uhid_mouse_test
├── mouse_motion.c
└── mouse_motion
```

## 9. Perbedaan Program

| Program / File | Fungsi |
|---|---|
| `train_mouse.html` | Training gerakan mouse |
| `mouse-motion-dataset.json` | Hasil dataset training |
| `uhid_mouse_test.c` | Source pengujian UHID |
| `uhid_mouse_test` | Executable pengujian |
| `mouse_motion.c` | Source program motion final |
| `mouse_motion` | Executable program final |

## 10. Urutan Penggunaan

1. Pastikan `/dev/uhid` tersedia.
2. Atur permission perangkat UHID.
3. Kompilasi `uhid_mouse_test.c`.
4. Jalankan `./uhid_mouse_test` untuk menguji UHID.
5. Buka `train_mouse.html`.
6. Lakukan training gerakan mouse.
7. Export dataset menjadi `mouse-motion-dataset.json`.
8. Kompilasi `mouse_motion.c`.
9. Jalankan program menggunakan dataset hasil training.

---

**UHID Mouse Test = Testing perangkat UHID.**

**Training Mouse = Menghasilkan dataset gerakan.**

**Mouse Motion = Program final untuk menjalankan gerakan mouse.**

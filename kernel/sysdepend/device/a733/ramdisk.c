/* ramdisk.c — U-Boot がメモリに読み込んだディスクの中身（tar）を、ルートのディスクとして使う
 *
 *   SD カードの駆動プログラムがまだないので、起動スクリプトが SD の FAT 区画の disk.uimg をメモリに読み、
 *   デバイスツリーの /chosen の linux,initrd-start・linux,initrd-end（Linux の initrd の渡し方）で知らせる。
 *   上の層（tarfs）を変えないように、virtio-blk と同じ名前の関数にする。読み出しだけ。
 *   実機（Orange Pi 4 Pro）で、ディスクの中身を読んでシェルが起動することを確認した（2026年11月27日）。
 */
#include <stdint.h>
#include "../../../io/fdt.h"

#define SECTOR      512u
#define RAM_LOW     0x45000000ULL       /* カーネル（BSS とスタックを含む）より上 */
#define RAM_HIGH    0x80000000ULL       /* カーネルが写している 1GiB の終わり */

extern uint64_t rv_boot_dtb;
extern void uart_puts(const char *s);

static const uint8_t *disk;
static uint64_t sectors;

struct range { uint64_t start, end; };

static uint64_t cells(const void *fdt, int off, const char *name)
{
    const uint8_t *p;
    int len = 0;

    p = (const uint8_t *)fdt_getprop(fdt, off, name, &len);
    if (p == 0 || (len != 4 && len != 8)) {
        return 0;
    }
    return len == 4 ? fdt_be32(p) : (((uint64_t)fdt_be32(p) << 32) | fdt_be32(p + 4));
}

static int chosen_cb(const void *fdt, const struct fdt_node *n, void *arg)
{
    struct range *r = (struct range *)arg;
    const char *s = "chosen", *t = n->name;

    while (*s && *s == *t) {
        s++;
        t++;
    }
    if (*s || *t || n->depth != 1) {
        return 0;
    }
    r->start = cells(fdt, n->off, "linux,initrd-start");
    r->end = cells(fdt, n->off, "linux,initrd-end");
    return 1;
}

int virtio_blk_init(void)
{
    const void *fdt = (const void *)(uintptr_t)rv_boot_dtb;
    struct range r = { 0, 0 };

    if (rv_boot_dtb != 0 && fdt_valid(fdt)) {
        fdt_walk(fdt, chosen_cb, &r);
    }
    if (r.end <= r.start || r.end - r.start < SECTOR ||
        r.start < RAM_LOW || r.end > RAM_HIGH) {
        uart_puts("[ramdisk] no disk image in memory\r\n");
        return 0;
    }
    disk = (const uint8_t *)(uintptr_t)r.start;
    sectors = (r.end - r.start) / SECTOR;
    uart_puts("[ramdisk] disk image found\r\n");
    return 1;
}

uint64_t virtio_blk_capacity(void)
{
    return sectors;
}

int virtio_blk_read(uint64_t sector, void *buf, unsigned count)
{
    const uint8_t *src;
    uint8_t *dst = (uint8_t *)buf;
    uint64_t n, i;

    if (disk == 0 || sector >= sectors || count > sectors - sector) {
        return -1;
    }
    src = disk + sector * SECTOR;
    n = (uint64_t)count * SECTOR;
    for (i = 0; i < n; i++) {
        dst[i] = src[i];
    }
    return 0;
}

int virtio_blk_read_nocache(uint64_t sector, void *buf, unsigned count)
{
    return virtio_blk_read(sector, buf, count);
}

/* 書き込めるディスク（/data）は、まだない */
int virtio_blk_data_present(void) { return 0; }
uint64_t virtio_blk_data_capacity(void) { return 0; }
int virtio_blk_data_read(uint64_t s, void *b, unsigned c) { (void)s; (void)b; (void)c; return -1; }
int virtio_blk_data_write(uint64_t s, const void *b, unsigned c) { (void)s; (void)b; (void)c; return -1; }
int virtio_blk_irq(unsigned irq) { (void)irq; return 0; }

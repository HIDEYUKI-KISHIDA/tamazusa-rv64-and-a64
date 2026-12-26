/* nodev.c — 実機にまだ駆動プログラムのない装置（画面の装置・音）は「ない」と答える */
#include <stdint.h>
#include <stddef.h>

int  virtio_gpu_init(void) { return 0; }
int  virtio_gpu_present(void) { return 0; }
int  virtio_gpu_show(unsigned x, unsigned y, unsigned w, unsigned h) { (void)x; (void)y; (void)w; (void)h; return -1; }
unsigned long rv_fb_size(void) { return 0; }
void rv_fb_geometry(unsigned *w, unsigned *h) { *w = 0; *h = 0; }
long rv_fb_read(uint64_t off, uintptr_t ubuf, size_t len) { (void)off; (void)ubuf; (void)len; return -1; }
long rv_fb_write(uint64_t off, uintptr_t ubuf, size_t len) { (void)off; (void)ubuf; (void)len; return -1; }

int  virtio_snd_init(void) { return 0; }
int  virtio_snd_present(void) { return 0; }
int  rv_snd_open(void) { return -1; }
void rv_snd_close(void) { }
long rv_snd_write(uintptr_t ubuf, size_t len) { (void)ubuf; (void)len; return -1; }

/* 実機の通信（LAN）・PCIe・画面の共有（/dev/fb0・/dev/fb1）は、まだ駆動プログラムがない */
int  virtio_net_init(uint8_t mac[6]) { (void)mac; return -1; }
int  virtio_net_send(const uint8_t *frame, unsigned len) { (void)frame; (void)len; return -1; }
int  virtio_net_recv(uint8_t *buf, unsigned max) { (void)buf; (void)max; return 0; }
void virtio_net_set_waiter(int tid) { (void)tid; }
int  rv_pci_find_class(uint32_t class24, uintptr_t *bar0, unsigned *dev_out) { (void)class24; (void)bar0; (void)dev_out; return -1; }

void *rv_fbx_base(void) { return NULL; }
unsigned long rv_fbx_size(void) { return 0; }
void rv_fbx_geometry(unsigned *w, unsigned *h) { *w = 0; *h = 0; }
void rv_fbx_acquire(void) { }
void rv_fbx_release(void) { }
long rv_fbx_write(uint64_t off, uintptr_t ubuf, size_t len) { (void)off; (void)ubuf; (void)len; return -1; }
long rv_fbx_flush(unsigned x, unsigned y, unsigned w, unsigned h) { (void)x; (void)y; (void)w; (void)h; return -19; }
void rv_fb_map_inc(void) { }
void rv_fb_map_dec(void) { }
void *rv_fb_page(unsigned idx) { (void)idx; return NULL; }

/* user/linux/anthyprobe.c — Anthy が動かないときの診断（M40 が失敗したときだけ走る）
 *   Anthy が使う 3 つのファイルを、Anthy と同じやり方（open / fstat / mmap）で開いて結果を出す。 */
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

static void probe(const char *fn, int do_mmap)
{
    struct stat st;
    int fd = open(fn, O_RDONLY);
    if (fd < 0) {
        printf("PROBE open %s: FAIL errno=%d (%s)\n", fn, errno, strerror(errno));
        return;
    }
    if (fstat(fd, &st) != 0) {
        printf("PROBE fstat %s: FAIL errno=%d\n", fn, errno);
        close(fd);
        return;
    }
    printf("PROBE open %s: ok size=%ld\n", fn, (long)st.st_size);
    if (do_mmap) {
        void *p = mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, fd, 0);
        if (p == MAP_FAILED) {
            printf("PROBE mmap %s: FAIL errno=%d (%s)\n", fn, errno, strerror(errno));
        } else {
            const unsigned char *b = p;
            printf("PROBE mmap %s: ok first=%02x%02x%02x%02x last=%02x\n", fn, b[0], b[1], b[2], b[3],
                   b[st.st_size - 1]);
            munmap(p, st.st_size);
        }
    }
    close(fd);
}

int main(void)
{
    char buf[64];
    FILE *fp;
    probe("/anthy/anthy-unicode.conf", 0);
    fp = fopen("/anthy/anthy-unicode.conf", "r");
    if (fp != NULL) {
        printf("PROBE fopen conf: ok, first line: %s", fgets(buf, sizeof buf, fp) ? buf : "(none)\n");
        fclose(fp);
    } else {
        printf("PROBE fopen conf: FAIL errno=%d\n", errno);
    }
    probe("/anthy/typetab", 1);
    probe("/anthy/anthy.dic", 1);
    printf("PROBE done\n");
    return 0;
}

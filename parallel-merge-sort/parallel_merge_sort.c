/* Linux / C11.  Build: gcc -O3 -std=c11 -pthread parallel_merge_sort.c -o parallel_merge_sort */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    double value;                 /* 用數值比較，避免把 10 排在 2 前面 */
    char *text;                   /* 輸出原來的數字字串，保留小數位數 */
} Item;

static Item *items, *temp;
static size_t count, workers;
static pthread_barrier_t phase;
static atomic_size_t bad_line;

static void fail(const char *what)
{
    perror(what);
    exit(EXIT_FAILURE);
}

static void *allocate(size_t n, size_t size)
{
    if (n > SIZE_MAX / size) {
        fprintf(stderr, "Input is too large.\n");
        exit(EXIT_FAILURE);
    }
    void *p = malloc(n * size);
    if (!p) fail("malloc");
    return p;
}

/* 讀入一般檔案，用 '\0' 隔開每一行。每個 text 都指向同一塊緩衝區內的不同位置。 */
static char *read_lines(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) fail(path);
    if (fseek(f, 0, SEEK_END) != 0) fail("fseek");
    long len = ftell(f);
    if (len < 0) fail("ftell");
    if (fseek(f, 0, SEEK_SET) != 0) fail("fseek");
    size_t bytes = (size_t)len;
    char *buf = allocate(bytes + 1, 1);
    if (fread(buf, 1, bytes, f) != bytes) {
        fprintf(stderr, "Cannot read all input data.\n");
        exit(EXIT_FAILURE);
    }
    if (fclose(f) != 0) fail("close input");
    buf[bytes] = '\0';
    if (memchr(buf, '\0', bytes)) {
        fprintf(stderr, "Input contains a NUL byte.\n");
        exit(EXIT_FAILURE);
    }
    count = (bytes > 0 && buf[bytes - 1] != '\n');
    for (size_t i = 0; i < bytes; ++i)
        count += (buf[i] == '\n');

    if (count) {
        items = allocate(count, sizeof *items);
        char *s = buf;
        for (size_t i = 0; i < count; ++i) {
            items[i].text = s;
            char *end = strchr(s, '\n');
            if (!end) break;      /* 末行沒有換行符號也算一筆 */
            *end = '\0';
            s = end + 1;
        }
    }
    return buf;
}

static int parse_item(Item *item)
{
    char *s = item->text, *end;
    while (isspace((unsigned char)*s)) ++s;
    errno = 0;
    double value = strtod(s, &end);
    if (s == end || !isfinite(value) || (errno == ERANGE && value == 0.0))
        return 0;
    char *rest = end;
    while (isspace((unsigned char)*rest)) ++rest;
    if (*rest) return 0;
    *end = '\0';
    item->text = s;
    item->value = value;
    return 1;
}

/* 將已排好的 [lo, mid) 與 [mid, hi) 合併到 dst。右段可為空。 */
static void merge(const Item *src, Item *dst, size_t lo, size_t mid, size_t hi)
{
    size_t i = lo, j = mid, k = lo;
    while (i < mid && j < hi) {
        if (src[i].value <= src[j].value) dst[k++] = src[i++];
        else                              dst[k++] = src[j++];
    }
    while (i < mid) dst[k++] = src[i++];
    while (j < hi)  dst[k++] = src[j++];
}

/* 每個工作執行緒只排序自己的區間。短區間改用插入排序。 */
static void sort_range(Item *a, Item *tmp, size_t lo, size_t hi)
{
    if (hi - lo <= 24) {
        for (size_t i = lo + 1; i < hi; ++i) {
            Item key = a[i];
            size_t j = i;
            while (j > lo && a[j - 1].value > key.value) {
                a[j] = a[j - 1];
                --j;
            }
            a[j] = key;
        }
        return;
    }
    size_t mid = lo + (hi - lo) / 2;
    sort_range(a, tmp, lo, mid);
    sort_range(a, tmp, mid, hi);
    if (a[mid - 1].value <= a[mid].value) return;
    merge(a, tmp, lo, mid, hi);
    memcpy(a + lo, tmp + lo, (hi - lo) * sizeof *a);
}

/* 前 count % workers 段各多拿一筆。超過最後一段時回傳陣列終點。 */
static size_t boundary(size_t id)
{
    if (id >= workers) return count;
    size_t extra = count % workers;
    return id * (count / workers) + (id < extra ? id : extra);
}

static void *worker(void *arg)
{
    size_t id = *(size_t *)arg;
    size_t lo = boundary(id), hi = boundary(id + 1);
    for (size_t i = lo; i < hi; ++i) {
        if (!parse_item(&items[i])) {
            atomic_store(&bad_line, i + 1);
            break;
        }
    }
    /* 遇到錯誤時，所有執行緒仍須到達同一個同步點才能一起離開。 */
    pthread_barrier_wait(&phase);
    if (atomic_load(&bad_line)) return NULL;
    sort_range(items, temp, lo, hi);

    Item *src = items, *dst = temp;
    for (size_t span = 1; span < workers; span *= 2) {
        pthread_barrier_wait(&phase);  /* 上一輪的所有寫入都已完成 */
        if (id % (2 * span) == 0) {
            size_t mid = boundary(id + span);
            size_t end = boundary(id + 2 * span);
            merge(src, dst, lo, mid, end);
        }
        /* 即使該執行緒本輪沒有合併工作，也必須交換指標並參加下一輪同步。 */
        Item *swap = src;
        src = dst;
        dst = swap;
    }
    return src;
}

static void check_thread(int error, const char *name)
{
    if (error) {
        fprintf(stderr, "%s: %s\n", name, strerror(error));
        exit(EXIT_FAILURE);
    }
}

static Item *parallel_sort(size_t requested)
{
    if (!count) return NULL;
    workers = requested < count ? requested : count;
    temp = allocate(count, sizeof *temp);
    pthread_t *threads = allocate(workers, sizeof *threads);
    size_t *ids = allocate(workers, sizeof *ids);
    check_thread(pthread_barrier_init(&phase, NULL, (unsigned)workers),
                 "pthread_barrier_init");
    for (size_t t = 0; t < workers; ++t) {
        ids[t] = t;
        check_thread(pthread_create(&threads[t], NULL, worker, &ids[t]),
                     "pthread_create");
    }
    void *sorted = NULL;
    for (size_t t = 0; t < workers; ++t)
        check_thread(pthread_join(threads[t], &sorted), "pthread_join");

    check_thread(pthread_barrier_destroy(&phase), "pthread_barrier_destroy");
    free(ids);
    free(threads);
    return sorted;
}

static void write_result(const char *path, const Item *sorted)
{
    FILE *out = fopen(path, "wb");
    if (!out) fail(path);
    setvbuf(out, NULL, _IOFBF, 1024 * 1024);
    for (size_t i = 0; i < count; ++i) {
        if (fputs(sorted[i].text, out) == EOF || putc_unlocked('\n', out) == EOF)
            fail("write output");
    }
    if (fclose(out) != 0) fail("close output");
}

int main(int argc, char **argv)
{
    const char *in = NULL, *out = NULL;
    long n = 0;
    int opt;
    while ((opt = getopt(argc, argv, "n:i:o:")) != -1) {
        switch (opt) {
        case 'n': {
            char *end;
            errno = 0;
            n = strtol(optarg, &end, 10);
            if (errno || *end || n < 1 || n > INT_MAX) goto usage;
            break;
        }
        case 'i': in = optarg; break;
        case 'o': out = optarg; break;
        default: goto usage;
        }
    }
    if (!n || !in || !out || optind != argc) goto usage;
    struct stat a, b;
    if (stat(in, &a) == 0 && stat(out, &b) == 0 &&
        a.st_dev == b.st_dev && a.st_ino == b.st_ino) {
        fprintf(stderr, "Choose different input and output files.\n");
        return EXIT_FAILURE;
    }
    char *buf = read_lines(in);
    Item *sorted = parallel_sort((size_t)n);
    size_t error = atomic_load(&bad_line);
    if (error) fprintf(stderr, "Invalid number on line %zu.\n", error);
    else write_result(out, sorted);
    free(temp);
    free(items);
    free(buf);
    return error ? EXIT_FAILURE : EXIT_SUCCESS;

usage:
    fprintf(stderr, "Usage: %s -n threads -i input_file -o output_file\n", argv[0]);
    return EXIT_FAILURE;
}

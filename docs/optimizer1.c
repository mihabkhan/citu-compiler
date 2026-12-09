#define OPT_LEVEL 1
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BUCKETS 211              /* hash table size (sections 3.3 to 3.5) */
#define MAX_NAME 31              /* longest identifier (section 2.1) */
#define MAX_PARAMS 8             /* FuncSymbol.params[8] */
#define MAX_MEMBERS 16           /* StructSymbol.members[16] */
#define MAX_TREE_DEPTH 10000     /* deepest tree accepted from prog.ast */

#if defined(__GNUC__)
#define PRINTF_LIKE(a, b) __attribute__((format(printf, a, b)))
#else
#define PRINTF_LIKE(a, b)
#endif

static const char *inputPath = "";

static void *xmalloc(size_t size) {
    void *p = malloc(size);
    if (p == NULL) {
        fprintf(stderr, "icg: out of memory\n");
        exit(2);
    }
    return p;
}

static void *xrealloc(void *ptr, size_t size) {
    void *p = realloc(ptr, size);
    if (p == NULL) {
        fprintf(stderr, "icg: out of memory\n");
        exit(2);
    }
    return p;
}

/* Grows a dynamic array of pointers by one slot and stores item in it. */
static void pushPointer(void ***items, int *count, int *capacity, void *item) {
    if (*count == *capacity) {
        *capacity = *capacity ? *capacity * 2 : 64;
        *items = xrealloc(*items, (size_t)*capacity * sizeof(void *));
    }
    (*items)[(*count)++] = item;
}

/* The input file does not have the .ast format: stop with exit status 2. */
static void fatal(const char *fmt, ...) PRINTF_LIKE(1, 2);
static void fatal(const char *fmt, ...) {
    va_list args;
    fprintf(stderr, "icg: '%s' is malformed: ", inputPath);
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    exit(2);
}

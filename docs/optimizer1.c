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

/* ==================== Abstract Syntax Tree (section 3.6) ==================== */

typedef enum {
    N_PROGRAM, N_DECL, N_ASSIGN, N_WHILE, N_IF, N_ELSE, N_BREAK,
    N_PRINT, N_READ, N_COND, N_BINOP, N_UNARY,
    N_IDENT, N_INDEX, N_INT, N_REAL, N_CHAR,
    N_FUNC, N_PARAM, N_RETURN, N_CALL,     /* functions */
    N_STRUCT, N_FIELD, N_MEMBER            /* structs */
} NodeType;

#define NODE_KIND_COUNT 24
static const char *const KIND_NAMES[NODE_KIND_COUNT] = {
    "PROGRAM", "DECL", "ASSIGN", "WHILE", "IF", "ELSE", "BREAK",
    "PRINT", "READ", "COND", "BINOP", "UNARY",
    "IDENT", "INDEX", "INT", "REAL", "CHAR",
    "FUNC", "PARAM", "RETURN", "CALL",
    "STRUCT", "FIELD", "MEMBER"
};
typedef struct ASTNode {
    NodeType  kind;
    char      value[128];      /* operator, name or literal text */
    char      dataType[8];     /* filled in by semantic analysis */
    int       line;
    struct ASTNode **children; /* ordered child list */
    int       childCount;
    struct ASTNode  *elseBody; /* used only by N_IF */
} ASTNode;

static ASTNode **allNodes = NULL;
static int nodeCount = 0;
static int nodeCapacity = 0;

static ASTNode *astNew(NodeType kind, const char *value, int line) {
    ASTNode *node = xmalloc(sizeof(ASTNode));
    node->kind = kind;
    snprintf(node->value, sizeof node->value, "%s", value);
    node->dataType[0] = '\0';
    node->line = line;
    node->children = NULL;
    node->childCount = 0;
    node->elseBody = NULL;
    pushPointer((void ***)&allNodes, &nodeCount, &nodeCapacity, node);
    return node;
}

static void astAddChild(ASTNode *parent, ASTNode *child) {
    parent->children = xrealloc(parent->children,
                                (size_t)(parent->childCount + 1) * sizeof(ASTNode *));
    parent->children[parent->childCount++] = child;
}

static void astFreeAll(void) {
    int i;
    for (i = 0; i < nodeCount; i++) {
        free(allNodes[i]->children);
        free(allNodes[i]);
    }
    free(allNodes);
    allNodes = NULL;
    nodeCount = nodeCapacity = 0;
}

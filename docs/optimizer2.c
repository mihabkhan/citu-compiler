#define OPT_LEVEL 2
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




/* ==================== Reading prog.ast (section 4.2) ==================== */

/* Reads one line of any length into *buffer. Returns 0 at end of file. */
static int readLine(FILE *f, char **buffer, size_t *capacity, size_t *length) {
    int c;
    size_t n = 0;

    while ((c = fgetc(f)) != EOF && c != '\n') {
        if (n + 1 >= *capacity) {
            *capacity = *capacity ? *capacity * 2 : 256;
            *buffer = xrealloc(*buffer, *capacity);
        }
        (*buffer)[n++] = (char)c;
    }
    if (c == EOF && n == 0) {
        return 0;
    }
    if (*buffer == NULL) {
        *capacity = 256;
        *buffer = xmalloc(*capacity);
    }
    if (n > 0 && (*buffer)[n - 1] == '\r') {
        n--;
    }
    (*buffer)[n] = '\0';
    *length = n;
    return 1;
}

/* Removes a trailing "(line N)" from text and returns N, or 0 if absent. */
static int takeLineSuffix(char *text) {
    size_t len = strlen(text);
    char *found = NULL;
    char *p;
    size_t digitCount;

    if (len == 0 || text[len - 1] != ')') {
        return 0;
    }
    for (p = strstr(text, "(line "); p != NULL; p = strstr(p + 1, "(line ")) {
        found = p;
    }
    if (found == NULL || (found != text && found[-1] != ' ')) {
        return 0;
    }
    digitCount = (size_t)(text + len - 1 - (found + 6));
    if (digitCount == 0 || digitCount > 9 ||
        strspn(found + 6, "0123456789") != digitCount) {
        return 0;
    }
    len = (size_t)atoi(found + 6);
    if (len == 0) {
        return 0;
    }
    if (found != text) {
        found--;
    }
    *found = '\0';
    return (int)len;
}

static int kindFromName(const char *name) {
    int i;
    for (i = 0; i < NODE_KIND_COUNT; i++) {
        if (strcmp(KIND_NAMES[i], name) == 0) {
            return i;
        }
    }
    return -1;
}

/* Builds the tree from the indented text form: two spaces per level. A node
 * without "(line N)" takes the line number of its parent. */
static ASTNode *readTree(const char *path) {
    FILE *f = fopen(path, "r");
    ASTNode **stack = NULL;
    int stackCapacity = 0;
    int lastDepth = -1;
    ASTNode *root = NULL;
    char *buffer = NULL;
    size_t capacity = 0, length = 0;
    int fileLine = 0;

    if (f == NULL) {
        fprintf(stderr, "icg: cannot open '%s'\n", path);
        exit(2);
    }

    while (readLine(f, &buffer, &capacity, &length)) {
        size_t indent;
        int depth, kind, line;
        char *text, *rest, *space;
        ASTNode *node;

        fileLine++;
        if (memchr(buffer, '\0', length) != NULL) {
            fatal("line %d of the file contains a NUL byte", fileLine);
        }
        if (length == 0) {
            continue;
        }
        indent = strspn(buffer, " ");
        if (indent % 2 != 0 || indent / 2 > MAX_TREE_DEPTH) {
            fatal("line %d of the file has a bad indentation", fileLine);
        }
        depth = (int)(indent / 2);
        if ((root == NULL && depth != 0) ||
            (root != NULL && (depth == 0 || depth > lastDepth + 1))) {
            fatal("line %d of the file has a bad indentation", fileLine);
        }

        text = buffer + indent;
        space = strchr(text, ' ');
        rest = "";
        if (space != NULL) {
            *space = '\0';
            rest = space + 1;
        }
        kind = kindFromName(text);
        if (kind < 0) {
            fatal("line %d of the file has the unknown node type '%.40s'",
                  fileLine, text);
        }
        line = takeLineSuffix(rest);
        if (strlen(rest) >= sizeof root->value) {
            fatal("line %d of the file has a value that is too long", fileLine);
        }
        if (line == 0) {
            line = depth > 0 ? stack[depth - 1]->line : 1;
        }

        node = astNew((NodeType)kind, rest, line);
        if (root == NULL) {
            if (kind != N_PROGRAM) {
                fatal("the tree must start with a PROGRAM node");
            }
            root = node;
        } else {
            ASTNode *parent = stack[depth - 1];
            if (kind == N_PROGRAM) {
                fatal("line %d of the file has a second PROGRAM node", fileLine);
            }
            if (kind == N_ELSE) {
                if (parent->kind != N_IF || parent->elseBody != NULL) {
                    fatal("line %d of the file has an ELSE outside an IF", fileLine);
                }
                parent->elseBody = node;
            } else {
                if (parent->elseBody != NULL) {
                    fatal("line %d of the file comes after the ELSE of its IF", fileLine);
                }
                astAddChild(parent, node);
            }
        }

        if (depth >= stackCapacity) {
            stackCapacity = stackCapacity ? stackCapacity * 2 : 64;
            if (stackCapacity <= depth) {
                stackCapacity = depth + 1;
            }
            stack = xrealloc(stack, (size_t)stackCapacity * sizeof(ASTNode *));
        }
        stack[depth] = node;
        lastDepth = depth;
    }

    if (ferror(f)) {
        fprintf(stderr, "icg: cannot read '%s'\n", path);
        exit(2);
    }
    fclose(f);
    free(buffer);
    free(stack);
    if (root == NULL) {
        fatal("the file is empty");
    }
    return root;
}

/* ---------- shape checks for nodes read from the file ---------- */

static void expectChildren(const ASTNode *n, int minimum, int maximum) {
    if (n->childCount < minimum || n->childCount > maximum) {
        fatal("%s node near source line %d has %d children",
              KIND_NAMES[n->kind], n->line, n->childCount);
    }
}

/* Checks that text is an identifier: [a-zA-Z_][a-zA-Z0-9_]*, at most 31. */
static void checkName(const char *text, const ASTNode *n) {
    size_t i, len = strlen(text);
    int ok = len >= 1 && len <= MAX_NAME;

    for (i = 0; ok && i < len; i++) {
        char c = text[i];
        int letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        int digit = c >= '0' && c <= '9';
        ok = letter || (digit && i > 0);
    }
    if (!ok) {
        fatal("%s node near source line %d has the bad name '%.40s'",
              KIND_NAMES[n->kind], n->line, text);
    }
}

/* Splits text at single spaces into at most max words of < 128 characters.
 * Returns the number of words, or -1 if there are more than max. */
static int splitWords(const char *text, char words[][128], int max) {
    int count = 0;
    const char *start = text;

    for (;;) {
        const char *end = strchr(start, ' ');
        size_t n = end ? (size_t)(end - start) : strlen(start);
        if (count == max) {
            return -1;
        }
        memcpy(words[count], start, n);
        words[count][n] = '\0';
        count++;
        if (end == NULL) {
            return count;
        }
        start = end + 1;
    }
}

/* ==================== Types (section 2.3, rule 4) ==================== */

typedef enum {
    TY_INT16, TY_INT32, TY_UINT16, TY_UINT32, TY_REAL, TY_CHAR,
    TY_KHALI,     /* only the result of calling a khali function */
    TY_ERROR      /* an error was already reported for this expression */
} Ty;

static const char *const TY_NAMES[] = {
    "int16", "int32", "uint16", "uint32", "real", "char", "khali", "error"
};

/* Returns the scalar type with this name, or -1. */
static int scalarFromName(const char *name) {
    int i;
    for (i = TY_INT16; i <= TY_CHAR; i++) {
        if (strcmp(TY_NAMES[i], name) == 0) {
            return i;
        }
    }
    return -1;
}

static int isUnsignedType(Ty t) {
    return t == TY_UINT16 || t == TY_UINT32;
}

static int typeBytes(Ty t) {
    switch (t) {
        case TY_CHAR:   return 1;
        case TY_INT16:
        case TY_UINT16: return 2;
        default:        return 4;
    }
}

/* Result type of an arithmetic operation. Integer types give the wider type;
 * for two types of the same width, the unsigned one wins. Any real gives real. */
static Ty widerType(Ty a, Ty b) {
    if (a == TY_ERROR || b == TY_ERROR) return TY_ERROR;
    if (a == TY_REAL || b == TY_REAL)   return TY_REAL;
    if (typeBytes(a) != typeBytes(b))   return typeBytes(a) > typeBytes(b) ? a : b;
    return isUnsignedType(a) ? a : b;
}
/* ==================== Tables (sections 3.3 to 3.5) ==================== */

typedef enum { K_VARIABLE, K_ARRAY, K_PARAM, K_STRUCTVAR } SymKind;
static const char *const SYMKIND_NAMES[] = { "VARIABLE", "ARRAY", "PARAM", "STRUCTVAR" };

typedef struct Symbol {
    char    name[32];
    char    type[32];     /* int16, int32, uint16, uint32, real, char, or a struct name */
    SymKind kind;
    int     arraySize;    /* 0 for scalars */
    int     sizeBytes;
    int     offset;       /* global: data segment offset; local: frame offset */
    char    scope[32];    /* "global" or the function name */
    int     declLine;
    struct Symbol *next;  /* chaining */
} Symbol;

typedef struct { Symbol *buckets[BUCKETS]; } SymbolTable;

typedef struct { char name[32]; char type[8]; } Param;

typedef struct FuncSymbol {
    char  name[32];
    char  returnType[8];  /* a type name or "khali" */
    int   paramCount;
    Param params[MAX_PARAMS];
    int   declLine;
    struct FuncSymbol *next;
} FuncSymbol;

typedef struct { FuncSymbol *buckets[BUCKETS]; } FuncTable;

typedef struct { char name[32]; char type[8]; int sizeBytes; int offset; } Member;

typedef struct StructSymbol {
    char   name[32];
    int    memberCount;
    Member members[MAX_MEMBERS];
    int    totalBytes;
    int    declLine;
    struct StructSymbol *next;
} StructSymbol;

typedef struct { StructSymbol *buckets[BUCKETS]; } StructTable;

/* hashpjw (Aho, Sethi and Ullman), used with a prime table size of 211. */
static unsigned hashName(const char *name) {
    unsigned h = 0, g;
    for (; *name != '\0'; name++) {
        h = (h << 4) + (unsigned char)*name;
        g = h & 0xF0000000u;
        if (g != 0) {
            h ^= g >> 24;
            h ^= g;
        }
    }
    return h % BUCKETS;
}

/* ==================== Compile errors (section 3.8) ==================== */

typedef struct {
    int  line, column;
    char phase[10];
    char msg[128];
} CompileError;

static CompileError *errorList = NULL;
static int errorTotal = 0;
static int errorCapacity = 0;

static void icgError(int line, const char *fmt, ...) PRINTF_LIKE(2, 3);
static void icgError(int line, const char *fmt, ...) {
    CompileError *e;
    va_list args;
    if (errorTotal == errorCapacity) {
        errorCapacity = errorCapacity ? errorCapacity * 2 : 16;
        errorList = xrealloc(errorList, (size_t)errorCapacity * sizeof(CompileError));
    }
    e = &errorList[errorTotal++];
    e->line = line;
    e->column = 0;
    snprintf(e->phase, sizeof e->phase, "ICG");
    va_start(args, fmt);
    vsnprintf(e->msg, sizeof e->msg, fmt, args);
    va_end(args);
}

/* prog.ast and prog.sym disagree: they come from different runs. */
static void mismatch(const char *fmt, ...) PRINTF_LIKE(1, 2);
static void mismatch(const char *fmt, ...) {
    va_list args;
    fprintf(stderr, "icg: the .ast and .sym files do not match "
                    "(run the parser and semantic analyzer again): ");
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    exit(2);
}

/* ==================== Reading prog.sym (section 4.3) ==================== */

static SymbolTable symbolTable;   /* all scopes: a symbol is found by scope and name */
static FuncTable   funcTable;
static StructTable structTable;

static Symbol       **symbolRows = NULL;
static int            symbolCount = 0, symbolCapacity = 0;
static FuncSymbol   **funcRows = NULL;
static int            funcCount = 0, funcCapacity = 0;
static StructSymbol **structRows = NULL;
static int            structCount = 0, structCapacity = 0;

static Symbol *findSymbol(const char *scope, const char *name) {
    Symbol *s;
    for (s = symbolTable.buckets[hashName(name)]; s != NULL; s = s->next) {
        if (strcmp(s->name, name) == 0 && strcmp(s->scope, scope) == 0) {
            return s;
        }
    }
    return NULL;
}

/* True if any variable, in any scope, has this name. */
static int isVariableName(const char *name) {
    Symbol *s;
    for (s = symbolTable.buckets[hashName(name)]; s != NULL; s = s->next) {
        if (strcmp(s->name, name) == 0) {
            return 1;
        }
    }
    return 0;
}

static FuncSymbol *findFunction(const char *name) {
    FuncSymbol *f;
    for (f = funcTable.buckets[hashName(name)]; f != NULL; f = f->next) {
        if (strcmp(f->name, name) == 0) {
            return f;
        }
    }
    return NULL;
}

static StructSymbol *findStruct(const char *name) {
    StructSymbol *s;
    for (s = structTable.buckets[hashName(name)]; s != NULL; s = s->next) {
        if (strcmp(s->name, name) == 0) {
            return s;
        }
    }
    return NULL;
}

/* Splits line at spaces and tabs. Returns the number of tokens, or max + 1
 * if there are more than max. */
static int splitTokens(char *line, char **tokens, int max) {
    int count = 0;
    char *p = line;

    for (;;) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') return count;
        if (count == max) return max + 1;
        tokens[count++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') p++;
        if (*p != '\0') *p++ = '\0';
    }
}

static int parseCount(const char *text, int fileLine) {
    size_t len = strlen(text);
    if (len == 0 || len > 9 || strspn(text, "0123456789") != len) {
        fatal("line %d of the file has the bad number '%.20s'", fileLine, text);
    }
    return atoi(text);
}

static void copyName(char *dest, size_t size, const char *text, int fileLine) {
    if (text[0] == '\0' || strlen(text) >= size) {
        fatal("line %d of the file has the bad name '%.40s'", fileLine, text);
    }
    snprintf(dest, size, "%s", text);
}

static void addSymbol(char **tok, int fileLine) {
    Symbol *s = xmalloc(sizeof(Symbol));
    int k, found = -1;
    unsigned h;

    memset(s, 0, sizeof *s);
    pushPointer((void ***)&symbolRows, &symbolCount, &symbolCapacity, s);
    copyName(s->name, sizeof s->name, tok[0], fileLine);
    copyName(s->type, sizeof s->type, tok[1], fileLine);
    for (k = 0; k < 4; k++) {
        if (strcmp(tok[2], SYMKIND_NAMES[k]) == 0) found = k;
    }
    if (found < 0 || (found != K_STRUCTVAR && scalarFromName(s->type) < 0)) {
        fatal("line %d of the file has a bad symbol", fileLine);
    }
    s->kind = (SymKind)found;
    s->arraySize = parseCount(tok[3], fileLine);
    s->sizeBytes = parseCount(tok[4], fileLine);
    s->offset = parseCount(tok[5], fileLine);
    copyName(s->scope, sizeof s->scope, tok[6], fileLine);
    s->declLine = parseCount(tok[7], fileLine);
    if (findSymbol(s->scope, s->name) != NULL) {
        fatal("line %d of the file repeats the symbol '%s'", fileLine, s->name);
    }
    h = hashName(s->name);
    s->next = symbolTable.buckets[h];
    symbolTable.buckets[h] = s;
}
static void addFunction(const char *name, const char *returnType, const char *line,
                        int fileLine) {
    FuncSymbol *f = xmalloc(sizeof(FuncSymbol));
    unsigned h;

    memset(f, 0, sizeof *f);
    pushPointer((void ***)&funcRows, &funcCount, &funcCapacity, f);
    copyName(f->name, sizeof f->name, name, fileLine);
    copyName(f->returnType, sizeof f->returnType, returnType, fileLine);
    if (strcmp(f->returnType, "khali") != 0 && scalarFromName(f->returnType) < 0) {
        fatal("line %d of the file has a bad return type", fileLine);
    }
    if (findFunction(f->name) != NULL) {
        fatal("line %d of the file repeats the function '%s'", fileLine, f->name);
    }
    f->declLine = parseCount(line, fileLine);
    h = hashName(f->name);
    f->next = funcTable.buckets[h];
    funcTable.buckets[h] = f;
}

static StructSymbol *addStruct(const char *name, int fileLine) {
    StructSymbol *st = xmalloc(sizeof(StructSymbol));
    unsigned h;

    memset(st, 0, sizeof *st);
    pushPointer((void ***)&structRows, &structCount, &structCapacity, st);
    copyName(st->name, sizeof st->name, name, fileLine);
    if (findStruct(st->name) != NULL) {
        fatal("line %d of the file repeats the struct '%s'", fileLine, st->name);
    }
    h = hashName(st->name);
    st->next = structTable.buckets[h];
    structTable.buckets[h] = st;
    return st;
}

/* Reads the tables and returns the number of semantic errors the file reports. */
static int readSymbols(const char *path) {
    enum { HEADER, SYMBOLS, BETWEEN, FUNC_HEADER, FUNCTIONS, STRUCTS } section = HEADER;
    FILE *f = fopen(path, "r");
    StructSymbol *st = NULL;
    char *buffer = NULL;
    size_t capacity = 0, length = 0;
    int fileLine = 0, errors = -1;

    if (f == NULL) {
        fprintf(stderr, "icg: cannot open '%s' (run the semantic analyzer first)\n", path);
        exit(2);
    }
    inputPath = path;

    while (errors < 0 && readLine(f, &buffer, &capacity, &length)) {
        char *tok[41];
        int n;

        fileLine++;
        if (memchr(buffer, '\0', length) != NULL) {
            fatal("line %d of the file contains a NUL byte", fileLine);
        }
        if (section != HEADER && strcmp(buffer, "--") == 0) {
            section = BETWEEN;
            st = NULL;
            continue;
        }
        switch (section) {
            case HEADER:
                n = splitTokens(buffer, tok, 8);
                if (n != 8 || strcmp(tok[0], "NAME") != 0) {
                    fatal("the file does not start with the symbol table header");
                }
                section = SYMBOLS;
                break;
            case SYMBOLS:
                if (splitTokens(buffer, tok, 8) != 8) {
                    fatal("line %d of the file is not a symbol row", fileLine);
                }
                addSymbol(tok, fileLine);
                break;
            case BETWEEN:
                if (strcmp(buffer, "FUNCTIONS") == 0) {
                    section = FUNC_HEADER;
                } else if (strcmp(buffer, "STRUCTS") == 0) {
                    section = STRUCTS;
                } else if (strncmp(buffer, "ERRORS: ", 8) == 0) {
                    errors = parseCount(buffer + 8, fileLine);
                } else {
                    fatal("line %d of the file starts an unknown section", fileLine);
                }
                break;
            case FUNC_HEADER:
                section = FUNCTIONS;
                break;
            case FUNCTIONS:
                n = splitTokens(buffer, tok, 40);
                if (n < 4 || n > 40) {
                    fatal("line %d of the file is not a function row", fileLine);
                }
                addFunction(tok[0], tok[1], tok[n - 1], fileLine);
                break;
            case STRUCTS:
                if (buffer[0] == '\0' || buffer[0] == '(') {
                    break;      /* blank line or padding note */
                }
                n = splitTokens(buffer, tok, 40);
                if (n == 7 && strcmp(tok[0], "STRUCT") == 0) {
                    st = addStruct(tok[1], fileLine);
                } else if (n == 4 && st != NULL && strcmp(tok[0], "MEMBER") == 0 &&
                           strcmp(tok[1], "TYPE") == 0) {
                    break;      /* member header */
                } else if (n == 4 && st != NULL && st->memberCount < MAX_MEMBERS &&
                           scalarFromName(tok[1]) >= 0) {
                    Member *m = &st->members[st->memberCount++];
                    copyName(m->name, sizeof m->name, tok[0], fileLine);
                    copyName(m->type, sizeof m->type, tok[1], fileLine);
                    m->sizeBytes = parseCount(tok[2], fileLine);
                    m->offset = parseCount(tok[3], fileLine);
                } else {
                    fatal("line %d of the file is not part of a struct layout", fileLine);
                }
                break;
        }
    }
    if (ferror(f)) {
        fprintf(stderr, "icg: cannot read '%s'\n", path);
        exit(2);
    }
    fclose(f);
    free(buffer);
    if (errors < 0) {
        fatal("the file has no ERRORS line");
    }
    return errors;
}

/* ==================== Three-address code (section 3.7) ==================== */

#define NO_TYPE TY_ERROR   /* for instructions that have no result type */

typedef struct {
    char op[12];       /* +, -, *, /, %, =, []=, =[], ., .=, goto, ifFalse, label,
                          print, read, param, call, return */
    char relop[3];     /* only for ifFalse: <, >, <=, >=, ==, != */
    char arg1[80];
    char arg2[80];
    char result[80];
    char type[8];      /* type of the result (int32, real, ...) */
} Quad;

typedef struct { Quad *code; int count, capacity; } QuadList;

/* An address: a variable name, a constant or a temporary, with its type. */
typedef struct {
    char text[80];
    Ty   type;
} Operand;

typedef struct { char name[16]; Ty type; } TempInfo;
typedef struct { char name[32]; int line; } GlobalUse;

static QuadList quads = { NULL, 0, 0 };
static int tempCount = 0, labelCount = 0;
static TempInfo *temps = NULL;
static int tempTotal = 0, tempCapacity = 0;

/* Loop-exit label stack: the label each 'nikal' jumps to. */
static char (*exitLabels)[16] = NULL;
static int exitDepth = 0, exitCapacity = 0;

/* Current-function pointer and the local names declared so far in it. */
static const FuncSymbol *currentFunc = NULL;
static char (*localNames)[32] = NULL;
static int localCount = 0, localCapacity = 0;
static GlobalUse *globalUses = NULL;
static int globalUseCount = 0, globalUseCapacity = 0;

/* Operands of the calls being built; nested calls share the stack. */
static Operand *argStack = NULL;
static int argCount = 0, argCapacity = 0;

static void *grow(void *items, int count, int *capacity, size_t itemSize) {
    if (count == *capacity) {
        *capacity = *capacity ? *capacity * 2 : 32;
        items = xrealloc(items, (size_t)*capacity * itemSize);
    }
    return items;
}

static void emit(const char *op, const char *relop, const char *arg1,
                 const char *arg2, const char *result, Ty type) {
    Quad *q;
    quads.code = grow(quads.code, quads.count, &quads.capacity, sizeof(Quad));
    q = &quads.code[quads.count++];
    memset(q, 0, sizeof *q);
    snprintf(q->op, sizeof q->op, "%s", op);
    snprintf(q->relop, sizeof q->relop, "%s", relop);
    snprintf(q->arg1, sizeof q->arg1, "%s", arg1);
    snprintf(q->arg2, sizeof q->arg2, "%s", arg2);
    snprintf(q->result, sizeof q->result, "%s", result);
    snprintf(q->type, sizeof q->type, "%s", type == NO_TYPE ? "" : TY_NAMES[type]);
}

static void emitLabel(const char *label) {
    emit("label", "", "", "", label, NO_TYPE);
}

/* t1, t2, ...: a number is skipped when a variable or function already has
 * that name, so a temporary never clashes with a name in the program. */
static void newTemp(Ty type, char *out) {
    do {
        snprintf(out, 16, "t%d", ++tempCount);
    } while (isVariableName(out) || findFunction(out) != NULL);
    temps = grow(temps, tempTotal, &tempCapacity, sizeof(TempInfo));
    snprintf(temps[tempTotal].name, sizeof temps[0].name, "%s", out);
    temps[tempTotal].type = type;
    tempTotal++;
}

/* L1, L2, ...: a number is skipped when a function has that name, because
 * labels and function entries are written the same way. */
static void newLabel(char *out) {
    do {
        snprintf(out, 16, "L%d", ++labelCount);
    } while (findFunction(out) != NULL);
}

static int isDeclaredLocal(const char *name) {
    int i;
    for (i = 0; i < localCount; i++) {
        if (strcmp(localNames[i], name) == 0) return 1;
    }
    return 0;
}
/* A local becomes visible from its declaration on. If the function already
 * used the global of the same name, both would be written with the same name
 * in the TAC, so this is reported as an error. */
static void declareLocal(const char *name, int line) {
    int i;
    for (i = 0; i < globalUseCount; i++) {
        if (strcmp(globalUses[i].name, name) == 0) {
            icgError(line, "'%s' uses the global '%s' on line %d before declaring a local '%s'; rename the local",
                     currentFunc->name, name, globalUses[i].line, name);
        }
    }
    localNames = grow(localNames, localCount, &localCapacity, sizeof localNames[0]);
    snprintf(localNames[localCount++], sizeof localNames[0], "%s", name);
}

static Symbol *lookupVariable(const char *name, int line) {
    Symbol *s;
    if (currentFunc != NULL && isDeclaredLocal(name)) {
        s = findSymbol(currentFunc->name, name);
    } else {
        s = findSymbol("global", name);
        if (currentFunc != NULL && s != NULL) {
            int i, seen = 0;
            for (i = 0; i < globalUseCount; i++) {
                seen |= strcmp(globalUses[i].name, name) == 0;
            }
            if (!seen) {
                globalUses = grow(globalUses, globalUseCount, &globalUseCapacity, sizeof(GlobalUse));
                snprintf(globalUses[globalUseCount].name, sizeof globalUses[0].name, "%s", name);
                globalUses[globalUseCount].line = line;
                globalUseCount++;
            }
        }
    }
    if (s == NULL) {
        mismatch("'%s' near source line %d is not in the symbol table", name, line);
    }
    return s;
}

static Ty symbolType(const Symbol *s) {
    int t = scalarFromName(s->type);
    if (t < 0) {
        mismatch("'%s' does not have a scalar type", s->name);
    }
    return (Ty)t;
}

/* Splits the MEMBER value "v.f" and returns the member's type. */
static Ty memberParts(const ASTNode *n, char *variable, const char **field, Symbol **sym) {
    const char *dot = strchr(n->value, '.');
    StructSymbol *st;
    int i;

    expectChildren(n, 0, 0);
    if (dot == NULL || (size_t)(dot - n->value) > MAX_NAME) {
        fatal("MEMBER node near source line %d has the bad value '%.40s'", n->line, n->value);
    }
    memcpy(variable, n->value, (size_t)(dot - n->value));
    variable[dot - n->value] = '\0';
    *field = dot + 1;
    checkName(variable, n);
    checkName(*field, n);

    *sym = lookupVariable(variable, n->line);
    st = (*sym)->kind == K_STRUCTVAR ? findStruct((*sym)->type) : NULL;
    for (i = 0; st != NULL && i < st->memberCount; i++) {
        if (strcmp(st->members[i].name, *field) == 0) {
            return scalarFromName(st->members[i].type) < 0 ? TY_INT32
                   : (Ty)scalarFromName(st->members[i].type);
        }
    }
    mismatch("'%s' near source line %d is not a struct member", n->value, n->line);
    return TY_ERROR;
}

static Symbol *arraySymbol(const ASTNode *n) {
    Symbol *s;
    expectChildren(n, 1, 1);
    checkName(n->value, n);
    s = lookupVariable(n->value, n->line);
    if (s->kind != K_ARRAY) {
        mismatch("'%s' near source line %d is not an array", n->value, n->line);
    }
    return s;
}

static Operand genExpr(const ASTNode *n);

/* Literal operand. Integer literals are int32, or uint32 above 2147483647. */
static Operand literal(const ASTNode *n) {
    Operand r;
    const char *p = n->value;
    size_t len = strlen(p);

    expectChildren(n, 0, 0);
    if (n->kind == N_INT) {
        if (len == 0 || strspn(p, "0123456789") != len) {
            fatal("INT node near source line %d has the bad value '%.40s'", n->line, p);
        }
        while (len > 1 && *p == '0') { p++; len--; }   /* compare without leading zeros */
        if (len > 10 || (len == 10 && strcmp(p, "4294967295") > 0)) {
            mismatch("the literal %.40s near source line %d is too large", n->value, n->line);
        }
        r.type = (len < 10 || strcmp(p, "2147483647") <= 0) ? TY_INT32 : TY_UINT32;
    } else if (n->kind == N_REAL) {
        size_t whole = strspn(p, "0123456789");
        if (whole == 0 || p[whole] != '.' || p[whole + 1] == '\0' ||
            strspn(p + whole + 1, "0123456789") != strlen(p + whole + 1)) {
            fatal("REAL node near source line %d has the bad value '%.40s'", n->line, p);
        }
        r.type = TY_REAL;
    } else {
        if (len != 3 || p[0] != '\'' || p[2] != '\'' || p[1] < 0x20 || p[1] > 0x7E) {
            fatal("CHAR node near source line %d has the bad value '%.40s'", n->line, p);
        }
        r.type = TY_CHAR;
    }
    snprintf(r.text, sizeof r.text, "%.79s", n->value);
    return r;
}

/* '-' applied (perhaps more than once) to an INT or REAL literal is folded
 * into one constant, such as -3. Returns 0 for anything else. */
static int foldNegation(const ASTNode *n, Operand *out) {
    const ASTNode *p = n;
    Operand lit;
    int minus = 0;

    while (p->kind == N_UNARY) {
        expectChildren(p, 1, 1);
        if (strcmp(p->value, "-") != 0) {
            fatal("UNARY node near source line %d has the operator '%.40s'", p->line, p->value);
        }
        minus++;
        p = p->children[0];
    }
    if (p->kind != N_INT && p->kind != N_REAL) {
        return 0;
    }
    lit = literal(p);
    snprintf(out->text, sizeof out->text, "%s%.78s", minus % 2 ? "-" : "", lit.text);
    out->type = lit.type;
    if (lit.type == TY_UINT32 && strcmp(lit.text, "2147483648") == 0) {
        out->type = TY_INT32;    /* -2147483648 fits in int32 (as in the semantic analyzer) */
    }
    return 1;
}

/* call_expr / call_stmt: every argument is evaluated first, then the
 * param instructions are written, then the call. */
static Operand genCall(const ASTNode *n, int asValue) {
    Operand result;
    FuncSymbol *f;
    char count[16];
    int i, base = argCount;
    Ty ret;

    checkName(n->value, n);
    f = findFunction(n->value);
    if (f == NULL) {
        mismatch("the function '%s' near source line %d is not in the function table",
                 n->value, n->line);
    }
    for (i = 0; i < n->childCount; i++) {
        Operand arg = genExpr(n->children[i]);
        argStack = grow(argStack, argCount, &argCapacity, sizeof(Operand));
        argStack[argCount++] = arg;
    }
    for (i = base; i < argCount; i++) {
        emit("param", "", argStack[i].text, "", "", argStack[i].type);
    }
    argCount = base;

    snprintf(count, sizeof count, "%d", n->childCount);
    ret = strcmp(f->returnType, "khali") == 0 ? TY_KHALI : (Ty)scalarFromName(f->returnType);
    memset(&result, 0, sizeof result);
    result.type = ret;
    if (asValue) {
        if (ret == TY_KHALI) {
            mismatch("the khali function '%s' is used as a value near source line %d",
                     f->name, n->line);
        }
        newTemp(ret, result.text);
        emit("call", "", f->name, count, result.text, ret);
    } else {
        emit("call", "", f->name, count, "", ret == TY_KHALI ? NO_TYPE : ret);
    }
    return result;
}

static Operand genExpr(const ASTNode *n) {
    Operand r;
    Symbol *s;

    memset(&r, 0, sizeof r);
    switch (n->kind) {
        case N_INT:
        case N_REAL:
        case N_CHAR:
            return literal(n);

        case N_IDENT:
            expectChildren(n, 0, 0);
            checkName(n->value, n);
            s = lookupVariable(n->value, n->line);
            if (s->kind != K_VARIABLE && s->kind != K_PARAM) {
                mismatch("'%s' near source line %d is not a scalar variable", n->value, n->line);
            }
            snprintf(r.text, sizeof r.text, "%s", s->name);
            r.type = symbolType(s);
            return r;

        case N_INDEX: {                        /* t = a[i] */
            Operand index;
            s = arraySymbol(n);
            index = genExpr(n->children[0]);
            r.type = symbolType(s);
            newTemp(r.type, r.text);
            emit("=[]", "", s->name, index.text, r.text, r.type);
            return r;
        }

        case N_MEMBER: {                       /* t = v.f */
            char variable[MAX_NAME + 1];
            const char *field;
            r.type = memberParts(n, variable, &field, &s);
            newTemp(r.type, r.text);
            emit(".", "", variable, field, r.text, r.type);
            return r;
        }

        case N_BINOP: {                        /* t = a op b */
            Operand left, right;
            expectChildren(n, 2, 2);
            if (strlen(n->value) != 1 || strchr("+-*/%", n->value[0]) == NULL) {
                fatal("BINOP node near source line %d has the operator '%.40s'", n->line, n->value);
            }
            left = genExpr(n->children[0]);
            right = genExpr(n->children[1]);
            r.type = widerType(left.type, right.type);
            newTemp(r.type, r.text);
            emit(n->value, "", left.text, right.text, r.text, r.type);
            return r;
        }

        case N_UNARY: {                        /* t = 0 - x, or t = -1.0 * x for real */
            Operand operand;
            if (foldNegation(n, &r)) {
                return r;
            }
            expectChildren(n, 1, 1);
            if (strcmp(n->value, "-") != 0) {
                fatal("UNARY node near source line %d has the operator '%.40s'", n->line, n->value);
            }
            operand = genExpr(n->children[0]);
            r.type = operand.type;
            newTemp(r.type, r.text);
            /* There is no unary quad. For real, 0.0 - x would turn -0.0 into
             * +0.0, but -1.0 * x is exact. */
            if (r.type == TY_REAL) {
                emit("*", "", "-1.0", operand.text, r.text, r.type);
            } else {
                emit("-", "", "0", operand.text, r.text, r.type);
            }
            return r;
        }

        case N_CALL:
            return genCall(n, 1);

        default:
            fatal("%s node near source line %d cannot be part of an expression",
                  KIND_NAMES[n->kind], n->line);
    }
    return r;
}

/* ifFalse x relop y goto label. The Citu '=' is written '=='. */
static void genCondition(const ASTNode *n, const char *falseLabel) {
    static const char *const relops[] = { "=", "!=", "<", ">", "<=", ">=" };
    Operand left, right;
    size_t i;
    int known = 0;

    if (n->kind != N_COND) {
        fatal("%s node near source line %d is not a condition", KIND_NAMES[n->kind], n->line);
    }
    expectChildren(n, 2, 2);
    for (i = 0; i < sizeof relops / sizeof relops[0]; i++) {
        known |= strcmp(n->value, relops[i]) == 0;
    }
    if (!known) {
        fatal("COND node near source line %d has the operator '%.40s'", n->line, n->value);
    }
    left = genExpr(n->children[0]);
    right = genExpr(n->children[1]);
    emit("ifFalse", strcmp(n->value, "=") == 0 ? "==" : n->value, left.text, right.text,
         falseLabel, widerType(left.type, right.type));
}

static void genStatement(const ASTNode *n);
static void genDeclaration(const ASTNode *n);

static void genItems(const ASTNode *parent, int start, int allowDeclarations) {
    int i;
    for (i = start; i < parent->childCount; i++) {
        const ASTNode *c = parent->children[i];
        if (c->kind == N_DECL && allowDeclarations) {
            genDeclaration(c);
        } else {
            genStatement(c);
        }
    }
}

static void genStatement(const ASTNode *n) {
    Operand value;
    Symbol *s;
    char label1[16], label2[16];

    switch (n->kind) {
        case N_ASSIGN: {
            const ASTNode *target;
            expectChildren(n, 2, 2);
            target = n->children[0];
            if (target->kind == N_IDENT) {                 /* x = y */
                expectChildren(target, 0, 0);
                checkName(target->value, target);
                s = lookupVariable(target->value, n->line);
                if (s->kind != K_VARIABLE && s->kind != K_PARAM) {
                    mismatch("'%s' near source line %d is not a scalar variable", s->name, n->line);
                }
                value = genExpr(n->children[1]);
                emit("=", "", value.text, "", s->name, symbolType(s));
            } else if (target->kind == N_INDEX) {          /* a[i] = v */
                Operand index;
                s = arraySymbol(target);
                index = genExpr(target->children[0]);
                value = genExpr(n->children[1]);
                emit("[]=", "", index.text, value.text, s->name, symbolType(s));
            } else if (target->kind == N_MEMBER) {         /* v.f = t */
                char variable[MAX_NAME + 1];
                const char *field;
                Ty t = memberParts(target, variable, &field, &s);
                value = genExpr(n->children[1]);
                emit(".=", "", field, value.text, variable, t);
            } else {
                fatal("ASSIGN node near source line %d has no variable to assign", n->line);
            }
            break;
        }

        case N_WHILE:
            expectChildren(n, 1, n->childCount);
            newLabel(label1);
            newLabel(label2);
            emitLabel(label1);
            genCondition(n->children[0], label2);
            exitLabels = grow(exitLabels, exitDepth, &exitCapacity, sizeof exitLabels[0]);
            snprintf(exitLabels[exitDepth++], sizeof exitLabels[0], "%s", label2);
            genItems(n, 1, 0);
            exitDepth--;
            emit("goto", "", "", "", label1, NO_TYPE);
            emitLabel(label2);
            break;

        case N_IF:
            expectChildren(n, 1, n->childCount);
            newLabel(label1);                  /* where the false case starts */
            if (n->elseBody != NULL) {
                newLabel(label2);              /* the end of the whole agar */
            }
            genCondition(n->children[0], label1);
            genItems(n, 1, 0);
            if (n->elseBody != NULL) {
                emit("goto", "", "", "", label2, NO_TYPE);
                emitLabel(label1);
                genItems(n->elseBody, 0, 0);
                emitLabel(label2);
            } else {
                emitLabel(label1);
            }
            break;

        case N_BREAK:
            expectChildren(n, 0, 0);
            if (exitDepth == 0) {
                mismatch("'nikal' near source line %d is outside a loop", n->line);
            }
            emit("goto", "", "", "", exitLabels[exitDepth - 1], NO_TYPE);
            break;

        case N_PRINT:
            expectChildren(n, 1, 1);
            value = genExpr(n->children[0]);
            emit("print", "", value.text, "", "", value.type);
            break;

        case N_READ: {
            const ASTNode *target;
            expectChildren(n, 1, 1);
            target = n->children[0];
            if (target->kind == N_IDENT) {                 /* read x */
                expectChildren(target, 0, 0);
                checkName(target->value, target);
                s = lookupVariable(target->value, n->line);
                if (s->kind != K_VARIABLE && s->kind != K_PARAM) {
                    mismatch("'%s' near source line %d is not a scalar variable", s->name, n->line);
                }
                emit("read", "", s->name, "", "", symbolType(s));
            } else if (target->kind == N_INDEX) {          /* read t ; a[i] = t */
                Operand index;
                char t[16];
                s = arraySymbol(target);
                index = genExpr(target->children[0]);
                newTemp(symbolType(s), t);
                emit("read", "", t, "", "", symbolType(s));
                emit("[]=", "", index.text, t, s->name, symbolType(s));
            } else if (target->kind == N_MEMBER) {         /* read t ; v.f = t */
                char variable[MAX_NAME + 1], t[16];
                const char *field;
                Ty type = memberParts(target, variable, &field, &s);
                newTemp(type, t);
                emit("read", "", t, "", "", type);
                emit(".=", "", field, t, variable, type);
            } else {
                fatal("READ node near source line %d has no variable to read", n->line);
            }
            break;
        }

        case N_RETURN:
            expectChildren(n, 0, 1);
            if (currentFunc == NULL) {
                mismatch("'wapas' near source line %d is outside a function", n->line);
            }
            if (n->childCount == 1) {
                value = genExpr(n->children[0]);
                emit("return", "", value.text, "", "", value.type);
            } else {
                emit("return", "", "", "", "", NO_TYPE);
            }
            break;

        case N_CALL:
            genCall(n, 0);
            break;

        default:
            fatal("%s node near source line %d is not allowed here",
                  KIND_NAMES[n->kind], n->line);
    }
}

/* Only a scalar declaration with an initialiser produces code: x = value.
 * The initial value is computed before the new name becomes visible. */
static void genDeclaration(const ASTNode *n) {
    char words[3][128];
    int count = splitWords(n->value, words, 3);
    char *bracket;

    if (count == 3 && strcmp(words[0], "struct") == 0) {
        expectChildren(n, 0, 0);
        checkName(words[2], n);
        if (currentFunc != NULL) declareLocal(words[2], n->line);
        return;
    }
    if (count != 2 || scalarFromName(words[0]) < 0) {
        fatal("DECL node near source line %d has the bad value '%.60s'", n->line, n->value);
    }
    bracket = strchr(words[1], '[');
    if (bracket != NULL) {
        expectChildren(n, 0, 0);
        *bracket = '\0';
        checkName(words[1], n);
        if (currentFunc != NULL) declareLocal(words[1], n->line);
        return;
    }

    expectChildren(n, 0, 1);
    checkName(words[1], n);
    if (n->childCount == 1) {
        Operand value = genExpr(n->children[0]);
        Symbol *s;
        if (currentFunc != NULL) declareLocal(words[1], n->line);
        s = lookupVariable(words[1], n->line);
        emit("=", "", value.text, "", s->name, symbolType(s));
    } else if (currentFunc != NULL) {
        declareLocal(words[1], n->line);
    }
}

/* True if every path through the statements from start ends in 'wapas'. */
static int alwaysReturns(const ASTNode *parent, int start) {
    int i;
    for (i = start; i < parent->childCount; i++) {
        const ASTNode *c = parent->children[i];
        if (c->kind == N_RETURN) {
            return 1;
        }
        if (c->kind == N_IF && c->elseBody != NULL &&
            alwaysReturns(c, 1) && alwaysReturns(c->elseBody, 0)) {
            return 1;
        }
    }
    return 0;
}

/* name: ... body ... [return]. A body that can reach its end gets an
 * implicit return, as a khali function does in section 3.7. */
static void genFunction(const ASTNode *n) {
    char words[3][128];
    int firstBody = 0;

    if (splitWords(n->value, words, 3) != 2) {
        fatal("FUNC node near source line %d has the bad value '%.60s'", n->line, n->value);
    }
    checkName(words[1], n);
    currentFunc = findFunction(words[1]);
    if (currentFunc == NULL) {
        mismatch("the function '%s' is not in the function table", words[1]);
    }
    localCount = 0;
    globalUseCount = 0;
    exitDepth = 0;

    emitLabel(currentFunc->name);
    while (firstBody < n->childCount && n->children[firstBody]->kind == N_PARAM) {
        char pw[2][128];
        const ASTNode *p = n->children[firstBody];
        expectChildren(p, 0, 0);
        if (splitWords(p->value, pw, 2) != 2 || scalarFromName(pw[0]) < 0) {
            fatal("PARAM node near source line %d has the bad value '%.60s'", p->line, p->value);
        }
        checkName(pw[1], p);
        declareLocal(pw[1], n->line);
        firstBody++;
    }
    genItems(n, firstBody, 1);
    if (!alwaysReturns(n, firstBody)) {
        emit("return", "", "", "", "", NO_TYPE);
    }
    currentFunc = NULL;
}


/* Functions in source order, then main: with the top-level statements.
 * main: is written only when the program has functions (section 4.4). */
static void genProgram(const ASTNode *root) {
    int i, hasFunctions = 0;

    for (i = 0; i < root->childCount; i++) {
        if (root->children[i]->kind == N_FUNC) {
            genFunction(root->children[i]);
            hasFunctions = 1;
        }
    }
    if (hasFunctions) {
        emitLabel("main");
    }
    for (i = 0; i < root->childCount; i++) {
        const ASTNode *c = root->children[i];
        if (c->kind == N_DECL) {
            genDeclaration(c);
        } else if (c->kind != N_FUNC && c->kind != N_STRUCT) {
            genStatement(c);
        }
    }
}

/* ==================== Phase 4 Part 2: local optimization ==================== */
/* Only int32 arithmetic is folded: no overflow, unsigned conversions,
 * floating-point rounding changes, or division by zero. */
static int intConstant(const char *s, long long *v) {
    char *end;
    const char *p = s;
    if (*p == '-') ++p;
    if (!*p || strspn(p, "0123456789") != strlen(p) || strlen(p) > 10)
        return 0;
    *v = strtoll(s, &end, 10);
    return !*end && *v >= -2147483648LL && *v <= 2147483647LL;
}

static int int32Operand(const char *name) {
    int i, found = 0;
    long long value;
    if (intConstant(name, &value)) return 1;
    for (i = 0; i < tempTotal; ++i)
        if (!strcmp(temps[i].name, name)) return temps[i].type == TY_INT32;
    /* Names may occur in several scopes: require every match to be int32. */
    for (i = 0; i < symbolCount; ++i) {
        Symbol *s = symbolRows[i];
        if (!strcmp(s->name, name)) {
            if (strcmp(s->type, "int32") ||
                (s->kind != K_VARIABLE && s->kind != K_PARAM)) return 0;
            found = 1;
        }
    }
    return found;
}

static void makeCopy(Quad *q, const char *value) {
    char saved[80];
    snprintf(saved, sizeof saved, "%s", value);
    strcpy(q->op, "=");
    strcpy(q->arg1, saved);
    q->arg2[0] = '\0';
}

static void simplifyArithmetic(Quad *q) {
    long long a, b, r;
    int ca, cb;
    char value[80];
    char op = q->op[0];
    if (strcmp(q->type, "int32") || strlen(q->op) != 1 ||
        !strchr("+-*/%", op) || !int32Operand(q->arg1) ||
        !int32Operand(q->arg2)) return;
    ca = intConstant(q->arg1, &a);
    cb = intConstant(q->arg2, &b);
    if (ca && cb) {
        if ((op == '/' || op == '%') &&
            (b == 0 || (a == -2147483648LL && b == -1))) return;
        switch (op) {
            case '+': r = a + b; break;
            case '-': r = a - b; break;
            case '*': r = a * b; break;
            case '/': r = a / b; break;
            default: r = a % b; break;
        }
        if (r < -2147483648LL || r > 2147483647LL) return;
        snprintf(value, sizeof value, "%lld", r);
        makeCopy(q, value);
    } else if (cb && ((b == 0 && (op == '+' || op == '-')) ||
                      (b == 1 && (op == '*' || op == '/')))) {
        makeCopy(q, q->arg1);
    } else if (ca && ((a == 0 && op == '+') || (a == 1 && op == '*'))) {
        makeCopy(q, q->arg2);
    }
}

static void optimizeQuads(void) {
    int i, out = 0;
    for (i = 0; i < quads.count; ++i) simplifyArithmetic(&quads.code[i]);
    for (i = 0; i < quads.count; ++i) {
        Quad *q = &quads.code[i];
        if (!strcmp(q->op, "=") && !strcmp(q->arg1, q->result)) continue;
        if (!strcmp(q->op, "goto") && i + 1 < quads.count &&
            !strcmp(quads.code[i+1].op, "label") &&
            !strcmp(q->result, quads.code[i+1].result)) continue;
        quads.code[out++] = *q;
    }
    quads.count = out;
}

/* Phase 5: conservative local data-flow and control-flow optimization. */
static int tempIndex(const char *s) {
    int i;
    for (i=0;i<tempTotal;i++) if (!strcmp(temps[i].name,s)) return i;
    return -1;
}
static int arithmetic(const Quad *q) {
    return strlen(q->op)==1 && strchr("+-*/%",q->op[0]) != NULL;
}
static int barrier(const Quad *q) {
    return !strcmp(q->op,"label") || !strcmp(q->op,"goto") ||
        !strcmp(q->op,"ifFalse") || !strcmp(q->op,"return") ||
        !strcmp(q->op,"call") || !strcmp(q->op,"read") ||
        !strcmp(q->op,"[]=") || !strcmp(q->op,".=") ||
        (q->result[0] && tempIndex(q->result)<0);
}
static void propagate(char *s, char (*known)[80]) {
    int t=tempIndex(s);
    if(t>=0 && known[t][0]) strcpy(s,known[t]);
}
static void localPass(void) {
    int i,j,t; long long v;
    char (*known)[80]=calloc((size_t)(tempTotal+1),80);
    if(!known) { fprintf(stderr,"optimizer: out of memory\n"); exit(2); }
    int start=0;
    for(i=0;i<quads.count;i++) {
        Quad *q=&quads.code[i];
        if(!strcmp(q->op,"label")) { memset(known,0,(size_t)(tempTotal+1)*80); start=i+1; }
        if((arithmetic(q) || !strcmp(q->op,"=")) && !strcmp(q->type,"int32")) {
            propagate(q->arg1,known); if(arithmetic(q)) propagate(q->arg2,known);
            simplifyArithmetic(q);
        }
        if(!strcmp(q->op,"ifFalse") && int32Operand(q->arg1) && int32Operand(q->arg2)) { propagate(q->arg1,known); propagate(q->arg2,known); }
        t=tempIndex(q->result);
        if(arithmetic(q) && t>=0 && !strcmp(q->type,"int32") && int32Operand(q->arg1) && int32Operand(q->arg2)) {
            for(j=start;j<i;j++) {
                Quad *p=&quads.code[j];
                if(arithmetic(p) && !strcmp(p->type,q->type) && !strcmp(p->op,q->op) &&
                    !strcmp(p->arg1,q->arg1) && !strcmp(p->arg2,q->arg2) && tempIndex(p->result)>=0) {
                    makeCopy(q,p->result); break;
                }
            }
        }
        if(t>=0) {
            known[t][0]=0;
            if(!strcmp(q->op,"=") && !strcmp(q->type,"int32") &&
               (intConstant(q->arg1,&v) || (tempIndex(q->arg1)>=0 && int32Operand(q->arg1))))
                strcpy(known[t],q->arg1);
        }
        if(barrier(q)) { memset(known,0,(size_t)(tempTotal+1)*80); start=i+1; }
    }
    free(known);
}
#if OPT_LEVEL == 2
static void controlPass(void) {
    int i,out=0,dead=0; long long a,b;
    for(i=0;i<quads.count;i++) {
        Quad *q=&quads.code[i];
        if(!strcmp(q->op,"label")) dead=0;
        if(dead) continue;
        if(!strcmp(q->op,"ifFalse") && intConstant(q->arg1,&a) && intConstant(q->arg2,&b)) {
            int truth;
            if(!strcmp(q->relop,"==")) truth=a==b;
            else if(!strcmp(q->relop,"!=")) truth=a!=b;
            else if(!strcmp(q->relop,"<")) truth=a<b;
            else if(!strcmp(q->relop,">")) truth=a>b;
            else if(!strcmp(q->relop,"<=")) truth=a<=b;
            else if(!strcmp(q->relop,">=")) truth=a>=b;
            else { quads.code[out++]=*q; continue; }
            if(truth) continue;
            strcpy(q->op,"goto"); q->arg1[0]=q->arg2[0]=q->relop[0]=0;
        }
        quads.code[out++]=*q;
        if(!strcmp(q->op,"goto") || !strcmp(q->op,"return")) dead=1;
    }
    quads.count=out;
}
static void deadCopies(void) {
    int i,j,out=0; long long v;
    for(i=0;i<quads.count;i++) {
        Quad *q=&quads.code[i];
        if(!strcmp(q->op,"=") && tempIndex(q->result)>=0 && !strcmp(q->type,"int32") && (intConstant(q->arg1,&v) || tempIndex(q->arg1)>=0)) {
            for(j=0;j<quads.count;j++) {
                Quad *p=&quads.code[j];
                if(i!=j && (!strcmp(p->arg1,q->result) || !strcmp(p->arg2,q->result) || !strcmp(p->result,q->result))) break;
            }
            if(j==quads.count) { q->op[0]=0; continue; }
        }
    }
    for(i=0;i<quads.count;i++) if(quads.code[i].op[0]) quads.code[out++]=quads.code[i];
    quads.count=out;
}
#endif
static void phase5Optimize(void) {
    optimizeQuads();
#if OPT_LEVEL == 2
    for(;;) {
        int n=quads.count;
        Quad *old=xmalloc((size_t)(n+1)*sizeof(Quad));
        memcpy(old,quads.code,(size_t)n*sizeof(Quad));
        localPass(); controlPass(); optimizeQuads(); deadCopies();
        int stable=n==quads.count && !memcmp(old,quads.code,(size_t)n*sizeof(Quad));
        free(old); if(stable) break;
    }
#else
    localPass(); optimizeQuads();
#endif
}

/* ==================== Writing prog.tac (section 4.4) ==================== */

static void writeQuad(FILE *out, const Quad *q) {
    const char *op = q->op;

    if (strcmp(op, "label") == 0) {
        fprintf(out, "%s:", q->result);
    } else if (strcmp(op, "goto") == 0) {
        fprintf(out, "goto %s", q->result);
    } else if (strcmp(op, "ifFalse") == 0) {
        fprintf(out, "ifFalse %s %s %s goto %s", q->arg1, q->relop, q->arg2, q->result);
    } else if (strcmp(op, "=") == 0) {
        fprintf(out, "%s = %s", q->result, q->arg1);
    } else if (strcmp(op, "=[]") == 0) {
        fprintf(out, "%s = %s[%s]", q->result, q->arg1, q->arg2);
    } else if (strcmp(op, "[]=") == 0) {
        fprintf(out, "%s[%s] = %s", q->result, q->arg1, q->arg2);
    } else if (strcmp(op, ".") == 0) {
        fprintf(out, "%s = %s.%s", q->result, q->arg1, q->arg2);
    } else if (strcmp(op, ".=") == 0) {
        fprintf(out, "%s.%s = %s", q->result, q->arg1, q->arg2);
    } else if (strcmp(op, "print") == 0 || strcmp(op, "read") == 0 ||
               strcmp(op, "param") == 0) {
        fprintf(out, "%s %s", op, q->arg1);
    } else if (strcmp(op, "return") == 0) {
        fprintf(out, q->arg1[0] ? "return %s" : "return", q->arg1);
    } else if (strcmp(op, "call") == 0) {
        if (q->result[0] != '\0') {
            fprintf(out, "%s = call %s, %s", q->result, q->arg1, q->arg2);
        } else {
            fprintf(out, "call %s, %s", q->arg1, q->arg2);
        }
    } else {
        fprintf(out, "%s = %s %s %s", q->result, q->arg1, op, q->arg2);
    }
    fputc('\n', out);
}

static void writeTac(FILE *out) {
    char index[24];
    int i, width = 4, nameWidth = 4;

    width = (int)snprintf(index, sizeof index, "%d:", quads.count > 0 ? quads.count - 1 : 0) + 1;
    if (width < 4) width = 4;
    for (i = 0; i < quads.count; i++) {
        snprintf(index, sizeof index, "%d:", i);
        fprintf(out, "%-*s", width, index);
        writeQuad(out, &quads.code[i]);
    }
    fprintf(out, "--\nTEMPS\n");
    for (i = 0; i < tempTotal; i++) {
        int len = (int)strlen(temps[i].name) + 2;
        if (len > nameWidth) nameWidth = len;
    }
    for (i = 0; i < tempTotal; i++) {
        fprintf(out, "%-*s%s\n", nameWidth, temps[i].name, TY_NAMES[temps[i].type]);
    }
}

/* ==================== Program entry ==================== */

/* Returns a new string: path with its extension replaced by ext. */
static char *withExtension(const char *path, const char *ext) {
    const char *slash = strrchr(path, '/');
    const char *backslash = strrchr(path, '\\');
    const char *base = path;
    const char *dot;
    size_t stem;
    char *result;

    if (slash != NULL && slash + 1 > base) base = slash + 1;
    if (backslash != NULL && backslash + 1 > base) base = backslash + 1;

    dot = strrchr(base, '.');
    stem = dot != NULL ? (size_t)(dot - path) : strlen(path);

    result = xmalloc(stem + strlen(ext) + 1);
    memcpy(result, path, stem);
    strcpy(result + stem, ext);
    return result;
}

static void freeAll(void) {
    int i;
    for (i = 0; i < symbolCount; i++) free(symbolRows[i]);
    for (i = 0; i < funcCount; i++)   free(funcRows[i]);
    for (i = 0; i < structCount; i++) free(structRows[i]);
    free(symbolRows);
    free(funcRows);
    free(structRows);
    free(quads.code);
    free(temps);
    free(exitLabels);
    free(localNames);
    free(globalUses);
    free(argStack);
    free(errorList);
    astFreeAll();
}

int main(int argc, char **argv) {
    char *symPath, *tacPath;
    ASTNode *root;
    FILE *out;
    int i, semanticErrors, failed;

    if (argc != 2) {
        fprintf(stderr, "Usage: optimizer2 prog.ast   (also reads prog.sym)\n");
        return 2;
    }
    symPath = withExtension(argv[1], ".sym");
    tacPath = withExtension(argv[1], ".opt2.tac");
    if (strcmp(tacPath, argv[1]) == 0 || strcmp(symPath, argv[1]) == 0) {
        fprintf(stderr, "icg: the input must be a .ast file, not '%s'\n", argv[1]);
        return 2;
    }
    remove(tacPath);   /* never leave an out-of-date file behind */

    semanticErrors = readSymbols(symPath);
    if (semanticErrors > 0) {
        fprintf(stderr, "icg: '%s' reports %d semantic error%s; fix %s before generating code\n",
                symPath, semanticErrors, semanticErrors == 1 ? "" : "s",
                semanticErrors == 1 ? "it" : "them");
        freeAll();
        free(symPath);
        free(tacPath);
        return 1;
    }
    inputPath = argv[1];
    root = readTree(argv[1]);

    if (findFunction("main") != NULL) {
        icgError(findFunction("main")->declLine,
                 "a function cannot be named 'main', because 'main:' marks the main program");
    }
    if (findFunction("global") != NULL) {
        icgError(findFunction("global")->declLine,
                 "a function cannot be named 'global', because .sym uses 'global' as a scope name");
    }
    if (errorTotal == 0) {
        genProgram(root);
    }

    if (errorTotal > 0) {
        for (i = 0; i < errorTotal; i++) {
            fprintf(stderr, "[%s] line %d: %s\n", errorList[i].phase, errorList[i].line, errorList[i].msg);
        }
        fprintf(stderr, "%d error%s found.\n", errorTotal, errorTotal == 1 ? "" : "s");
        freeAll();
        free(symPath);
        free(tacPath);
        return 1;
    }

    {
        int before = quads.count;
        phase5Optimize();
        printf("Optimization: %d -> %d instructions\n", before, quads.count);
    }
    out = fopen(tacPath, "w");
    failed = out == NULL;
    if (!failed) {
        writeTac(out);
        failed = ferror(out) != 0;
        failed |= fclose(out) != 0;
    }
    if (failed) {
        fprintf(stderr, "icg: cannot write '%s'\n", tacPath);
        remove(tacPath);
    } else {
        printf("ICG: %d instructions, %d temporaries -> %s\n", quads.count, tempTotal, tacPath);
    }
    freeAll();
    free(symPath);
    free(tacPath);
    return failed ? 2 : 0;
}

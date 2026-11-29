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

# Citu Compiler

CS426 Compiler Construction. Student ID: Bscs23168. Name: Mihab Khan.

This repository contains the lexer, parser, semantic analyzer, intermediate code generator and slightly optimized intermediate code generator. The language and file formats are specified in [doc/Citu_Compiler_Documentation.md](doc/Citu_Compiler_Documentation.md).

## Compiler Phases

- Phase 1: Lexical Analysis
- Phase 2: Syntax Analysis
- Phase 3: Semantic Analysis
- Phase 4 (Part 1): Code Gen 1 — Intermediate Code Generation
- Phase 4 (Part 2): Code Gen 2 — Slightly Optimized Intermediate Code Generation

## Build

```sh
gcc -std=c99 -Wall -o lexer src/lexer.c
gcc -std=c99 -Wall -o parser src/parser.c
gcc -std=c99 -Wall -o semantic src/semantic.c
gcc -std=c99 -Wall -o icg src/icg.c
gcc -std=c99 -Wall -o icg_opt src/icg_opt.c
```

## Run

```sh
./lexer prog.citu     # reads prog.citu, writes prog.tok
./parser prog.tok     # reads prog.tok, writes prog.ast
./semantic prog.ast   # reads prog.ast, writes prog.sym
./icg prog.ast        # reads prog.ast and prog.sym, writes prog.tac
./icg_opt prog.ast    # reads prog.ast and prog.sym, writes prog.opt.tac
```

## Code Gen 1 — Intermediate Code Generation

The intermediate code generator converts the abstract syntax tree into three-address code (TAC) using quadruples, temporary variables and labels.

It supports arithmetic expressions, assignments, conditional statements, loops, functions, arrays, structures and input/output operations.

Output file: `prog.tac`

## Code Gen 2 — Slightly Optimized

The optimized intermediate code generator extends Code Gen 1 by applying a lightweight optimization pass to the generated quadruples before writing the final three-address code.

The implemented optimization techniques include:

- **Constant folding:** Evaluates constant arithmetic expressions during compilation.
- **Algebraic simplification:** Simplifies arithmetic expressions involving identity elements.
- **Redundant assignment elimination:** Removes unnecessary self-assignments.
- **Redundant jump elimination:** Removes unconditional jumps targeting the immediately following label.

Arithmetic optimizations are restricted to supported int32 operands. Operations involving integer overflow or division by zero are not folded.

The optimized generator also reports the instruction counts before and after optimization.

The original intermediate code generator remains unchanged, allowing comparison between unoptimized and optimized three-address code.

Output file: `prog.opt.tac`

### Optimization Examples

| Unoptimized TAC | Optimized TAC |
|---|---|
| `t1 = 5 + 3` | `t1 = 8` |
| `t2 = 4 * 2` | `t2 = 8` |
| `t3 = a + 0` | `t3 = a` |
| `t4 = a - 0` | `t4 = a` |
| `t5 = a * 1` | `t5 = a` |
| `t6 = a / 1` | `t6 = a` |
| `t7 = 0 + a` | `t7 = a` |
| `t8 = 1 * a` | `t8 = a` |
| `a = a` | Removed |

## Generated Files

| File | Description |
|---|---|
| `prog.citu` | Citu source program |
| `prog.tok` | Token stream |
| `prog.ast` | Abstract syntax tree |
| `prog.sym` | Symbol table and semantic diagnostics |
| `prog.tac` | Unoptimized three-address code |
| `prog.opt.tac` | Optimized three-address code |

## Error Handling

Lexical and syntax errors are printed with their line and column numbers. Semantic errors and warnings are printed with their line numbers, and are also listed at the end of `prog.sym`.

Both intermediate code generators only run when `prog.sym` reports no semantic errors.

# Citu Compiler

CS426 Compiler Construction. Student ID: Bscs23168. Name: Mihab Khan.

This repository contains the lexer, parser, semantic analyzer, intermediate
code generator and slightly optimized intermediate code generator.

The language and file formats are specified in
[docs/Citu_Compiler_Documentation.md](docs/Citu_Compiler_Documentation.md).

## Compiler Phases

- Phase 1: Lexical Analysis
- Phase 2: Syntax Analysis
- Phase 3: Semantic Analysis
- Phase 4 (Part 1): Code Gen 1 — Intermediate Code Generation
- Phase 4 (Part 2): Code Gen 2 — Slightly Optimized Code Generation

## Repository Structure

```text
citu-compiler/
├── docs/
│   ├── Citu_Compiler_Documentation.md
│   ├── Lexer.c
│   ├── Parser.c
│   ├── semantic.c
│   ├── icg.c
│   └── icg_opt.c
└── README.md
```

## Build

```sh
gcc -std=c99 -Wall -o lexer docs/Lexer.c
gcc -std=c99 -Wall -o parser docs/Parser.c
gcc -std=c99 -Wall -o semantic docs/semantic.c
gcc -std=c99 -Wall -o icg docs/icg.c
gcc -std=c99 -Wall -o icg_opt docs/icg_opt.c
```

## Run

```sh
./lexer prog.citu     # reads prog.citu, writes prog.tok
./parser prog.tok     # reads prog.tok, writes prog.ast
./semantic prog.ast   # reads prog.ast, writes prog.sym
./icg prog.ast        # reads prog.ast and prog.sym, writes prog.tac
./icg_opt prog.ast    # reads prog.ast and prog.sym, writes prog.opt.tac
```

## Compiler Pipeline

```text
Citu Source Code (.citu)
          |
          v
    Lexical Analyzer
          |
       prog.tok
          |
          v
    Syntax Analyzer
          |
       prog.ast
          |
          v
    Semantic Analyzer
          |
       prog.sym
          |
          v
    Intermediate Code Generation
          |
          +-----------------------+
          |                       |
          v                       v
      Code Gen 1              Code Gen 2
          |                       |
          |                Optimization Pass
          |                       |
          v                       v
      prog.tac              prog.opt.tac
```

## Phase 4 (Part 1): Code Gen 1

Source file: [docs/icg.c](docs/icg.c)

The intermediate code generator converts the abstract syntax tree into
three-address code (TAC) using quadruples, temporary variables and labels.

Supported features include:

- Arithmetic expressions
- Variable declarations and initialisation
- Assignment statements
- Conditional statements
- While loops and break statements
- Function definitions and function calls
- Arrays and structures
- Input and output operations
- Return statements
- Temporary variable and label generation

The generator reads `prog.ast` and `prog.sym` and produces `prog.tac`.

## Phase 4 (Part 2): Code Gen 2 (Slightly Optimized)

Source file: [docs/icg_opt.c](docs/icg_opt.c)

The optimized intermediate code generator extends Code Gen 1 by applying
a lightweight optimization pass to the generated quadruples before
writing the optimized three-address code.

The original intermediate code generator remains unchanged, allowing
comparison between unoptimized and optimized code.

### Optimization Techniques

#### 1. Constant Folding

Evaluates constant arithmetic expressions during compilation instead
of performing unnecessary calculations during execution.

```text
Before: t1 = 5 + 3
After:  t1 = 8
```

#### 2. Algebraic Simplification

Simplifies arithmetic expressions involving identity elements.

```text
Before: t1 = a + 0
After:  t1 = a

Before: t2 = a - 0
After:  t2 = a

Before: t3 = a * 1
After:  t3 = a

Before: t4 = a / 1
After:  t4 = a

Before: t5 = 0 + a
After:  t5 = a

Before: t6 = 1 * a
After:  t6 = a
```

#### 3. Redundant Assignment Elimination

Removes unnecessary self-assignment instructions.

```text
Before:
a = a
b = 10

After:
b = 10
```

#### 4. Redundant Jump Elimination

Removes unconditional jumps when the target label immediately follows
the jump instruction.

```text
Before:
goto L1
L1:
print a

After:
L1:
print a
```

### Optimization Functions

| Function | Description |
|---|---|
| `intConstant()` | Recognizes valid integer constants |
| `int32Operand()` | Checks operand types before arithmetic optimization |
| `makeCopy()` | Converts arithmetic quadruples into simple assignments |
| `simplifyArithmetic()` | Performs constant folding and algebraic simplification |
| `optimizeQuads()` | Applies the optimization pass to generated quadruples |

### Optimization Safety

- Arithmetic optimizations are restricted to supported int32 operands.
- Constant expressions that cause integer overflow are not folded.
- Division-by-zero and modulo-by-zero expressions are not folded.
- Floating-point arithmetic is not simplified by the integer optimization rules.
- Function calls, input/output operations, array operations and structure
  member operations are preserved by the optimization pass.
- The original unoptimized TAC file is preserved.

The optimized generator reports the instruction counts before and
after optimization.

The generator reads `prog.ast` and `prog.sym` and produces `prog.opt.tac`.

## Generated Files

| File | Description |
|---|---|
| `prog.citu` | Citu source program |
| `prog.tok` | Token stream generated by the lexer |
| `prog.ast` | Abstract syntax tree generated by the parser |
| `prog.sym` | Symbol table and semantic diagnostics |
| `prog.tac` | Unoptimized three-address code generated by Code Gen 1 |
| `prog.opt.tac` | Optimized three-address code generated by Code Gen 2 |

## Error Handling

Lexical and syntax errors are printed with their line and column numbers.
Semantic errors and warnings are printed with their line numbers, and are
also listed at the end of `prog.sym`.

Both intermediate code generators only run when `prog.sym` reports
no semantic errors.

## Documentation

The complete project documentation, including example programs, language
grammar, semantic rules, data structures, intermediate file formats and
code optimization techniques, is available in:

[docs/Citu_Compiler_Documentation.md](docs/Citu_Compiler_Documentation.md)

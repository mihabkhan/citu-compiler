# Citu Compiler

CS426 Compiler Construction. Student ID: Bscs23168. Name: Mihab Khan.

This repository contains the lexer, parser, semantic analyzer, intermediate
code generator, slightly optimized intermediate code generator, two
additional intermediate code optimizers, a native AMD64 code generator
(`exegen`) and a custom linker that writes Windows PE32+ executables.

The compiler implements lexical analysis, syntax analysis, semantic analysis,
intermediate code generation, multiple levels of code optimization and native
executable generation for the Citu programming language.

## Compiler Phases

- Phase 1: Lexical Analysis
- Phase 2: Syntax Analysis
- Phase 3: Semantic Analysis
- Phase 4 (Part 1): Code Gen 1 — Intermediate Code Generation
- Phase 4 (Part 2): Code Gen 2 — Slightly Optimized Code Generation
- Phase 5 (Part 1): Optimizer 1 — Local Data-Flow Optimization
- Phase 5 (Part 2): Optimizer 2 — Control-Flow and Dead Temporary Optimization
- Phase 6: Native executable generation and custom linker (integer/character backend)

## Repository Structure

```text
citu-compiler/
├── docs/
│   ├── Citu_Compiler_Documentation.md
│   ├── Lexer.c
│   ├── Parser.c
│   ├── semantic.c
│   ├── icg.c
│   ├── icg_opt.c
│   ├── optimizer1.c
│   ├── optimizer2.c
│   ├── exegen.c
│   └── linker.c
├── samples/ (three sample Citu programs with expected outputs)
├── tests/ (programs, expected outputs, harness and runner)
├── TEST_RESULTS.txt
└── WINDOWS_TEST_RESULTS.txt
└── README.md
```

## Build

```sh
gcc -std=c99 -Wall -o lexer docs/Lexer.c
gcc -std=c99 -Wall -o parser docs/Parser.c
gcc -std=c99 -Wall -o semantic docs/semantic.c
gcc -std=c99 -Wall -o icg docs/icg.c
gcc -std=c99 -Wall -o icg_opt docs/icg_opt.c
gcc -std=c99 -Wall -Wextra -o optimizer1 docs/optimizer1.c
gcc -std=c99 -Wall -Wextra -o optimizer2 docs/optimizer2.c
gcc -std=c99 -Wall -Wextra -o exegen docs/exegen.c      # needs docs/optimizer2.c
gcc -std=c99 -Wall -Wextra -o linker docs/linker.c
```

On Windows (GCC/MinGW) use the same commands with `.exe` output names.
`exegen.c` includes `optimizer2.c`, so both files must be in `docs/`.

## Run

```sh
./lexer prog.citu       # reads prog.citu, writes prog.tok
./parser prog.tok       # reads prog.tok, writes prog.ast
./semantic prog.ast     # reads prog.ast, writes prog.sym
./icg prog.ast          # reads prog.ast and prog.sym, writes prog.tac
./icg_opt prog.ast      # reads prog.ast and prog.sym, writes prog.opt.tac
./optimizer1 prog.ast   # reads prog.ast and prog.sym, writes prog.opt1.tac
./optimizer2 prog.ast   # reads prog.ast and prog.sym, writes prog.opt2.tac
./exegen prog.ast       # reads prog.ast and prog.sym, writes prog.cobj
./linker prog.cobj      # reads prog.cobj, writes prog.exe (run on Windows)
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
   AST + Symbol Table
          |
          +----------------+----------------+----------------+
          |                |                |                |
          v                v                v                v
      Code Gen 1       Code Gen 2       Optimizer 1      Optimizer 2
          |                |                |                |
          |           Basic             Local            Local and
          |           Optimization      Optimization     Control-Flow
          |                |                |             Optimization
          |                |                |                |
          v                v                v                v
      prog.tac        prog.opt.tac     prog.opt1.tac    prog.opt2.tac
```

Phase 6 is a separate branch that starts from the same AST and symbol table:

```text
 prog.ast + prog.sym
          |
          v
   exegen (typed quadruples -> Phase 5 optimization -> AMD64 code)
          |
       prog.cobj   (custom relocatable object)
          |
          v
   linker (resolve symbols, apply relocations, write PE32+)
          |
       prog.exe    (Windows AMD64 console executable)
```

All four intermediate code generators read the abstract syntax tree and
symbol table independently. Each generator produces a separate TAC file,
allowing comparison between different optimization levels.

## Phase 1: Lexical Analysis

Source file: [Lexer.c](Lexer.c)

The lexical analyzer reads the Citu source program and converts it into
a stream of tokens.

The lexer recognizes:

- Reserved keywords
- Data type keywords
- Identifiers
- Integer literals
- Real literals
- Character literals
- Arithmetic operators
- Relational operators
- Punctuation symbols
- End-of-file tokens

Supported data types include:

- `int16`
- `int32`
- `uint16`
- `uint32`
- `real`
- `char`

The Citu language uses Roman Urdu keywords, including:

| Keyword | Purpose |
|---|---|
| `jabtak` | While loop |
| `agar` | Conditional statement |
| `warna` | Else statement |
| `shro` | Beginning of a block |
| `khatam` | End of a block |
| `nikal` | Break statement |
| `medalo` | Assignment or initialization |
| `likho` | Output operation |
| `parho` | Input operation |
| `kaam` | Function definition |
| `wapas` | Return statement |
| `khali` | Void return type |
| `dhancha` | Structure definition |

Lexical errors are reported with their corresponding line and column
numbers.

Input file: `prog.citu`

Output file: `prog.tok`

## Phase 2: Syntax Analysis

Source file: [Parser.c](Parser.c)

The syntax analyzer reads the token stream generated by the lexer and
checks whether the program follows the grammar of the Citu language.

The parser constructs an abstract syntax tree representing the structure
of the source program.

Supported syntax includes:

- Variable declarations
- Variable initialization
- Assignment statements
- Arithmetic expressions
- Relational expressions
- Conditional statements
- While loops
- Break statements
- Function definitions
- Function calls
- Return statements
- Arrays
- Structures
- Input and output statements

Syntax errors are reported with their corresponding line and column
numbers.

Input file: `prog.tok`

Output file: `prog.ast`

## Phase 3: Semantic Analysis

Source file: [semantic.c](semantic.c)

The semantic analyzer reads the abstract syntax tree and validates the
meaning of the program according to the semantic rules of the Citu
language.

The semantic analyzer performs:

- Symbol table construction
- Variable declaration checking
- Identifier resolution
- Scope management
- Type checking
- Assignment compatibility checking
- Function declaration and call validation
- Function parameter validation
- Return type checking
- Array validation
- Structure and member validation
- Semantic error and warning reporting

Semantic errors and warnings are printed with their corresponding line
numbers and recorded in the generated symbol table file.

Input file: `prog.ast`

Output file: `prog.sym`

Intermediate code generation proceeds only when the symbol table reports
no semantic errors.

## Phase 4 (Part 1): Code Gen 1

Source file: [icg.c](icg.c)

The intermediate code generator converts the abstract syntax tree into
three-address code (TAC) using quadruples, temporary variables and labels.

A quadruple represents an intermediate instruction using an operator,
operands and a result.

Supported features include:

- Arithmetic expressions
- Variable declarations and initialization
- Assignment statements
- Conditional statements
- While loops and break statements
- Function definitions and function calls
- Arrays and structures
- Input and output operations
- Return statements
- Temporary variable and label generation

### Three-Address Code Example

Source expression:

```text
a medalo b + c * d;
```

Generated intermediate code:

```text
t1 = c * d
t2 = b + t1
a = t2
```

Temporary variables are used to store intermediate results, while labels
are used to represent control-flow targets.

The generator reads `prog.ast` and `prog.sym` and produces `prog.tac`.

## Phase 4 (Part 2): Code Gen 2 (Slightly Optimized)

Source file: [icg_opt.c](icg_opt.c)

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
- Floating-point arithmetic is not simplified by integer optimization rules.
- Function calls, input/output operations, array operations and structure
  member operations are preserved by the optimization pass.
- The original unoptimized TAC file is preserved.

The optimized generator reports the instruction counts before and
after optimization.

The generator reads `prog.ast` and `prog.sym` and produces `prog.opt.tac`.

## Phase 5: Optimizer 1 and Optimizer 2

Phase 5 extends the optimization capabilities introduced in Phase 4.

While Code Gen 2 performs basic instruction-level optimization, Phase 5
introduces local data-flow optimization, common subexpression elimination,
control-flow optimization and dead temporary assignment elimination.

The two optimizers are implemented as separate standalone C99 programs
derived from the existing optimized intermediate code generator.

The previous compiler phases and source files remain unchanged.

### Phase 5 Objectives

- Reduce unnecessary arithmetic calculations.
- Propagate known constant values.
- Eliminate unnecessary temporary copies.
- Avoid repeated evaluation of identical expressions.
- Simplify conditional branches with known constant conditions.
- Remove locally unreachable instructions.
- Eliminate unused temporary assignments.
- Preserve the behavior of the original program.
- Allow comparison between different optimization levels.

### Optimizer Architecture

Both optimizers read the abstract syntax tree and symbol table and
regenerate typed quadruples before applying their optimization passes.

They do not parse or modify the textual TAC files produced by Phase 4.

This approach preserves the type information required for safe
optimization and maintains compatibility with the existing compiler.

```text
Abstract Syntax Tree + Symbol Table
                 |
                 v
       Typed Quadruple Generation
                 |
                 v
         Basic Optimization
                 |
                 v
       Local Data-Flow Optimization
                 |
                 +--------------------------+
                 |                          |
                 v                          v
          Optimizer 1              Additional Control-Flow
                 |                      Optimization
                 |                          |
                 |                          v
                 |                  Dead Temporary
                 |                     Elimination
                 |                          |
                 |                          v
                 |                  Fixed-Point Passes
                 |                          |
                 v                          v
          prog.opt1.tac              prog.opt2.tac
```

## Phase 5 (Part 1): Optimizer 1

Source file: [optimizer1.c](optimizer1.c)

Optimizer 1 extends the basic optimization techniques implemented in
Code Gen 2 by introducing local data-flow optimization.

It includes all Phase 4 optimization techniques and adds:

- Local constant propagation
- Local temporary copy propagation
- Common subexpression elimination

These techniques operate within conservative local regions of the
generated intermediate code.

### 1. Constant Propagation

Constant propagation replaces operands with known constant values
where it is safe to do so.

This allows additional arithmetic expressions to be evaluated during
compilation.

```text
Before:
t1 = 5
t2 = t1 * 4
b = t2

After:
t1 = 5
t2 = 20
b = 20
```

Constant propagation works together with constant folding to simplify
expressions involving multiple intermediate calculations.

The implementation restricts arithmetic constant propagation to
supported int32 values.

### 2. Copy Propagation

Copy propagation replaces references to temporary copies with their
original operands wherever the replacement is safe.

```text
Before:
t4 = t3
t5 = t3 * t4

After:
t4 = t3
t5 = t3 * t3
```

This reduces unnecessary dependencies between temporary variables
and creates opportunities for further optimization.

The implementation performs conservative propagation of temporary
copies rather than unrestricted propagation of mutable user-variable
aliases.

### 3. Common Subexpression Elimination

Common subexpression elimination identifies repeated arithmetic
expressions whose operands have not changed.

Instead of evaluating the same expression multiple times, the optimizer
reuses an existing temporary result.

```text
Before:
t3 = a + 2
t4 = a + 2

After:
t3 = a + 2
t4 = t3
```

This reduces repeated arithmetic calculations and improves the
efficiency of the generated intermediate code.

Common subexpression elimination is restricted to supported identical
int32 arithmetic expressions within safe local regions.

### Local Optimization Boundaries

Optimizer 1 maintains information about known constants, temporary
copies and previously evaluated expressions.

To avoid using outdated information, optimization facts are discarded
at conservative boundaries, including:

- Labels
- Conditional and unconditional branches
- Function calls
- Input operations
- Memory writes
- Assignments to user variables

This prevents local optimization facts from being incorrectly reused
after changes in program state or control flow.

### Optimizer 1 Input and Output

Input files:

- `prog.ast`
- `prog.sym`

Output file:

- `prog.opt1.tac`

The existing TAC instruction format and temporary declaration section
are preserved.

## Phase 5 (Part 2): Optimizer 2

Source file: [optimizer2.c](optimizer2.c)

Optimizer 2 extends Optimizer 1 by introducing additional control-flow
optimization and dead temporary assignment elimination.

It includes all optimization techniques implemented in Code Gen 2 and
Optimizer 1.

Additional techniques include:

- Constant conditional branch simplification
- Unreachable instruction elimination
- Dead temporary assignment elimination
- Fixed-point optimization

### 1. Constant Conditional Branch Simplification

Conditional branch simplification evaluates supported constant
conditions during compilation.

When the result of a condition is known, the conditional branch can
be removed or replaced with an unconditional jump.

Example of a constant false condition:

```text
Before:
ifFalse 2 > 3 goto L1
print 99
L1:

After:
goto L1
print 99
L1:
```

Example of a constant true condition:

```text
Before:
ifFalse 5 > 3 goto L1
print 10
L1:

After:
print 10
L1:
```

This optimization reduces unnecessary runtime condition evaluation
and creates opportunities for unreachable instruction elimination.

The implementation restricts constant branch evaluation to supported
int32 conditions.

### 2. Unreachable Instruction Elimination

Unreachable instruction elimination removes instructions that cannot
be executed following an unconditional jump or return statement,
up to the next label.

```text
Before:
goto L1
print 99
L1:
print 10

After:
goto L1
L1:
print 10
```

The redundant jump elimination pass can then further simplify the code.

```text
After further optimization:
L1:
print 10
```

The optimizer conservatively retains labels and function entry points
to avoid removing valid control-flow targets.

This implementation performs local unreachable instruction elimination
rather than full control-flow graph or interprocedural reachability
analysis.

### 3. Dead Temporary Assignment Elimination

Dead temporary assignment elimination removes unnecessary assignments
to temporary variables whose values are never used.

```text
Before:
t1 = 5
t2 = 20
b = 20

After:
b = 20
```

The assignments to `t1` and `t2` are removed because their values are
not required by subsequent instructions.

The implementation restricts this optimization to unused int32
temporary copies from constants or other temporary variables.

The optimizer does not remove user-variable assignments merely because
their results appear unused.

Potentially trapping arithmetic and operations with side effects are
not removed simply because their results are unused.

### 4. Fixed-Point Optimization

A single optimization pass may create opportunities for additional
optimization.

For example, constant propagation may simplify a conditional branch,
which may expose unreachable instructions. Removing those instructions
may then make additional temporary assignments unnecessary.

Optimizer 2 repeatedly applies its optimization passes until the
generated quadruples stabilize.

```text
Start
  |
  v
Generate Typed Quadruples
  |
  v
Apply Basic Optimization
  |
  v
Apply Local Data-Flow Optimization
  |
  v
Simplify Constant Conditional Branches
  |
  v
Remove Unreachable Instructions
  |
  v
Remove Dead Temporary Assignments
  |
  v
Check Whether Quadruples Changed
  |
  +---- Yes ----> Repeat Optimization Passes
  |
  No
  |
  v
Write Optimized Three-Address Code
  |
  v
End
```

This allows the different optimization techniques to work together
without requiring manual execution of individual passes.

### Optimizer 2 Input and Output

Input files:

- `prog.ast`
- `prog.sym`

Output file:

- `prog.opt2.tac`

The existing TAC instruction format and temporary declaration section
are preserved.

Unused temporary declarations may remain in the TEMPS section even
when their corresponding instructions have been eliminated.

## Optimization Level Comparison

| Optimization Technique | Code Gen 1 | Code Gen 2 | Optimizer 1 | Optimizer 2 |
|---|---|---|---|---|
| Three-address code generation | Yes | Yes | Yes | Yes |
| Constant folding | No | Yes | Yes | Yes |
| Algebraic simplification | No | Yes | Yes | Yes |
| Redundant assignment elimination | No | Yes | Yes | Yes |
| Redundant jump elimination | No | Yes | Yes | Yes |
| Local constant propagation | No | No | Yes | Yes |
| Local temporary copy propagation | No | No | Yes | Yes |
| Common subexpression elimination | No | No | Yes | Yes |
| Constant conditional branch simplification | No | No | No | Yes |
| Unreachable instruction elimination | No | No | No | Yes |
| Dead temporary assignment elimination | No | No | No | Yes |
| Fixed-point optimization | No | No | No | Yes |

## Phase 5 Optimization Safety

Both optimizers use conservative optimization rules to preserve the
behavior of the original intermediate code.

The following safety restrictions are applied:

- Integer arithmetic optimization is restricted to supported int32
  operands.
- Constant expressions that cause integer overflow are not folded.
- Division-by-zero and modulo-by-zero expressions are not folded.
- Floating-point arithmetic is not simplified using integer rules.
- Mutable user-variable aliases are not propagated without appropriate
  safety guarantees.
- Local optimization facts are discarded at conservative control-flow
  and program-state boundaries.
- Function calls and input/output operations are not removed merely
  because their results are unused.
- Array and structure memory operations are handled conservatively.
- User-variable assignments are not removed by dead temporary
  assignment elimination.
- Potentially trapping arithmetic is not removed simply because its
  result is unused.
- Labels and function entry points are preserved.
- The original unoptimized and previously optimized TAC files are
  preserved.
- Both optimizers reject programs whose symbol tables report semantic
  errors.

## Phase 5 and Phase 6 Integration Testing

### Example Citu Program

The following program demonstrates constant folding, constant
propagation, common subexpression elimination, constant branch
simplification and dead temporary assignment elimination.

Save the following program as `prog.citu`:

```text
int32 a medalo 7;
int32 b medalo (2 + 3) * 4;
int32 c medalo (a + 2) * (a + 2);

agar (2 > 3) shro
    likho(99);
khatam

likho(b);
likho(c);
```

### Execute the Compiler

```sh
./lexer prog.citu
./parser prog.tok
./semantic prog.ast
./icg prog.ast
./icg_opt prog.ast
./optimizer1 prog.ast
./optimizer2 prog.ast
```

### Expected Program Output

```text
20
81
```

The conditional statement evaluates to false, so the value `99` should
not be printed.

Phase 5 produces TAC for inspection. Phase 6 independently regenerates optimized typed quadruples and emits a native executable. Run `./exegen prog.ast` and `./linker prog.cobj`, then run `prog.exe` on Windows.

### Observed Instruction Counts

| Compiler Stage | Number of Instructions |
|---|---:|
| Code Gen 2 | 13 |
| Optimizer 1 | 13 |
| Optimizer 2 | 8 |

Optimizer 1 replaces repeated arithmetic calculations with temporary
copies and simplifies chained constant expressions, even when the
total instruction count remains unchanged.

Optimizer 2 additionally removes unreachable instructions and unused
temporary assignments.

### Instruction Reduction

The percentage reduction in intermediate instructions is calculated
using the following formula:

```text
Reduction (%) =
    ((Original Instructions - Optimized Instructions)
     / Original Instructions) * 100
```

For Optimizer 2 compared with Code Gen 2:

```text
Original Instructions  = 13
Optimized Instructions = 8

Reduction = ((13 - 8) / 13) * 100

Reduction = 38.46%
```

Optimizer 2 achieves a 38.46% reduction in intermediate instructions
for this example compared with Code Gen 2.

This percentage represents the result of the example program and is
not a guaranteed reduction for every Citu program.

### Optimizer 2 Generated TAC

```text
0:  a = 7
1:  b = 20
2:  t3 = a + 2
3:  t5 = t3 * t3
4:  c = t5
5:  L1:
6:  print b
7:  print c
--
TEMPS
t1  int32
t2  int32
t3  int32
t4  int32
t5  int32
```

The generated code demonstrates:

- Evaluation of the constant expression during compilation.
- Reuse of the common subexpression `a + 2`.
- Removal of the unreachable output instruction.
- Removal of unnecessary temporary assignments.
- Preservation of the required output instructions.
- Preservation of the existing TAC and TEMPS formats.

### Compilation and Integration Testing

Both optimizers were compiled using GCC with the C99 standard and
the `-Wall` and `-Wextra` warning options.

The example program was processed through the existing compiler
pipeline.

| Test | Result |
|---|---|
| Optimizer 1 compilation | Passed |
| Optimizer 2 compilation | Passed |
| Lexical analysis | Passed |
| Syntax analysis | Passed |
| Semantic analysis | Passed |
| Optimizer 1 TAC generation | Passed |
| Optimizer 2 TAC generation | Passed |

These results represent an integration smoke test and do not constitute
exhaustive semantic equivalence validation for all possible programs.

## Phase 6: Executable Generation and Linker

Source files: [exegen.c](exegen.c) and [linker.c](linker.c)

Phase 6 turns the optimized intermediate code into a runnable Windows
executable in two steps: `exegen` produces a custom object file and
`linker` turns it into a PE32+ `.exe`.

### Architecture

`exegen.c` includes the existing `optimizer2.c` implementation with its
entry point renamed at preprocessing time (`#define main optimizer2_main`).
It reads `.ast` and `.sym`, rejects programs with semantic errors,
regenerates typed quadruples and calls `phase5Optimize()`. It does not
parse `.opt2.tac`. The existing source files remain unchanged.

```text
prog.ast + prog.sym -> typed quadruples -> Phase 5 optimization
                    -> AMD64 emitter -> prog.cobj -> linker -> prog.exe
```

The native emitter uses:

- AMD64 instructions with RIP-relative data references and relative
  calls and jumps.
- Stack slots for local variables and temporaries referenced in the current function or main region (4 bytes per temporary).
- Global objects in `.data` with their symbol-table byte sizes; structure
  member offsets come from the symbol table.
- A private stack-argument convention for Citu functions (up to eight
  parameters, each 4 bytes at `[rsp+32+4*i]` in the caller's outgoing area).
- The Windows x64 calling convention for imported CRT functions
  (`rcx`, `rdx`, 32-byte shadow space, 16-byte stack alignment).

### Quadruple to machine code mapping

| Quadruple | Native code |
|---|---|
| `=` | load source into `eax`, store to destination (width by type) |
| `+ - *` | `add`, `sub`, `imul` on 32-bit registers |
| `/ %` | `cdq; idiv` (signed) or `xor edx,edx; div` (unsigned); `%` takes `edx` |
| `ifFalse a rel b goto L` | `cmp eax,ecx` then the inverse conditional jump (signed or unsigned forms) |
| `goto` | `jmp rel32` |
| `print` | `printf("%d\n" / "%u\n" / "%c\n", value)` via the import table |
| `read` | `scanf("%d" / "%u" / "%hd" / "%hu" / " %c", &variable)` |
| `=[]`, `[]=` | address = base + index * element size, then load/store |
| `.`, `.=` | address = struct base + member offset, then load/store |
| `param`, `call`, `return` | arguments stored to the outgoing area, `call rel32`, result in `eax` |

Every program ends with `exit(0)` through the import table.

### Object format

The custom `.cobj` file starts with a text header:

```text
CITUOBJ1 <code_size> <data_size> <entry_offset>
S <offset> <name>        ; code symbol (function or label)
R <offset> <name>        ; 4-byte relative displacement to patch
END
<raw code bytes><raw data bytes>
```

Relocation names beginning with `#` refer to a data offset (for example
`#12`); names beginning with `@` refer to an import slot (`@printf`,
`@scanf`, `@exit`); any other name refers to a code symbol. All sizes
and offsets are in bytes. This is not a standard COFF object.

### Recorded object and machine code example

For `tests/basic.citu`, the generated object begins:

```text
CITUOBJ1 186 20 0
S 0 main
R 15 #0
R 29 #4
R 38 #0
```

The linked executable disassembles as follows (GNU objdump):

```text
140001000: sub $0x58,%rsp
140001007: mov $0x7,%eax
14000100c: lea 0xfed(%rip),%rdx
140001013: mov %eax,(%rdx)
```

### Linker

`linker.c` reads one `.cobj`, validates the header, sizes and records,
detects duplicate and unresolved symbols, lays out the sections and
applies relative relocations using `target_RVA - (patch_RVA + 4)`.

| Property | Value |
|---|---|
| Format | PE32+ (AMD64), console subsystem |
| Image base | `0x140000000` |
| Section alignment / file alignment | 4096 / 512 bytes |
| `.text` | RVA `0x1000`, readable and executable |
| `.data` | following page, readable and writable |
| `.idata` | import descriptor, lookup table, IAT and names for `msvcrt.dll`: `printf`, `scanf`, `exit` |
| Entry point | `.text` base + entry offset of the generated main program |

The output file is deleted before linking, so a failed link never leaves a
stale `.exe`. No external linker is used.

### Build and run

```powershell
gcc -std=c99 -Wall -Wextra -o exegen.exe docs/exegen.c
gcc -std=c99 -Wall -Wextra -o linker.exe docs/linker.c
.\exegen.exe prog.ast
.\linker.exe prog.cobj
.\prog.exe
```

Run the lexer, parser and semantic analyzer first. The Phase 5 textual TAC
is optional for inspection and is not an input to exegen. Stop after any
nonzero exit status.

### Supported features and limitations

Supported: integer and character scalars, arithmetic, relational
conditions, `agar`/`warna`, `jabtak`, `nikal`, integer/character arrays,
structure members, functions with up to eight parameters, `likho`, `parho`.

Not supported or limited:

- Real values (declarations, temporaries, parameters, return types and structure members) are
  rejected by exegen with an error and no `.cobj` is produced.
- A local variable with the same name as a global is rejected.
- Each frame reserves slots only for temporaries referenced in its own region, plus locals and outgoing call space. Frames above 4096 bytes are rejected.
- No array bounds checking.
- Division or modulo by zero and signed 32-bit division overflow terminate with exit status 3.
- No exception unwind metadata, multi-object linking or ASLR.
- Windows only; the output depends on `msvcrt.dll`.
- This is an educational single-object linker, not a general COFF linker.
  The earlier semantic and optimizer limitations also apply.

### Testing

| Test file | Input | Expected output | Result |
|---|---|---|---|
| `tests/basic.citu` | none | `20`, `81` | Linux harness and native Windows: passed |
| `tests/features.citu` | none | `12`, `A` | Linux harness and native Windows: passed |
| `tests/input.citu` | `7` | `14` | Linux harness and native Windows: passed |
| `tests/unsupported_real.citu` | none | exegen error, no `.cobj` | Rejected as expected |
| `tests/regression.citu` | 19 | 42, 120, 34, -12, 60000, 3, 19 | Linux harness and native Windows: passed |
| `tests/mixed.citu` | none | 1 | Linux harness and native Windows: passed |
| `tests/divzero.citu` | 0 | no output, exit 3 | Linux harness and native Windows: passed |
| `tests/divoverflow.citu` | -1 | no output, exit 3 | Linux harness and native Windows: passed |
| `tests/real_member.citu` | none | rejected | Passed |
| Duplicate/unresolved symbols | synthetic objects | rejected | Passed |
| Native Windows execution | — | — | Passed: 11/11 tests, runner exit 0 |

The positive programs were executed by a Linux harness that loads the
generated machine code using the Microsoft x64 calling convention with
substituted CRT imports. GNU `objdump` recognized the output as PE32+ with
`msvcrt.dll` imports, and the relocation arithmetic was checked against a
disassembly of a hand-built object. These are smoke tests, not a proof of
full language equivalence. The regression program covers a void function named L1, implicit return, recursion, nested calls, eight parameters, narrow integers, break and array input. The existing IR label allocator skips function names. Mixed comparison follows the existing wider-type rule (unsigned wins at equal width). Run `python tests/run_tests.py` from the repository root to reproduce the tests; on Windows it executes the actual PE files, on Linux AMD64 it uses the included harness. See `TEST_RESULTS.txt` and `WINDOWS_TEST_RESULTS.txt` for the recorded runs.

## Sample Citu Programs

Three sample programs in `samples/` demonstrate the language features. Each one
was compiled through the complete pipeline (lexer, parser, semantic analyzer,
all four TAC generators, `exegen` and `linker`) with 0 semantic errors and 0
warnings, and the executable output was checked by hand against the expected
values below.

### Sample 1: Basics and control flow (`samples/sample1_basics.citu`)

Demonstrates `int32`, `int16`, `uint16` and `char` variables, `medalo`
initialization and assignment, arithmetic (`+ - * / %`), relational
operators, `jabtak` loops, `agar`/`warna`, `nikal` (break) and `likho`.

```text
int32 i medalo 1;
int32 sum medalo 0;
int32 evens medalo 0;
uint16 big medalo 60000;
int16 neg medalo -25;
char grade medalo 'A';
jabtak (i < 11) shro
 sum medalo sum + i;
 agar (i % 2 = 0) shro
  evens medalo evens + 1;
 khatam
 i medalo i + 1;
khatam
likho(sum);
likho(evens);
agar (sum > 50) shro
 likho(1);
warna
 likho(0);
khatam
int32 n medalo 0;
jabtak (n < 100) shro
 n medalo n + 7;
 agar (n > 30) shro
  nikal;
 khatam
khatam
likho(n);
likho(big);
likho(neg);
likho(grade);
likho((sum - 5) * 2 + 10 / 3);
```

Expected output: `55`, `5`, `1`, `35`, `60000`, `-25`, `A`, `103`
(sum 1..10 = 55; 5 even numbers; 55 > 50 prints 1; the loop breaks at 35;
then `60000`, `-25`, `A` and `(55-5)*2 + 10/3 = 103`).

### Sample 2: Functions and recursion (`samples/sample2_functions.citu`)

Demonstrates `kaam` functions with return types, a `khali` (void) function,
parameters, `wapas`, recursion (`fact`, `fib`), a loop inside a function
(`gcd`), `agar`/`warna` with returns, and nested calls.

```text
kaam khali banner() shro
 likho(777);
khatam
kaam int32 square(int32 x) shro
 wapas x * x;
khatam
kaam int32 fact(int32 n) shro
 agar (n < 2) shro
  wapas 1;
 khatam
 wapas n * fact(n - 1);
khatam
kaam int32 fib(int32 n) shro
 agar (n < 2) shro
  wapas n;
 khatam
 wapas fib(n - 1) + fib(n - 2);
khatam
kaam int32 gcd(int32 a, int32 b) shro
 int32 t medalo 0;
 jabtak (b > 0) shro
  t medalo a % b;
  a medalo b;
  b medalo t;
 khatam
 wapas a;
khatam
kaam int32 maxof(int32 a, int32 b) shro
 agar (a > b) shro
  wapas a;
 warna
  wapas b;
 khatam
khatam
banner();
likho(square(12));
likho(fact(6));
likho(fib(10));
likho(gcd(84, 36));
likho(maxof(square(3), fact(3)));
```

Expected output: `777`, `144`, `720`, `55`, `12`, `9`
(banner, 12², 6!, fib(10), gcd(84,36), and max(9, 6)).

### Sample 3: Arrays, structures and input (`samples/sample3_arrays_structs_io.citu`)

Demonstrates a `dhancha` structure with `int32` and `char` members, an
`int32` array, `parho` input into array elements, member assignment and
access, and reading an array backwards. Input: `40 90 65 75 80`.

```text
dhancha Student shro
 int32 id;
 int32 marks;
 char grade;
khatam
int32 data[5];
int32 i medalo 0;
int32 total medalo 0;
int32 best medalo 0;
dhancha Student s;
jabtak (i < 5) shro
 parho(data[i]);
 total medalo total + data[i];
 agar (data[i] > best) shro
  best medalo data[i];
 khatam
 i medalo i + 1;
khatam
s.id medalo 101;
s.marks medalo total / 5;
agar (s.marks > 59) shro
 s.grade medalo 'P';
warna
 s.grade medalo 'F';
khatam
likho(total);
likho(best);
likho(s.id);
likho(s.marks);
likho(s.grade);
i medalo 4;
jabtak (i > 0 - 1) shro
 likho(data[i]);
 i medalo i - 1;
khatam
```

Expected output: `350`, `90`, `101`, `70`, `P`, `80`, `75`, `65`, `90`, `40`
(total 350, best 90, id 101, average 70, grade `P`, then the array in
reverse order).

Notes on the language learned from these samples: declarations are not
allowed inside `jabtak` or `agar` blocks, equality is written `=` inside
conditions, and `warna` shares the closing `khatam` of its `agar`.

### Running the samples

```sh
cp samples/sample1_basics.citu prog.citu
./lexer prog.citu && ./parser prog.tok && ./semantic prog.ast
./exegen prog.ast && ./linker prog.cobj && ./prog.exe     # on Windows
```

For sample 3, supply the input from `samples/sample3_arrays_structs_io.in`.

## Generated Files

| File | Description |
|---|---|
| `prog.citu` | Citu source program |
| `prog.tok` | Token stream generated by the lexer |
| `prog.ast` | Abstract syntax tree generated by the parser |
| `prog.sym` | Symbol table and semantic diagnostics |
| `prog.tac` | Unoptimized three-address code generated by Code Gen 1 |
| `prog.opt.tac` | Slightly optimized three-address code generated by Code Gen 2 |
| `prog.opt1.tac` | Locally optimized three-address code generated by Optimizer 1 |
| `prog.opt2.tac` | Further optimized three-address code generated by Optimizer 2 |
| `prog.cobj` | Custom relocatable object (code, data, symbols, relocations) written by exegen |
| `prog.exe` | Windows AMD64 PE32+ console executable written by the linker |

Each optimization level produces a separate output file so that the
generated instructions can be compared without overwriting previous
results.

## Error Handling

Lexical and syntax errors are printed with their corresponding line
and column numbers.

Semantic errors and warnings are printed with their corresponding line
numbers and are also listed at the end of `prog.sym`.

The intermediate code generators and both Phase 5 optimizers only run
when `prog.sym` reports no semantic errors.

Malformed intermediate input files and file access failures are also
handled by the corresponding compiler components.

## Current Limitations

- Native code is generated only for integer and character programs
  (see Phase 6 limitations); `real` programs are rejected by exegen.
- The linker handles one custom `.cobj` object and targets Windows
  AMD64 only; it is not a general COFF linker.
- Arithmetic optimization is conservatively restricted to supported
  int32 operations.
- Optimizer 1 performs local optimization rather than full global
  data-flow analysis.
- Optimizer 2 performs conservative local unreachable instruction
  elimination rather than complete control-flow graph analysis.
- Dead temporary assignment elimination is restricted to supported
  temporary copies rather than general liveness-based dead code
  elimination.
- Unused temporary declarations may remain in the TEMPS section.
- Optimization effectiveness depends on the structure and operations
  of the input program.
- Comprehensive regression and semantic equivalence testing remains
  necessary to validate all supported language constructs.

## Conclusion

The Citu Compiler implements the major front-end, intermediate code
generation, optimization and native back-end phases of a compiler.

Phase 4 introduces three-address code generation and basic optimization
techniques, including constant folding, algebraic simplification,
redundant assignment elimination and redundant jump elimination.

Phase 5 extends these capabilities through two additional optimization
levels.

Optimizer 1 introduces local constant propagation, temporary copy
propagation and common subexpression elimination.

Optimizer 2 further improves the intermediate code through constant
conditional branch simplification, unreachable instruction elimination,
dead temporary assignment elimination and repeated optimization passes.

The separate output files allow direct comparison between unoptimized,
slightly optimized and further optimized intermediate code while
preserving the existing compiler implementation.

Phase 6 completes the pipeline by translating the optimized typed
quadruples into AMD64 machine code and linking it into a Windows PE32+
executable without any external assembler or linker. The native backend
supports integer and character programs; `real` support is future work.

### Phase 6 portability and output cleanup

Symbol and relocation records are buffered in memory (up to 16 MiB); no `tmpfile()` or drive-root temporary file is needed. At startup exegen removes the matching old `.exe` and `.cobj` before reading semantic input; removal errors other than a missing file stop compilation. The regression runner seeds stale outputs and checks their removal, including on rejected programs. Always stop on a nonzero exit status.

Native Windows AMD64 verification passed on 2026-12-14 (student-provided terminal output): all nine compiler components built with strict warnings, all 11 tests passed, and the runner exited with status 0. Environment: Python 3.11.9 and MSYS2 UCRT64 GCC 16.2.0 (Rev7). Reproduce from the repository root using `python tests/run_tests.py`. The Linux harness and Windows regression suite are smoke tests, not a full semantic equivalence proof.

# Citu Compiler

CS426 Compiler Construction. Student ID: Bscs23168. Name: Mihab Khan.

Citu is a C99 compiler for a Roman Urdu programming language. See [compiler documentation](docs/Citu_Compiler_Documentation.md).

## Compiler phases

1. Lexical analysis
2. Syntax analysis
3. Semantic analysis
4. Intermediate code generation and slightly optimized code generation
5. Local data-flow optimization and control-flow/dead temporary optimization
6. Native executable generation and custom linking (integer/character backend)

## Build (Windows PowerShell, GCC)

```powershell
gcc -std=c99 -Wall -o lexer.exe docs/Lexer.c
gcc -std=c99 -Wall -o parser.exe docs/Parser.c
gcc -std=c99 -Wall -o semantic.exe docs/semantic.c
gcc -std=c99 -Wall -o icg.exe docs/icg.c
gcc -std=c99 -Wall -o icg_opt.exe docs/icg_opt.c
gcc -std=c99 -Wall -Wextra -o optimizer1.exe docs/optimizer1.c
gcc -std=c99 -Wall -Wextra -o optimizer2.exe docs/optimizer2.c
gcc -std=c99 -Wall -Wextra -o exegen.exe docs/exegen.c
gcc -std=c99 -Wall -Wextra -o linker.exe docs/linker.c
```

## Run

```powershell
.\lexer.exe prog.citu
.\parser.exe prog.tok
.\semantic.exe prog.ast
.\icg.exe prog.ast
.\icg_opt.exe prog.ast
.\optimizer1.exe prog.ast
.\optimizer2.exe prog.ast
.\exegen.exe prog.ast
.\linker.exe prog.cobj
.\prog.exe
```

Stop after any nonzero exit status. The intermediate generators independently consume AST and symbol files. Phase 6 internally regenerates and optimizes typed quadruples; it does not parse `.opt2.tac`.

## Generated files

| File | Description |
|---|---|
| `.tok` | Token stream |
| `.ast` | Abstract syntax tree |
| `.sym` | Symbol table and semantic diagnostics |
| `.tac` | Original intermediate code |
| `.opt.tac` | Slightly optimized intermediate code |
| `.opt1.tac` | Local optimization output |
| `.opt2.tac` | Control-flow and dead temporary optimization output |
| `.cobj` | Custom relocatable native object |
| `.exe` | Windows AMD64 PE32+ executable |

## Phase 6

The native backend emits AMD64 instructions and relocation records. The linker resolves code labels, data addresses and imports, then writes DOS, COFF, PE32+ and section headers, plus `.text`, `.data` and `.idata` sections. Console I/O and process termination use Windows `msvcrt.dll` imports (`printf`, `scanf`, `exit`). No external assembler or linker is invoked for Citu programs.

Supported: integer and character scalar operations, control flow, integer/character arrays and structure members, functions with up to eight parameters, and console I/O. Real operations and local/global shadowing are rejected. Stack frames are limited to 4096 bytes. No runtime array bounds checks, structured exception handling/unwind metadata, multi-object linking or ASLR support. Division by zero and signed 32-bit division overflow terminate with exit status 3. Real structure members are rejected. Temporary slots are allocated per function/main region. This is an educational single-object linker, not a general COFF linker.

## Tests

Run `python tests/run_tests.py` with Python 3 and GCC. The runner builds all nine components with strict warnings and tests in isolated temporary directories. On Windows AMD64 it executes the generated executables directly; on Linux AMD64 it uses the included PE section harness with substituted CRT imports. Expected output and input files are in `tests/`. See `TEST_RESULTS.txt` for Linux and native Windows results and `WINDOWS_TEST_RESULTS.txt` for the Windows runner output.

### Phase 6 portability and output cleanup

Symbol and relocation records are buffered in memory (up to 16 MiB); no `tmpfile()` or drive-root temporary file is needed. At startup exegen removes the matching old `.exe` and `.cobj` before reading semantic input; removal errors other than a missing file stop compilation. The regression runner seeds stale outputs and checks their removal, including on rejected programs. Always stop on a nonzero exit status.

Native Windows AMD64 verification passed on 2026-12-14 (student-provided terminal output): all nine compiler components built with strict warnings, all 11 tests passed, and the runner exited with status 0. Environment: Python 3.11.9 and MSYS2 UCRT64 GCC 16.2.0 (Rev7). Reproduce from the repository root using `python tests/run_tests.py`. The Linux harness and Windows regression suite are smoke tests, not a full semantic equivalence proof.

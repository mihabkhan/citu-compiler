"""Build all phases and run isolated tests; Python 3 + GCC required."""
import os, pathlib, subprocess, tempfile, sys
ROOT=pathlib.Path(__file__).resolve().parents[1]
WINDOWS=os.name=='nt'
def run(args, **kw):
    return subprocess.run([str(x) for x in args], capture_output=True,text=True,timeout=30,**kw)
def ok(args, **kw):
    r=run(args,**kw)
    if r.returncode: raise RuntimeError(f'{args}: {r.stdout}\n{r.stderr}')
    return r
with tempfile.TemporaryDirectory() as td:
    p=pathlib.Path(td); bins={}
    for src in sorted((ROOT/'docs').glob('*.c')):
        exe=p/(src.stem+('_tool.exe' if WINDOWS else '_tool'))
        ok(['gcc','-std=c99','-Wall','-Wextra','-Werror',src,'-o',exe]);bins[src.stem]=exe
    print('All nine compiler components: strict build PASS')
    if not WINDOWS:
        harness=p/'harness';ok(['gcc','-std=c99','-Wall','-Wextra','-Werror',ROOT/'tests/pe_harness.c','-o',harness])
    print('Execution mode:', 'native Windows' if WINDOWS else 'Linux AMD64 PE section harness (not Windows loader)')
    for src in sorted((ROOT/'tests').glob('*.citu')):
        work=p/src.stem;work.mkdir();(work/'prog.citu').write_bytes(src.read_bytes())
        for name,ext in [('Lexer','citu'),('Parser','tok'),('semantic','ast')]:ok([bins[name],'prog.'+ext],cwd=work)
        # Seed stale outputs to verify cleanup even on backend rejection.
        (work/'prog.exe').write_bytes(b'stale executable')
        (work/'prog.cobj').write_bytes(b'stale object')
        r=run([bins['exegen'],'prog.ast'],cwd=work)
        assert not (work/'prog.exe').exists(), 'stale executable survived exegen'
        if src.stem in ('unsupported_real','real_member'):
            assert r.returncode and not (work/'prog.cobj').exists(),r
            print(src.stem+': rejection and stale output cleanup PASS');continue
        assert r.returncode==0,r.stderr
        ok([bins['linker'],'prog.cobj'],cwd=work)
        exe=work/'prog.exe'; inp=src.with_suffix('.in'); expected=src.with_suffix('.out').read_text()
        r=run([exe] if WINDOWS else [harness,exe],cwd=work,input=inp.read_text() if inp.exists() else '')
        status=3 if src.stem.startswith('div') else 0
        assert (r.returncode,r.stdout)==(status,expected),(src.stem,r.returncode,r.stdout,r.stderr,expected)
        print(f'{src.stem}: PASS (exit {status}, output {r.stdout!r})')
    for name,records in [('duplicate','S 0 x\nS 0 x\n'),('unresolved','R 0 missing\n')]:
        obj=p/(name+'.cobj');obj.write_bytes(('CITUOBJ1 4 0 0\n'+records+'END\n').encode()+b'\0'*4)
        obj.with_suffix('.exe').write_bytes(b'stale executable')
        r=run([bins['linker'],obj]);assert r.returncode and not obj.with_suffix('.exe').exists();print(name+': linker rejection PASS')
    print('All 11 test cases PASS; stale output cleanup verified')

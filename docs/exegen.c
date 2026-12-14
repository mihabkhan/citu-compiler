/* Phase 6: native AMD64 backend, reusing the typed Phase 5 IR. */
#define main optimizer2_main
#include "optimizer2.c"
#undef main
#include <stdint.h>
#include <errno.h>

#define LIMIT (16u*1024u*1024u)
static unsigned char code[LIMIT], data[LIMIT];
static unsigned nc, nd;
static char *records;
static size_t recordsLen, recordsCap;
static const char *scope = "global";
static unsigned frame, localBytes, entry;
static unsigned *tempSlots; static unsigned slotCount;
static int inFunction;
static char args[8][80];
static int nargs;
static unsigned globalsCount;
static unsigned *globalOffsets;
static void fail(const char *s) { fprintf(stderr,"exegen: %s\n",s); exit(2); }
static void b(unsigned x) { if(nc>=LIMIT) fail("code too large"); code[nc++]=(unsigned char)x; }
static void d(unsigned x) { int i; for(i=0;i<4;i++) b(x>>(8*i)); }
static void bytes(const char *s, unsigned n) { unsigned i; for(i=0;i<n;i++) b((unsigned char)s[i]); }
#define B(s) bytes(s,sizeof(s)-1)
static unsigned allocData(unsigned n) { unsigned p=nd; if(n>LIMIT-nd) fail("data too large"); nd+=n; return p; }
static unsigned stringData(const char *s) { unsigned n=(unsigned)strlen(s)+1,p=allocData(n); memcpy(data+p,s,n); return p; }
static void record(char kind, const char *name) {
    char line[256]; int n=snprintf(line,sizeof line,"%c %u %s\n",kind,nc,name);
    size_t need; char *p;
    if(n<0 || (size_t)n>=sizeof line) fail("object record too long");
    need=recordsLen+(size_t)n;
    if(need>LIMIT) fail("object records too large");
    if(need>recordsCap) {
        size_t cap=recordsCap?recordsCap:256;
        while(cap<need) cap*=2;
        p=realloc(records,cap); if(!p) fail("out of memory");
        records=p; recordsCap=cap;
    }
    memcpy(records+recordsLen,line,(size_t)n); recordsLen=need;
}
static void removeOld(const char *path) {
    if(remove(path)!=0 && errno!=ENOENT) fail("cannot remove previous output");
}
static void fix(const char *name) { record('R',name); d(0); }
static void dataFix(unsigned p) { char s[40]; snprintf(s,sizeof s,"#%u",p); fix(s); }
static void label(const char *s) { record('S',s); }
static void jump(const char *s) { b(0xe9); fix(s); }
static void api(const char *s) { B("\xff\x15"); fix(s); }
static int isTemp(const char *s) { int i; for(i=0;i<tempTotal;i++) if(!strcmp(temps[i].name,s)) return i; return -1; }
static Symbol *sym(const char *s) { Symbol *v=findSymbol(scope,s); return v?v:findSymbol("global",s); }
static Ty operandType(const char *s) { int i=isTemp(s); Symbol *v; char *end; long long n; if(i>=0) return temps[i].type; if(s[0]=='\'') return TY_CHAR; if((v=sym(s))) return symbolType(v); if(strchr(s,'.')) return TY_REAL; n=strtoll(s,&end,10); if(*end||end==s) fail("unknown operand"); return n>2147483647LL?TY_UINT32:TY_INT32; }
/* RDX = address; local slots are above outgoing call area. */
static void addr(const char *s,unsigned extra) { int i=isTemp(s); Symbol *v; unsigned p; if(i>=0) { B("\x48\x8d\x94\x24"); d(64+localBytes+4u*(tempSlots[i]-1)+extra); return; } v=sym(s); if(!v) fail("unknown storage"); if(strcmp(v->scope,"global")) { B("\x48\x8d\x94\x24"); d(64+(unsigned)v->offset+extra); } else { for(p=0;p<globalsCount;p++) if(symbolRows[p]==v) break; if(p==globalsCount) fail("global missing"); B("\x48\x8d\x15"); dataFix(globalOffsets[p]+extra); } }
static void loadAt(Ty t) { switch(t) {case TY_CHAR:B("\x0f\xb6\x02");break;case TY_INT16:B("\x0f\xbf\x02");break;case TY_UINT16:B("\x0f\xb7\x02");break;case TY_INT32:case TY_UINT32:B("\x8b\x02");break;default:fail("real values not supported by native backend");} }
static void storeAt(Ty t) { switch(t) {case TY_CHAR:B("\x88\x02");break;case TY_INT16:case TY_UINT16:B("\x66\x89\x02");break;case TY_INT32:case TY_UINT32:B("\x89\x02");break;default:fail("unsupported store type");} }
static void load(const char *s) { char *end; long long n; if(s[0]=='\''&&strlen(s)==3) { b(0xb8);d((unsigned char)s[1]);return; } errno=0;n=strtoll(s,&end,10); if(end!=s&&!*end&&!errno) { b(0xb8);d((unsigned)n);return; } addr(s,0);loadAt(operandType(s)); }
static void store(const char *s) { addr(s,0);storeAt(operandType(s)); }
static void prologue(const char *name, unsigned start) { unsigned i,j; slotCount=0; for(i=0;i<(unsigned)tempTotal;i++)tempSlots[i]=0; for(j=start;j<(unsigned)quads.count;j++){ Quad *q=&quads.code[j]; const char *ops[]={q->arg1,q->arg2,q->result}; if(j!=start&&!strcmp(q->op,"label")&&(findFunction(q->result)||!strcmp(q->result,"main")))break; for(i=0;i<3;i++){int k=isTemp(ops[i]);if(k>=0&&!tempSlots[k])tempSlots[k]=++slotCount;}} FuncSymbol *f=findFunction(name); scope=f?f->name:"global"; inFunction=f!=NULL; localBytes=0; for(i=0;i<(unsigned)symbolCount;i++) { Symbol *v=symbolRows[i]; if(!strcmp(v->scope,scope)&&inFunction&&(unsigned)(v->offset+v->sizeBytes)>localBytes) localBytes=(unsigned)(v->offset+v->sizeBytes); } localBytes=(localBytes+3)&~3u; if(localBytes>LIMIT||tempTotal>100000) fail("frame too large"); frame=((64+localBytes+4u*slotCount+15)&~15u)+8; /* avoid Windows stack guard skipping */
 if(frame>4096) { fail("stack frame exceeds 4096 bytes"); } B("\x48\x81\xec");d(frame); if(f) for(i=0;i<(unsigned)f->paramCount;i++) { /* private ABI: caller's outgoing slots at +32 */ B("\x8b\x84\x24");d(frame+8+32+4*i);store(f->params[i].name); } }
static void ret(void) { B("\x48\x81\xc4");d(frame);b(0xc3); }
static void arrayAddr(const char *s,const char *idx) { Symbol *v=sym(s); unsigned size; if(!v||v->kind!=K_ARRAY) fail("invalid array"); size=(unsigned)typeBytes(symbolType(v)); load(idx); B("\x89\xc1"); addr(s,0); B("\x48\x63\xc9"); if(size==2) B("\x48\xd1\xe1"); if(size==4) B("\x48\xc1\xe1\x02"); B("\x48\x01\xca"); }
static void memberAddr(const char *s,const char *field) { Symbol *v=sym(s); StructSymbol *st=v?findStruct(v->type):NULL; int i; if(st) for(i=0;i<st->memberCount;i++) if(!strcmp(st->members[i].name,field)) {addr(s,(unsigned)st->members[i].offset);return;} fail("unknown member"); }
static void format(const char *s) { B("\x48\x8d\x0d");dataFix(stringData(s)); }
static void emitNative(const Quad *q, unsigned index) { const char *op=q->op; Ty t=(Ty)scalarFromName(q->type); int u=isUnsignedType(t); if(t==TY_REAL) fail("real operations are not supported");
 if(!strcmp(op,"label")) { if(findFunction(q->result)||!strcmp(q->result,"main")) {label(q->result); if(!strcmp(q->result,"main")) entry=nc;prologue(q->result,index);} else label(q->result); }
 else if(!strcmp(op,"goto")) jump(q->result);
 else if(!strcmp(op,"=")) {load(q->arg1);store(q->result);}
 else if(!strcmp(op,"ifFalse")||(strlen(op)==1&&strchr("+-*/%",op[0]))) { unsigned cc=0; load(q->arg1);B("\x41\x89\xc0");load(q->arg2);B("\x89\xc1\x44\x89\xc0"); if(!strcmp(op,"ifFalse")) { B("\x39\xc8"); if(!strcmp(q->relop,"=="))cc=0x85;else if(!strcmp(q->relop,"!="))cc=0x84;else if(!strcmp(q->relop,"<"))cc=u?0x83:0x8d;else if(!strcmp(q->relop,">"))cc=u?0x86:0x8e;else if(!strcmp(q->relop,"<="))cc=u?0x87:0x8f;else if(!strcmp(q->relop,">="))cc=u?0x82:0x8c;else fail("bad relation"); b(0x0f);b(cc);fix(q->result); } else {switch(*op){case '+':B("\x01\xc8");break;case '-':B("\x29\xc8");break;case '*':B("\x0f\xaf\xc1");break;default: B("\x85\xc9\x75\x0b\xb9\x03\x00\x00\x00");api("@exit"); if(!u){B("\x3d\x00\x00\x00\x80\x75\x10\x83\xf9\xff\x75\x0b\xb9\x03\x00\x00\x00");api("@exit");} if(u) B("\x31\xd2\xf7\xf1");else B("\x99\xf7\xf9");if(*op=='%')B("\x89\xd0");}store(q->result);} }
 else if(!strcmp(op,"print")) {load(q->arg1);B("\x89\xc2");format(t==TY_CHAR?"%c\n":u?"%u\n":"%d\n");api("@printf");}
 else if(!strcmp(op,"read")) {addr(q->arg1,0);format(t==TY_CHAR?" %c":t==TY_INT16?"%hd":t==TY_UINT16?"%hu":u?"%u":"%d");api("@scanf");}
 else if(!strcmp(op,"=[]")) {arrayAddr(q->arg1,q->arg2);loadAt(t);store(q->result);}
 else if(!strcmp(op,"[]=")) {load(q->arg2);B("\x41\x89\xc0");arrayAddr(q->result,q->arg1);B("\x44\x89\xc0");storeAt(t);}
 else if(!strcmp(op,".")) {memberAddr(q->arg1,q->arg2);loadAt(t);store(q->result);}
 else if(!strcmp(op,".=")) {load(q->arg2);memberAddr(q->result,q->arg1);storeAt(t);}
 else if(!strcmp(op,"param")) {if(nargs==8)fail("too many arguments");strcpy(args[nargs++],q->arg1);}
 else if(!strcmp(op,"call")) {int i; if(nargs!=atoi(q->arg2))fail("argument count mismatch");for(i=0;i<nargs;i++){load(args[i]);B("\x89\x84\x24");d(32+4*i);}nargs=0;b(0xe8);fix(q->arg1);if(q->result[0])store(q->result);}
 else if(!strcmp(op,"return")) {if(!inFunction)fail("return outside function");if(q->arg1[0])load(q->arg1);ret();}
 else fail("unknown quad"); }
int main(int argc,char **argv) { char *sp,*out,*exe; ASTNode *root; unsigned i; FILE *f; if(argc!=2){fprintf(stderr,"Usage: exegen prog.ast\n");return 2;} sp=withExtension(argv[1],".sym");out=withExtension(argv[1],".cobj"); if(!strcmp(out,argv[1])||!strcmp(sp,argv[1]))fail("expected AST input");exe=withExtension(argv[1],".exe"); if(!strcmp(exe,argv[1]))fail("expected AST input");removeOld(exe);removeOld(out);free(exe);inputPath=argv[1];if(readSymbols(sp))fail("semantic errors");root=readTree(argv[1]); if(findFunction("main")||findFunction("global"))fail("reserved function name");for(i=0;i<(unsigned)root->childCount;i++) { ASTNode *n=root->children[i]; if(n->kind==N_FUNC) { char w[2][128]; int j; FuncSymbol *fn; if(splitWords(n->value,w,2)!=2)fail("bad function"); fn=findFunction(w[1]); if(!fn)fail("missing function"); if(!strcmp(fn->returnType,"real"))fail("real return type not supported"); for(j=0;j<n->childCount&&n->children[j]->kind==N_PARAM;j++){ char pw[2][128]; if(j>=8||splitWords(n->children[j]->value,pw,2)!=2)fail("bad parameter"); if(strlen(pw[0])>=sizeof fn->params[j].type||strlen(pw[1])>=sizeof fn->params[j].name)fail("bad parameter length"); strcpy(fn->params[j].type,pw[0]);strcpy(fn->params[j].name,pw[1]);fn->paramCount++; } } } genProgram(root);if(errorTotal)fail("IR generation errors");phase5Optimize(); globalsCount=(unsigned)symbolCount;globalOffsets=xmalloc((globalsCount+1)*sizeof(unsigned));for(i=0;i<globalsCount;i++){Symbol *v=symbolRows[i];if(!strcmp(v->scope,"global"))globalOffsets[i]=allocData((unsigned)v->sizeBytes);if(!strcmp(v->type,"real"))fail("real declarations not supported");if(strcmp(v->scope,"global")&&findSymbol("global",v->name))fail("local/global shadowing is not supported by this backend");} for(i=0;i<(unsigned)tempTotal;i++)if(temps[i].type==TY_REAL)fail("real temporaries not supported");for(i=0;i<(unsigned)structCount;i++){int j;for(j=0;j<structRows[i]->memberCount;j++)if(!strcmp(structRows[i]->members[j].type,"real"))fail("real structure members not supported");} tempSlots=xmalloc(((unsigned)tempTotal+1)*sizeof(unsigned));if(!funcCount){entry=nc;label("main");prologue("main",0);}for(i=0;i<(unsigned)quads.count;i++)emitNative(&quads.code[i],i);B("\x31\xc9");api("@exit");B("\xcc");f=fopen(out,"wb");if(!f)fail("cannot write object");fprintf(f,"CITUOBJ1 %u %u %u\n",nc,nd,entry);if(recordsLen && fwrite(records,1,recordsLen,f)!=recordsLen) {fclose(f);remove(out);fail("object record write failed");}fputs("END\n",f);fwrite(code,1,nc,f);fwrite(data,1,nd,f);i=(unsigned)ferror(f);if(fclose(f)||i) {remove(out);fail("object write failed");}free(records);printf("EXEGEN: %u code bytes, %u data bytes -> %s\n",nc,nd,out);free(tempSlots);free(globalOffsets);freeAll();free(sp);free(out);return 0; }

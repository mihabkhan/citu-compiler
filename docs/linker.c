/* Phase 6: CITUOBJ1 linker and PE32+ writer. No external linker. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#define LIMIT (16u*1024u*1024u)
typedef struct { unsigned off; char name[80]; } Record;
static Record *syms,*rels; static unsigned ns,nr;
static unsigned char *code,*data; static unsigned char hdr[512], imp[512];
static void die(const char *s){fprintf(stderr,"linker: %s\n",s);exit(2);}
static unsigned align(unsigned x,unsigned a){return (x+a-1)&~(a-1);}
static void w16(unsigned char *p,unsigned v){p[0]=(unsigned char)v;p[1]=(unsigned char)(v>>8);}
static void w32(unsigned char *p,unsigned v){w16(p,v);w16(p+2,v>>16);}
static void w64(unsigned char *p,uint64_t v){w32(p,(unsigned)v);w32(p+4,(unsigned)(v>>32));}
static void add(Record **a,unsigned *n,Record r){Record *p;if(*n>=1000000)die("too many records");p=realloc(*a,(*n+1)*sizeof r);if(!p)die("out of memory");*a=p;p[(*n)++]=r;}
static void section(unsigned char *p,const char *name,unsigned size,unsigned rva,unsigned raw,unsigned pos,unsigned flags){memcpy(p,name,strlen(name));w32(p+8,size);w32(p+12,rva);w32(p+16,raw);w32(p+20,pos);w32(p+36,flags);}
static void writeSection(FILE *f,const unsigned char *p,unsigned n,unsigned raw){if(fwrite(p,1,n,f)!=n)die("write failed");while(n++<raw)if(fputc(0,f)==EOF)die("write failed");}
int main(int argc,char **argv){FILE *f;char line[256],kind,extra;Record r;unsigned nc,nd,entry,i,j,cr,dr,ir,cs,ds,is,target;unsigned char *o=hdr+0x98;char *out;const char *names[]={"printf","scanf","exit"};unsigned hint[]={112,128,144};if(argc!=2){fprintf(stderr,"Usage: linker prog.cobj\n");return 2;}i=(unsigned)strlen(argv[1]);if(i<5||strcmp(argv[1]+i-5,".cobj"))die("expected .cobj");out=malloc(i+1);if(!out)die("out of memory");memcpy(out,argv[1],i-5);strcpy(out+i-5,".exe");remove(out);f=fopen(argv[1],"rb");if(!f)die("cannot open object");if(!fgets(line,sizeof line,f)||sscanf(line,"CITUOBJ1 %u %u %u %c",&nc,&nd,&entry,&extra)!=3||!nc||nc>LIMIT||nd>LIMIT||entry>=nc)die("invalid object header");while(fgets(line,sizeof line,f)&&strcmp(line,"END\n")){if(sscanf(line,"%c %u %79s %c",&kind,&r.off,r.name,&extra)!=3)die("invalid record");if(kind=='S'){if(r.off>=nc)die("bad symbol offset");for(i=0;i<ns;i++)if(!strcmp(syms[i].name,r.name))die("duplicate symbol");add(&syms,&ns,r);}else if(kind=='R'){if(nc<4||r.off>nc-4)die("bad relocation offset");add(&rels,&nr,r);}else die("unknown record");}if(strcmp(line,"END\n"))die("missing END");code=malloc(nc);data=malloc(nd?nd:1);if(!code||!data)die("out of memory");if(fread(code,1,nc,f)!=nc||fread(data,1,nd,f)!=nd||fgetc(f)!=EOF)die("bad object length");fclose(f);cr=0x1000;dr=align(cr+nc,4096);ir=align(dr+(nd?nd:1),4096);cs=align(nc,512);ds=align(nd?nd:1,512);is=512;
/* Import descriptor, lookup table, IAT, DLL and hint/name entries. */
w32(imp,ir+40);w32(imp+16,ir+72);w32(imp+12,ir+160);memcpy(imp+160,"msvcrt.dll",11);for(i=0;i<3;i++){w64(imp+40+8*i,ir+hint[i]);w64(imp+72+8*i,ir+hint[i]);strcpy((char*)imp+hint[i]+2,names[i]);}
for(i=0;i<nr;i++){char *s=rels[i].name;target=0;for(j=0;j<ns;j++)if(!strcmp(s,syms[j].name)){target=cr+syms[j].off;break;}if(!target&&s[0]=='#'){char *end;unsigned long p=strtoul(s+1,&end,10);if(*end||end==s+1||p>=nd)die("bad data relocation");target=dr+(unsigned)p;}if(!target&&s[0]=='@')for(j=0;j<3;j++)if(!strcmp(s+1,names[j]))target=ir+72+8*j;if(!target){fprintf(stderr,"unresolved: %s\n",s);die("unresolved symbol");}w32(code+rels[i].off,target-(cr+rels[i].off+4));}
/* DOS header, PE signature, COFF header, PE32+ optional header. */
hdr[0]='M';hdr[1]='Z';w32(hdr+0x3c,0x80);memcpy(hdr+0x80,"PE\0\0",4);w16(hdr+0x84,0x8664);w16(hdr+0x86,3);w16(hdr+0x94,240);w16(hdr+0x96,0x23);w16(o,0x20b);o[2]=1;w32(o+4,cs);w32(o+8,ds+is);w32(o+16,cr+entry);w32(o+20,cr);w64(o+24,0x140000000ULL);w32(o+32,4096);w32(o+36,512);w16(o+40,6);w16(o+48,6);w32(o+56,align(ir+512,4096));w32(o+60,512);w16(o+68,3);w16(o+70,0x100);w64(o+72,0x100000);w64(o+80,0x1000);w64(o+88,0x100000);w64(o+96,0x1000);w32(o+108,16);w32(o+120,ir);w32(o+124,40);w32(o+208,ir+72);w32(o+212,32);
/* Three section headers end at 512 exactly. */
section(o+240,".text",nc,cr,cs,512,0x60000020);section(o+280,".data",nd?nd:1,dr,ds,512+cs,0xc0000040);section(o+320,".idata",512,ir,is,512+cs+ds,0xc0000040);
f=fopen(out,"wb");if(!f)die("cannot create executable");writeSection(f,hdr,512,512);writeSection(f,code,nc,cs);writeSection(f,data,nd,ds);writeSection(f,imp,512,is);if(fclose(f))die("close failed");printf("LINKER: %u symbols, %u relocations -> %s\n",ns,nr,out);free(out);free(code);free(data);free(syms);free(rels);return 0;}

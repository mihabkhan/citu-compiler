/* Linux x86-64 smoke harness: maps PE sections, substitutes CRT IAT.
   Not a Windows loader or a sandbox. Run only trusted generated programs. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
static uint32_t u32(unsigned char *p){uint32_t v;memcpy(&v,p,4);return v;}
static int __attribute__((ms_abi)) print_(const char *f,unsigned v){return printf(f,v);}
static int __attribute__((ms_abi)) scan_(const char *f,void *p){return scanf(f,p);}
static void __attribute__((ms_abi)) exit_(int v){exit(v);}
int main(int argc,char **argv){FILE *f;unsigned char h[512],*m,*o,*s;unsigned i,n,r,raw,pos;void (__attribute__((ms_abi)) *entry)(void);if(argc!=2)return 2;f=fopen(argv[1],"rb");if(!f||fread(h,1,512,f)!=512)return 2;o=h+0x98;n=u32(o+56);m=mmap(NULL,n,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);if(m==MAP_FAILED)return 2;for(i=0;i<3;i++){s=o+240+40*i;r=u32(s+12);raw=u32(s+16);pos=u32(s+20);if(r>n||raw>n-r||fseek(f,pos,SEEK_SET)||fread(m+r,1,raw,f)!=raw)return 2;}fclose(f);r=u32(o+208);{uintptr_t a[]={(uintptr_t)print_,(uintptr_t)scan_,(uintptr_t)exit_};memcpy(m+r,a,sizeof a);}entry=(void (__attribute__((ms_abi)) *)(void))(m+u32(o+16));entry();return 2;}

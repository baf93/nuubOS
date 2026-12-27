/* samp PID SECONDS OUT: samples every thread of a process at 2 kHz (time, thread, address), then prints its maps.
 * aarch64-linux-gcc -static -O2 -w samp.c -o samp; addresses to names: nm of the unstripped program. */
#include <linux/perf_event.h>
#include <sys/syscall.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <stdint.h>
#include <time.h>
#define PG 4096
#define N 64
struct s { int tid; char *m; uint64_t tail; char name[16]; } T[256]; int n;
int main(int c, char **v){
  char p[300]; snprintf(p,300,"/proc/%s/task",v[1]); DIR*d=opendir(p); struct dirent*e; FILE*o=fopen(v[3],"w");
  while((e=readdir(d))) if(e->d_name[0]!='.' && n<256){
    struct perf_event_attr a={0}; a.size=sizeof a; a.type=PERF_TYPE_SOFTWARE; a.config=PERF_COUNT_SW_CPU_CLOCK;
    a.freq=1; a.sample_freq=2000; a.sample_type=PERF_SAMPLE_IP|PERF_SAMPLE_TIME; a.exclude_kernel=0; a.exclude_hv=1; a.use_clockid=1; a.clockid=CLOCK_BOOTTIME;
    int f=syscall(SYS_perf_event_open,&a,atoi(e->d_name),-1,-1,0); if(f<0){perror("open");continue;}
    T[n].m=mmap(0,PG*(N+1),PROT_READ|PROT_WRITE,MAP_SHARED,f,0); if(T[n].m==MAP_FAILED){close(f);continue;}
    T[n].tid=atoi(e->d_name); snprintf(p,300,"/proc/%s/task/%s/comm",v[1],e->d_name); FILE*g=fopen(p,"r"); if(g){fgets(T[n].name,16,g);fclose(g);T[n].name[strcspn(T[n].name,"\n")]=0;} n++; }
  time_t end=time(0)+atoi(v[2]);
  while(time(0)<end){ usleep(30000); for(int i=0;i<n;i++){ struct perf_event_mmap_page*h=(void*)T[i].m; uint64_t head=__atomic_load_n(&h->data_head,__ATOMIC_ACQUIRE);
    while(T[i].tail<head){ char b[128]; char*D=T[i].m+PG; struct perf_event_header*q; uint64_t t=T[i].tail; for(int k=0;k<8;k++)b[k]=D[(t+k)%(PG*N)]; q=(void*)b; int z=q->size>128?128:q->size; for(int k=8;k<z;k++)b[k]=D[(t+k)%(PG*N)];
      if(q->type==PERF_RECORD_SAMPLE){uint64_t*u=(void*)(b+8); fprintf(o,"%d %s %lx %lu\n",T[i].tid,T[i].name[0]?T[i].name:"-",(long)u[0],(long)(u[1]/1000));}
      T[i].tail+=q->size?q->size:8; }
    __atomic_store_n(&h->data_tail,head,__ATOMIC_RELEASE);} }
  fclose(o); snprintf(p,300,"cat /proc/%s/maps",v[1]); execl("/bin/sh","sh","-c",p,(char*)0); }

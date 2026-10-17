// Emulates Windows' ~15.6 ms timer granularity: any sleep shorter than that is stretched to it.
#define _GNU_SOURCE
#include <time.h>
#include <dlfcn.h>
#include <errno.h>
static void stretch(struct timespec* t){ if(t->tv_sec==0 && t->tv_nsec<15600000L) t->tv_nsec=15600000L; }
int nanosleep(const struct timespec* req, struct timespec* rem){
  static int (*real)(const struct timespec*, struct timespec*)=0; if(!real) real=dlsym(RTLD_NEXT,"nanosleep");
  struct timespec r=*req; stretch(&r); return real(&r,rem);
}
int clock_nanosleep(clockid_t c,int f,const struct timespec* req,struct timespec* rem){
  static int (*real)(clockid_t,int,const struct timespec*,struct timespec*)=0; if(!real) real=dlsym(RTLD_NEXT,"clock_nanosleep");
  if(f==0){ struct timespec r=*req; stretch(&r); return real(c,f,&r,rem);} return real(c,f,req,rem);
}

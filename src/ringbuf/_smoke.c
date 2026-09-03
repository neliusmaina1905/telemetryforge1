/* _smoke.c -- exerciser for ringbuf/ring. Push/pop across a growth, FIFO. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ringbuf/ring.h"
int main(void){
  int failures=0;
  dtl_ring r; dtl_ring_init(&r);
  uint8_t in[100], out[100]; size_t i;
  for(i=0;i<100;i++) in[i]=(uint8_t)(i*3+1);
  /* Push, pop, and push again across a growth, checking FIFO order. */
  if(dtl_ring_push(&r,in,100)!=DTL_OK) failures++;
  if(dtl_ring_pop(&r,out,50)!=50) failures++;
  for(i=0;i<50;i++) if(out[i]!=in[i]) failures++;
  if(dtl_ring_push(&r,in,50)!=DTL_OK) failures++;
  { size_t got=dtl_ring_pop(&r,out,100);
    if(got!=100) failures++;
    for(i=0;i<50;i++) if(out[i]!=in[50+i]) failures++;   /* remaining first push */
    for(i=0;i<50;i++) if(out[50+i]!=in[i]) failures++;   /* second push */
  }
  printf("ring: FIFO push/pop across a grow ok\n");
  dtl_ring_free(&r);
  printf("smoke: %s\n", failures?"FAILED":"ok");
  return failures?1:0;
}

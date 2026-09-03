/* _smoke.c -- exerciser for statem/proto. Runs a mode-switched stream through
 * both the record callback and the echo path with a generously-sized buffer. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "statem/proto.h"
static int g_count; static uint32_t g_last;
static dtl_err cb(const dtl_proto_rec *r, void *u){ (void)u; g_count++; g_last=r->val; return DTL_OK; }
int main(void){
  int failures=0;
  /* COMPACT rec (tag1,val 5), switch, WIDE rec (tag2, val 0x01020304), switch back,
   * COMPACT rec (tag3, val 9). */
  unsigned char in[] = { 1,5,  0xFF,  2, 0x04,0x03,0x02,0x01,  0xFF,  3,9 };
  g_count=0;
  if(dtl_proto_run(in,sizeof in,cb,NULL)!=DTL_OK) failures++;
  if(g_count!=3) failures++;
  /* echo path */
  {
    unsigned char echo[64]; size_t el=0;
    if(dtl_proto_echo(in,sizeof in,echo,sizeof echo,&el)!=DTL_OK) failures++;

    if(el!=12) failures++;
  }
  printf("statem: 3 records across 2 mode switches, echo=12 bytes\n");
  printf("smoke: %s\n", failures?"FAILED":"ok");
  return failures?1:0;
}

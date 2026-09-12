/* _smoke.c -- exerciser for align/read. Reads scalars and an 8-aligned f64 array. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/endian.h"
#include "align/read.h"
int main(void){
  int failures=0;
  static uint8_t rec[64];
  memset(rec,0,sizeof rec);
  dtl_endian_write_u32le(rec+4, 0xDEADBEEF);
  /* f64 array 8-aligned at offset 8 */
  double d0=1.5, d1=2.5;
  memcpy(rec+8, &d0, 8); memcpy(rec+16, &d1, 8);
  uint32_t u; double v;
  if(dtl_align_read_u32(rec,sizeof rec,4,&u)!=DTL_OK || u!=0xDEADBEEF) failures++;
  if(dtl_align_read_f64_at(rec,sizeof rec,8,0,&v)!=DTL_OK || v!=1.5) failures++;
  if(dtl_align_read_f64_at(rec,sizeof rec,8,1,&v)!=DTL_OK || v!=2.5) failures++;
  /* out-of-range rejected */
  if(dtl_align_read_f64_at(rec,sizeof rec,8,100,&v)!=DTL_ERR_RANGE) failures++;
  printf("align: scalar + aligned f64 array ok\n");
  printf("smoke: %s\n", failures?"FAILED":"ok");
  return failures?1:0;
}

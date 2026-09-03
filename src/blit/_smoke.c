/* _smoke.c -- exerciser for blit/blit. Copies a sub-rect and verifies it. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "blit/blit.h"
int main(void){
  int failures=0;
  static uint8_t src[64], dst[64];  /* 8x8 each */
  uint32_t x,y;
  for(y=0;y<8;y++) for(x=0;x<8;x++) src[y*8+x]=(uint8_t)(y*8+x);
  memset(dst,0,sizeof dst);
  /* Copy a 3x3 rect from src(1,1) to dst(2,2) within two 8x8 grids. */
  if(dtl_blit(dst,8,8, 2,2, src,8,8, 1,1, 3,3)!=DTL_OK) failures++;
  /* Check dst(2,2) == src(1,1). */
  if(dst[2*8+2] != src[1*8+1]) failures++;
  if(dst[4*8+4] != src[3*8+3]) failures++;
  /* Out-of-range rect rejected. */
  if(dtl_blit(dst,8,8, 0,0, src,8,8, 0,0, 100,100)!=DTL_ERR_RANGE) failures++;
  printf("blit: 3x3 sub-rect copied\n");
  printf("smoke: %s\n", failures?"FAILED":"ok");
  return failures?1:0;
}

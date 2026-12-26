// CPU-independent preparation of immutable UV coordinates. Positions and the
// remaining vertex channels are copied from the current vertex stream at use.
#pragma once
#include <stdint.h>
#include <string.h>
typedef struct {
    double min_x,min_y,max_y,range_x,range_y,lo,hi,wrap,special;
} Sh4ModelUvParams;
typedef struct { float x,y; } Sh4ModelUvPrepared;
typedef struct { double a,b; int y_offset_first; } Sh4ModelUvStatus;

static inline void sh4_model_uv_value(const Sh4ModelUvPrepared *prepared,const Sh4ModelUvStatus *status,
                                     double offset_x,double offset_y,uint32_t words[2]) {
    (void)status;
    float uv[2]={prepared->x+(float)offset_x, prepared->y+(float)offset_y};
    memcpy(words,uv,sizeof uv);
}

int sh4_model_uv_prepare(const uint8_t *vertices,uint32_t n,const Sh4ModelUvParams *params,
                         Sh4ModelUvPrepared *prepared,Sh4ModelUvStatus *status);
void sh4_model_uv_apply(const uint8_t *vertices,uint8_t *output,uint32_t n,
                       const Sh4ModelUvPrepared *prepared,const Sh4ModelUvStatus *status,
                       double offset_x,double offset_y);
void sh4_model_uv_apply_prefetched(const uint8_t *vertices,uint8_t *output,uint32_t n,
                       const Sh4ModelUvPrepared *prepared,const Sh4ModelUvStatus *status,
                       double offset_x,double offset_y);
void sh4_model_uv_apply_bulk(const uint8_t *vertices,uint8_t *output,uint32_t n,
                       const Sh4ModelUvPrepared *prepared,const Sh4ModelUvStatus *status,
                       double offset_x,double offset_y);

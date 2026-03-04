#include "FormatConverter.h"

#include <libyuv.h>


bool FormatConverter::I420ToNV12(const uint8_t* src_y, int src_stride_y, const uint8_t* src_u, int src_stride_u,
                                 const uint8_t* src_v, int src_stride_v, uint8_t* dst_y, int dst_stride_y,
                                 uint8_t* dst_uv, int dst_stride_uv, int width, int height) {
    int res = libyuv::I420ToNV12(src_y, src_stride_y, src_u, src_stride_u, src_v, src_stride_v, dst_y, dst_stride_y,
                                 dst_uv, dst_stride_uv, width, height);
    return res == 0;
}

bool FormatConverter::ARGBToNV12(const uint8_t* src_argb, int src_stride_argb, uint8_t* dst_y, int dst_stride_y,
                                 uint8_t* dst_uv, int dst_stride_uv, int width, int height) {
    int res = libyuv::ARGBToNV12(src_argb, src_stride_argb, dst_y, dst_stride_y, dst_uv, dst_stride_uv, width, height);
    return res == 0;
}

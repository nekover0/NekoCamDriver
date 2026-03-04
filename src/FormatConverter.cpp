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

bool FormatConverter::ARGBToI420(const uint8_t* src_argb, int src_stride_argb, uint8_t* dst_y, int dst_stride_y,
                                 uint8_t* dst_u, int dst_stride_u, uint8_t* dst_v, int dst_stride_v, int width,
                                 int height) {
    int res = libyuv::ARGBToI420(src_argb, src_stride_argb, dst_y, dst_stride_y, dst_u, dst_stride_u, dst_v,
                                 dst_stride_v, width, height);
    return res == 0;
}

bool FormatConverter::ARGBToYUY2(const uint8_t* src_argb, int src_stride_argb, uint8_t* dst_yuy2, int dst_stride_yuy2,
                                 int width, int height) {
    int res = libyuv::ARGBToYUY2(src_argb, src_stride_argb, dst_yuy2, dst_stride_yuy2, width, height);
    return res == 0;
}

bool FormatConverter::NV12ToI420(const uint8_t* src_y, int src_stride_y, const uint8_t* src_uv, int src_stride_uv,
                                 uint8_t* dst_y, int dst_stride_y, uint8_t* dst_u, int dst_stride_u,
                                 uint8_t* dst_v, int dst_stride_v, int width, int height) {
    int res = libyuv::NV12ToI420(src_y, src_stride_y, src_uv, src_stride_uv, dst_y, dst_stride_y, dst_u, dst_stride_u,
                                 dst_v, dst_stride_v, width, height);
    return res == 0;
}

#include <vector>

bool FormatConverter::NV12ToYUY2(const uint8_t* src_y, int src_stride_y, const uint8_t* src_uv, int src_stride_uv,
                                 uint8_t* dst_yuy2, int dst_stride_yuy2, int width, int height) {
    // Requires a temporary planar expansion because libyuv has no native NV12ToYUY2.
    std::vector<uint8_t> temp_u(width * height / 4);
    std::vector<uint8_t> temp_v(width * height / 4);
    std::vector<uint8_t> temp_y(width * height);
    
    // De-interleave UV and setup Y
    int res = libyuv::NV12ToI420(src_y, src_stride_y, src_uv, src_stride_uv,
                                 temp_y.data(), width,
                                 temp_u.data(), width / 2,
                                 temp_v.data(), width / 2,
                                 width, height);
    if (res != 0) return false;
    
    // Repack into interleaved YUY2
    res = libyuv::I420ToYUY2(temp_y.data(), width,
                             temp_u.data(), width / 2,
                             temp_v.data(), width / 2,
                             dst_yuy2, dst_stride_yuy2,
                             width, height);
    return res == 0;
}

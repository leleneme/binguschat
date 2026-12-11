// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/buffer.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/log.h>
}

namespace livekit_ffi {

// libwebrtc contains its own FFmpeg symbols, so FFmpeg is only reached through these pointers,
// resolved from the libraries on the system (Linux) or next to the executable (Windows).
struct FFmpegLibrary {
  decltype(&::avcodec_version) avcodec_version;
  decltype(&::avcodec_find_encoder_by_name) avcodec_find_encoder_by_name;
  decltype(&::avcodec_find_decoder) avcodec_find_decoder;
  decltype(&::avcodec_get_hw_config) avcodec_get_hw_config;
  decltype(&::avcodec_alloc_context3) avcodec_alloc_context3;
  decltype(&::avcodec_free_context) avcodec_free_context;
  decltype(&::avcodec_open2) avcodec_open2;
  decltype(&::avcodec_send_frame) avcodec_send_frame;
  decltype(&::avcodec_receive_packet) avcodec_receive_packet;
  decltype(&::avcodec_send_packet) avcodec_send_packet;
  decltype(&::avcodec_receive_frame) avcodec_receive_frame;
  decltype(&::avcodec_flush_buffers) avcodec_flush_buffers;
  decltype(&::av_packet_alloc) av_packet_alloc;
  decltype(&::av_packet_free) av_packet_free;
  decltype(&::av_packet_unref) av_packet_unref;

  decltype(&::avutil_version) avutil_version;
  decltype(&::av_strerror) av_strerror;
  decltype(&::av_frame_alloc) av_frame_alloc;
  decltype(&::av_frame_free) av_frame_free;
  decltype(&::av_frame_unref) av_frame_unref;
  decltype(&::av_frame_get_buffer) av_frame_get_buffer;
  decltype(&::av_frame_make_writable) av_frame_make_writable;
  decltype(&::av_dict_set) av_dict_set;
  decltype(&::av_dict_free) av_dict_free;
  decltype(&::av_buffer_ref) av_buffer_ref;
  decltype(&::av_buffer_unref) av_buffer_unref;
  decltype(&::av_hwdevice_ctx_create) av_hwdevice_ctx_create;
  decltype(&::av_hwdevice_get_type_name) av_hwdevice_get_type_name;
  decltype(&::av_hwframe_ctx_alloc) av_hwframe_ctx_alloc;
  decltype(&::av_hwframe_ctx_init) av_hwframe_ctx_init;
  decltype(&::av_hwframe_get_buffer) av_hwframe_get_buffer;
  decltype(&::av_hwframe_transfer_data) av_hwframe_transfer_data;
  decltype(&::av_log_set_level) av_log_set_level;
  decltype(&::av_log_set_callback) av_log_set_callback;
  decltype(&::av_log_format_line2) av_log_format_line2;

  // Loaded once, on the first call. Null when the libraries or a function are missing, or their
  // major versions differ from the headers.
  static const FFmpegLibrary* Get();

  std::string ErrorString(int error) const;
};

}  // namespace livekit_ffi

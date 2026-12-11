// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "ffmpeg_library.h"

#include <cstdarg>
#include <memory>

#include "rtc_base/logging.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace livekit_ffi {

namespace {

#if defined(_WIN32)
constexpr wchar_t kAvutilName[] = L"avutil-61.dll";
constexpr wchar_t kAvcodecName[] = L"avcodec-63.dll";

void* OpenLibrary(const wchar_t* name) {
  return reinterpret_cast<void*>(::LoadLibraryW(name));
}

void* FindSymbol(void* library, const char* name) {
  return reinterpret_cast<void*>(
      ::GetProcAddress(static_cast<HMODULE>(library), name));
}
#else
constexpr char kAvutilName[] = "libavutil.so.61";
constexpr char kAvcodecName[] = "libavcodec.so.63";

void* OpenLibrary(const char* name) {
  return ::dlopen(name, RTLD_NOW | RTLD_LOCAL);
}

void* FindSymbol(void* library, const char* name) {
  return ::dlsym(library, name);
}
#endif

const FFmpegLibrary* g_library = nullptr;

void LogCallback(void* context, int level, const char* format, va_list args) {
  if (level > AV_LOG_WARNING || !g_library) {
    return;
  }

  char line[512];
  int print_prefix = 1;
  g_library->av_log_format_line2(context, level, format, args, line,
                                 sizeof(line), &print_prefix);

  std::string message(line);
  while (!message.empty() &&
         (message.back() == '\n' || message.back() == '\r')) {
    message.pop_back();
  }
  if (!message.empty()) {
    RTC_LOG(LS_WARNING) << "FFmpeg: " << message;
  }
}

template <typename T>
bool Resolve(void* library, const char* name, T& function) {
  function = reinterpret_cast<T>(FindSymbol(library, name));
  if (!function) {
    RTC_LOG(LS_WARNING) << "FFmpeg function " << name << " not found";
  }
  return function != nullptr;
}

std::unique_ptr<FFmpegLibrary> Load() {
  void* avutil = OpenLibrary(kAvutilName);
  if (!avutil) {
    RTC_LOG(LS_INFO) << "FFmpeg is not available: avutil not found";
    return nullptr;
  }

  void* avcodec = OpenLibrary(kAvcodecName);
  if (!avcodec) {
    RTC_LOG(LS_INFO) << "FFmpeg is not available: avcodec not found";
    return nullptr;
  }

  auto library = std::make_unique<FFmpegLibrary>();
  bool ok = true;

#define RESOLVE(handle, name) ok &= Resolve(handle, #name, library->name)
  RESOLVE(avcodec, avcodec_version);
  RESOLVE(avcodec, avcodec_find_encoder_by_name);
  RESOLVE(avcodec, avcodec_find_decoder);
  RESOLVE(avcodec, avcodec_get_hw_config);
  RESOLVE(avcodec, avcodec_alloc_context3);
  RESOLVE(avcodec, avcodec_free_context);
  RESOLVE(avcodec, avcodec_open2);
  RESOLVE(avcodec, avcodec_send_frame);
  RESOLVE(avcodec, avcodec_receive_packet);
  RESOLVE(avcodec, avcodec_send_packet);
  RESOLVE(avcodec, avcodec_receive_frame);
  RESOLVE(avcodec, avcodec_flush_buffers);
  RESOLVE(avcodec, av_packet_alloc);
  RESOLVE(avcodec, av_packet_free);
  RESOLVE(avcodec, av_packet_unref);

  RESOLVE(avutil, avutil_version);
  RESOLVE(avutil, av_strerror);
  RESOLVE(avutil, av_frame_alloc);
  RESOLVE(avutil, av_frame_free);
  RESOLVE(avutil, av_frame_unref);
  RESOLVE(avutil, av_frame_get_buffer);
  RESOLVE(avutil, av_frame_make_writable);
  RESOLVE(avutil, av_dict_set);
  RESOLVE(avutil, av_dict_free);
  RESOLVE(avutil, av_buffer_ref);
  RESOLVE(avutil, av_buffer_unref);
  RESOLVE(avutil, av_hwdevice_ctx_create);
  RESOLVE(avutil, av_hwdevice_get_type_name);
  RESOLVE(avutil, av_hwframe_ctx_alloc);
  RESOLVE(avutil, av_hwframe_ctx_init);
  RESOLVE(avutil, av_hwframe_get_buffer);
  RESOLVE(avutil, av_hwframe_transfer_data);
  RESOLVE(avutil, av_log_set_level);
  RESOLVE(avutil, av_log_set_callback);
  RESOLVE(avutil, av_log_format_line2);
#undef RESOLVE

  if (!ok) {
    return nullptr;
  }

  const unsigned avcodec_major = library->avcodec_version() >> 16;
  const unsigned avutil_major = library->avutil_version() >> 16;
  if (avcodec_major != LIBAVCODEC_VERSION_MAJOR ||
      avutil_major != LIBAVUTIL_VERSION_MAJOR) {
    RTC_LOG(LS_WARNING) << "FFmpeg is not available: avcodec " << avcodec_major
                        << " and avutil " << avutil_major << " found, "
                        << LIBAVCODEC_VERSION_MAJOR << " and "
                        << LIBAVUTIL_VERSION_MAJOR << " expected";
    return nullptr;
  }

  g_library = library.get();
  library->av_log_set_level(AV_LOG_WARNING);
  library->av_log_set_callback(LogCallback);

  return library;
}

}  // namespace

const FFmpegLibrary* FFmpegLibrary::Get() {
  static const std::unique_ptr<FFmpegLibrary> library = Load();
  return library.get();
}

std::string FFmpegLibrary::ErrorString(int error) const {
  char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
  if (av_strerror(error, buffer, sizeof(buffer)) < 0) {
    return "error " + std::to_string(error);
  }
  return buffer;
}

}  // namespace livekit_ffi

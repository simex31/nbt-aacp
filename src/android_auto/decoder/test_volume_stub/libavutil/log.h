/* BimmerConnect Lite: FFmpeg's log calls of nbt_decoder.c (PR 205) for the host test, which needs no libavutil */
#ifndef TEST_VOLUME_STUB_LOG_H
#define TEST_VOLUME_STUB_LOG_H
#include <stdarg.h>
enum { AV_LOG_QUIET = -8, AV_LOG_ERROR = 16 };
static inline int av_log_get_level(void) { return AV_LOG_ERROR; }
static inline void av_log_set_level(int level) { (void)level; }
static inline void av_log_set_callback(void (*cb)(void*, int, const char*, va_list)) { (void)cb; }
#endif

// SPDX-License-Identifier: MIT
/*
 * Stub for the iPod's PowerVR MBX GPU layer. On the YT3-850F the launcher
 * renders in software through LVGL's Wayland driver, so none of the MBX 2D/3D
 * engine, KMS planes or external-overlay machinery exists. Every entry point
 * here returns the "not available / CPU path" answer, which is exactly what the
 * portable UI already handles (it was written to fall back when the GPU is
 * absent). Video embedding (mbx_gpu_set_transparent / ext-overlay) is replaced
 * separately by an mpv Wayland surface; here it is a no-op.
 */
#include "mbx_gpu.h"

#ifdef N72_DEBUG
struct mbx_gpu_stats mbx_gpu_stats;
bool mbx_gpu_timing;
#endif

lv_display_t *mbx_gpu_display_create(bool shell_layer) { (void)shell_layer; return NULL; }
lv_draw_buf_t *mbx_gpu_grab_screen(void) { return NULL; }
const uint8_t *mbx_gpu_front(uint32_t *stride) { if (stride) *stride = 0; return NULL; }
const uint8_t *mbx_gpu_scan(int i, int *is_front) { (void)i; if (is_front) *is_front = 0; return NULL; }
bool mbx_gpu_frame_waiting(void) { return false; }
int mbx_gpu_notify_fd(void) { return -1; }
lv_draw_buf_t *mbx_gpu_flatten(const lv_draw_buf_t *src, lv_color_t bg) { (void)src; (void)bg; return NULL; }
void mbx_gpu_set_transparent(bool on) { (void)on; }
void mbx_gpu_handoff(void) { }
bool mbx_gpu_on_shell_layer(void) { return false; }
bool mbx_gpu_set_rotation(int deg) { (void)deg; return false; }
bool mbx_gpu_gamma_supported(void) { return false; }
bool mbx_gpu_set_warmth(int pct) { (void)pct; return false; }
bool mbx_gpu_draws_direct(void) { return true; }
lv_draw_buf_t *mbx_gpu_turn_buf(const lv_draw_buf_t *src, int deg) { (void)src; (void)deg; return NULL; }
void mbx_gpu_premultiply_buf(lv_draw_buf_t *b) { (void)b; }
void mbx_gpu_set_layer_enabled(bool on) { (void)on; }
void mbx_gpu_suspend(void) { }
void mbx_gpu_resume(void) { }
bool mbx_gpu_is_suspended(void) { return false; }
bool mbx_gpu_sync_ext_overlay(void) { return false; }
void mbx_gpu_clear_ext_overlay(void) { }
bool mbx_gpu_ext_overlay_active(void) { return false; }
bool mbx_gpu_hw_slide_begin(const lv_draw_buf_t *pic, int32_t x, int32_t init_y,
                            void *owner, mbx_hw_slide_abort_cb abort_cb)
{ (void)pic; (void)x; (void)init_y; (void)owner; (void)abort_cb; return false; }
void mbx_gpu_hw_slide_move(int32_t y) { (void)y; }
void mbx_gpu_hw_slide_end(bool keep_visible) { (void)keep_visible; }
void mbx_gpu_hw_slide_abort(void *except_owner) { (void)except_owner; }
void mbx_gpu_image_dsc_scaled(lv_draw_image_dsc_t *d) { (void)d; }
void mbx_gpu_wait_ta(void) { }

/*
 * n72-launcher PoC: minimal LVGL-on-Wayland app for the YT3-850F.
 * Proves the armv7-musl + LVGL Wayland(SHM) + sway + touch pipeline and lets us
 * read real frame times at 1280x800 before porting the full n72-ui on top.
 *
 * Draws a dark home-like screen: a clock card, a 3x2 grid of big rounded tiles,
 * and a live FPS/frame-time readout that updates each second. Tapping a tile
 * flips its colour so we can see touch latency.
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include "lvgl/lvgl.h"
#include "lvgl/src/drivers/wayland/lv_wayland.h"

static uint32_t frames = 0;
static lv_obj_t *fps_label;

/* LVGL calls this around each render; count frames for a rough fps. */
static void on_render_ready(lv_event_t *e)
{
    (void)e;
    frames++;
}

static void fps_timer(lv_timer_t *t)
{
    (void)t;
    static uint32_t last_ms = 0;
    uint32_t now = lv_tick_get();
    uint32_t dt = now - last_ms;
    if (dt == 0) dt = 1;
    float fps = frames * 1000.0f / dt;
    lv_label_set_text_fmt(fps_label, "%d x %d  |  %.1f fps (%u frames / %u ms)",
                          (int)LV_HOR_RES, (int)LV_VER_RES, fps, frames, dt);
    frames = 0;
    last_ms = now;
}

/* A big translucent panel that slides up and down forever, to benchmark the
 * large-area software blending the quick-settings shade will need. */
static void anim_y_cb(void *obj, int32_t y)
{
    lv_obj_set_y((lv_obj_t *)obj, y);
}

static void tile_clicked(lv_event_t *e)
{
    lv_obj_t *tile = lv_event_get_target(e);
    static const uint32_t palette[] = {0x7C5CFF, 0x1D9E75, 0xD85A30, 0xD4537E, 0x378ADD, 0xBA7517};
    uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);
    /* toggle between the tile's base colour and white-ish on tap */
    lv_color_t cur = lv_obj_get_style_bg_color(tile, 0);
    lv_color_t base = lv_color_hex(palette[idx % 6]);
    if (lv_color_to_u32(cur) == lv_color_to_u32(base))
        lv_obj_set_style_bg_color(tile, lv_color_hex(0xEFEFEF), 0);
    else
        lv_obj_set_style_bg_color(tile, base, 0);
}

static void build_ui(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x101418), 0);
    lv_obj_set_style_pad_all(scr, 24, 0);

    /* Clock / title card across the top */
    lv_obj_t *card = lv_obj_create(scr);
    lv_obj_set_size(card, LV_PCT(100), 150);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x1C2230), 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_radius(card, 24, 0);
    lv_obj_t *title = lv_label_create(card);
    lv_label_set_text(title, "n72-launcher  \xC2\xB7  Wayland PoC");
    lv_obj_set_style_text_color(title, lv_color_hex(0xEDEDED), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 8, -18);
    fps_label = lv_label_create(card);
    lv_obj_set_style_text_color(fps_label, lv_color_hex(0x9AA6B2), 0);
    lv_obj_set_style_text_font(fps_label, &lv_font_montserrat_16, 0);
    lv_obj_align(fps_label, LV_ALIGN_LEFT_MID, 8, 24);
    lv_label_set_text(fps_label, "measuring...");

    /* 3x2 grid of big tiles */
    static const char *names[] = {"Browser", "YT Player", "Camera", "Music", "Files", "Settings"};
    static const uint32_t cols[] = {0x7C5CFF, 0x1D9E75, 0xD85A30, 0xD4537E, 0x378ADD, 0xBA7517};
    lv_obj_t *grid = lv_obj_create(scr);
    lv_obj_set_size(grid, LV_PCT(100), 520);
    lv_obj_align(grid, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_opa(grid, 0, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER);

    for (uintptr_t i = 0; i < 6; i++) {
        lv_obj_t *tile = lv_obj_create(grid);
        lv_obj_set_size(tile, 360, 230);
        lv_obj_set_style_bg_color(tile, lv_color_hex(cols[i]), 0);
        lv_obj_set_style_border_width(tile, 0, 0);
        lv_obj_set_style_radius(tile, 28, 0);
        lv_obj_add_event_cb(tile, tile_clicked, LV_EVENT_CLICKED, (void *)i);
        lv_obj_t *l = lv_label_create(tile);
        lv_label_set_text(l, names[i]);
        lv_obj_set_style_text_color(l, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_28, 0);
        lv_obj_align(l, LV_ALIGN_BOTTOM_LEFT, 6, -6);
    }
}

int main(void)
{
    lv_init();

    /* Create the Wayland window at the tablet's landscape size. */
    lv_display_t *disp = lv_wayland_window_create(1280, 800, "n72-launcher", NULL);
    if (!disp) {
        fprintf(stderr, "n72-poc: could not create Wayland window (is a compositor running?)\n");
        return 1;
    }
    lv_wayland_window_set_fullscreen(disp, true);

    lv_display_add_event_cb(disp, on_render_ready, LV_EVENT_RENDER_READY, NULL);
    build_ui();

    /* Benchmark panel: ~half-screen, translucent, sliding vertically forever.
     * This forces a large blended area to be recomposited every frame so the
     * fps readout reflects real animation throughput, not a static screen. */
    lv_obj_t *bench = lv_obj_create(lv_screen_active());
    lv_obj_set_size(bench, LV_PCT(70), 360);
    lv_obj_set_style_bg_color(bench, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(bench, LV_OPA_40, 0);
    lv_obj_set_style_border_width(bench, 0, 0);
    lv_obj_set_style_radius(bench, 28, 0);
    lv_obj_set_x(bench, 40);
    lv_obj_remove_flag(bench, LV_OBJ_FLAG_CLICKABLE);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, bench);
    lv_anim_set_values(&a, 170, 440);
    lv_anim_set_duration(&a, 900);
    lv_anim_set_playback_duration(&a, 900);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_exec_cb(&a, anim_y_cb);
    lv_anim_start(&a);

    lv_timer_create(fps_timer, 1000, NULL);

    /* lv_wayland_timer_handler() runs LVGL's timers and flushes Wayland; poll the
     * compositor fd between runs so touch is handled promptly without busy-spinning. */
    while (lv_wayland_window_is_open(disp)) {
        lv_wayland_timer_handler();
        usleep(5000);
    }
    return 0;
}

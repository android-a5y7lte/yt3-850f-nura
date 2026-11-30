// SPDX-License-Identifier: MIT
/* n72-ui's user interface (see ui_m3.c): paint.
 *
 * A small finger-painting app: a canvas, a colour row (nine colours plus a
 * rainbow mode and an eraser), three brush sizes, Save (a PNG in ~/Pictures)
 * and Open (a gallery of the saved pictures, to carry one back onto the
 * canvas and keep drawing). Clear and the back arrow sit in the top bar.
 */
#include "ui_m3_priv.h"
#include "mbx_gpu.h"
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include "lvgl/src/libs/lodepng/lodepng.h"

/* -------------------------------------------------------------- paint */

static lv_obj_t *paint_canvas;
static lv_obj_t *paint_toast;
static lv_obj_t *paint_sw_sel;		/* the chosen colour swatch (its ring) */
static lv_obj_t *paint_size_btn[3];
static lv_draw_buf_t *paint_buf;
static lv_point_t paint_last;
static bool paint_down;
static uint32_t paint_hue;

/* the brush */
static bool paint_auto = true;		/* rainbow: a new colour each stroke */
static bool paint_erase;
static lv_color_t paint_color;
static int paint_width = 10;
static const int paint_sizes[3] = { 5, 10, 18 };

#define PAINT_BAR_H	56		/* the colour/size/save row at the bottom */
#define PAINT_GAP	8
#define PAINT_W (W - 2 * STATUS_PAD)
#define PAINT_H (H - 56 - 16 - PAINT_BAR_H - PAINT_GAP)

#define PAINT_DIR_ENV	(getenv("HOME") && *getenv("HOME") ? getenv("HOME") : "/root")

/* the swatches: hue, or a special mode */
enum { SW_AUTO = -1, SW_ERASE = -2 };
static const int paint_swatches[] = {
	SW_AUTO, 0, 28, 50, 130, 175, 210, 265, 320, SW_ERASE,
};
#define PAINT_NSW ((int)(sizeof(paint_swatches) / sizeof(paint_swatches[0])))

static lv_color_t paint_swatch_color(int sw)
{
	if (sw == SW_ERASE)
		return M.surface_c;
	if (sw == SW_AUTO)
		return tone(265, 80, conf.dark ? 65 : 52);	/* a stand-in tint */
	return tone((uint16_t)sw, 80, conf.dark ? 66 : 50);
}

static void paint_clear(void)
{
	mbx_gpu_wait_ta();
	lv_canvas_fill_bg(paint_canvas, M.surface_c, LV_OPA_COVER);
	lv_draw_buf_flush_cache(paint_buf, NULL);
	lv_obj_invalidate(paint_canvas);
}

static void paint_event(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_indev_active();
	lv_draw_line_dsc_t d;
	lv_layer_t layer;
	lv_area_t a, dirty, scr_dirty;
	lv_point_t p;
	int32_t pad;

	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		paint_down = false;
		return;
	}
	if (!indev || !paint_buf || (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING))
		return;
	lv_indev_get_point(indev, &p);
	lv_obj_get_coords(paint_canvas, &a);
	p.x -= a.x1;
	p.y -= a.y1;
	if (code == LV_EVENT_PRESSED || !paint_down) {
		paint_last = p;
		paint_down = true;
		if (paint_auto && !paint_erase)
			paint_hue = (paint_hue + 47) % 360;
	}
	lv_draw_line_dsc_init(&d);
	if (paint_erase)
		d.color = M.surface_c;
	else if (paint_auto)
		d.color = tone(paint_hue, 75, conf.dark ? 70 : 50);
	else
		d.color = paint_color;
	d.width = paint_width;
	d.round_start = 1;
	d.round_end = 1;
	d.p1.x = paint_last.x;
	d.p1.y = paint_last.y;
	d.p2.x = p.x;
	d.p2.y = p.y;
	pad = d.width / 2 + 2;
	dirty.x1 = LV_MAX(0, LV_MIN(paint_last.x, p.x) - pad);
	dirty.y1 = LV_MAX(0, LV_MIN(paint_last.y, p.y) - pad);
	dirty.x2 = LV_MIN((int32_t)paint_buf->header.w - 1, LV_MAX(paint_last.x, p.x) + pad);
	dirty.y2 = LV_MIN((int32_t)paint_buf->header.h - 1, LV_MAX(paint_last.y, p.y) + pad);
	paint_last = p;
	if (dirty.x1 > dirty.x2 || dirty.y1 > dirty.y2)
		return;

	mbx_gpu_wait_ta();
	lv_canvas_init_layer(paint_canvas, &layer);
	layer._clip_area = dirty;
	layer.phy_clip_area = dirty;
	lv_draw_line(&layer, &d);
	while (layer.draw_task_head) {
		lv_draw_dispatch_wait_for_request();
		if (!lv_draw_dispatch_layer(lv_obj_get_display(paint_canvas), &layer)) {
			lv_draw_wait_for_finish();
			lv_draw_dispatch_request();
		}
	}
	lv_draw_buf_flush_cache(paint_buf, &dirty);
	scr_dirty = dirty;
	lv_area_move(&scr_dirty, a.x1, a.y1);
	lv_obj_invalidate_area(paint_canvas, &scr_dirty);
}

/* a short message over the canvas, gone in two seconds */
static void paint_toast_hide(lv_timer_t *t)
{
	LV_UNUSED(t);
	if (paint_toast)
		lv_obj_add_flag(paint_toast, LV_OBJ_FLAG_HIDDEN);
}

static void paint_say(const char *msg)
{
	if (!paint_toast)
		return;
	lv_label_set_text(lv_obj_get_child(paint_toast, 0), msg);
	lv_obj_remove_flag(paint_toast, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_foreground(paint_toast);
	lv_timer_t *tm = lv_timer_create(paint_toast_hide, 2000, NULL);
	lv_timer_set_repeat_count(tm, 1);
}

/* ------------------------------------------------------------- saving */

/* the canvas (XRGB8888) as a PNG in ~/Pictures; 0 on success */
static int paint_save(char *name_out, size_t name_len)
{
	int w = paint_buf->header.w, h = paint_buf->header.h, x, y;
	uint32_t stride = paint_buf->header.stride;
	uint8_t *rgb, *src;
	char dir[256], path[384];
	const char *home = PAINT_DIR_ENV;
	struct tm tm;
	time_t t;
	unsigned err;

	rgb = malloc((size_t)w * h * 3);
	if (!rgb)
		return -1;
	for (y = 0; y < h; y++) {
		src = paint_buf->data + (size_t)y * stride;
		for (x = 0; x < w; x++) {
			rgb[((size_t)y * w + x) * 3 + 0] = src[x * 4 + 2];	/* R */
			rgb[((size_t)y * w + x) * 3 + 1] = src[x * 4 + 1];	/* G */
			rgb[((size_t)y * w + x) * 3 + 2] = src[x * 4 + 0];	/* B */
		}
	}
	snprintf(dir, sizeof(dir), "%s/Pictures", home);
	mkdir(dir, 0755);
	t = time(NULL);
	localtime_r(&t, &tm);
	snprintf(path, sizeof(path), "%s/paint-%04d%02d%02d-%02d%02d%02d.png", dir,
		 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
	{
		uint8_t *png = NULL;
		size_t png_n = 0;
		FILE *f;
		err = lodepng_encode24(&png, &png_n, rgb, w, h);
		free(rgb);
		if (err || !png) {
			free(png);
			return -1;
		}
		f = fopen(path, "wb");
		if (!f) {
			free(png);
			return -1;
		}
		if (fwrite(png, 1, png_n, f) != png_n)
			err = 1;
		fclose(f);
		free(png);
	}
	if (!err && name_out)
		snprintf(name_out, name_len, "%s", strrchr(path, '/') + 1);
	return err ? -1 : 0;
}

static void paint_save_cb(lv_event_t *e)
{
	char name[64];
	LV_UNUSED(e);
	if (!paint_buf)
		return;
	if (!paint_save(name, sizeof(name)))
		paint_say("Saved to Pictures");
	else
		paint_say("Could not save");
}

/* a saved PNG, scaled to fit the canvas (centred, over the current bg) */
static int paint_load(const char *path)
{
	unsigned char *img = NULL, *file = NULL;
	unsigned iw = 0, ih = 0, err;
	int cw = paint_buf->header.w, ch = paint_buf->header.h, x, y;
	uint32_t stride = paint_buf->header.stride;
	int dw, dh, ox, oy;
	long fn = 0;
	FILE *f = fopen(path, "rb");

	if (!f)
		return -1;
	fseek(f, 0, SEEK_END);
	fn = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (fn > 0 && fn < 32 * 1024 * 1024 && (file = malloc(fn))) {
		if (fread(file, 1, fn, f) != (size_t)fn) {
			free(file);
			file = NULL;
		}
	}
	fclose(f);
	if (!file)
		return -1;
	err = lodepng_decode24(&img, &iw, &ih, file, (size_t)fn);
	free(file);
	if (err || !img || !iw || !ih) {
		free(img);
		return -1;
	}
	/* contain: keep the picture's shape, fit it inside the canvas */
	if ((long)iw * ch > (long)ih * cw) {
		dw = cw;
		dh = (int)((long)ih * cw / iw);
	} else {
		dh = ch;
		dw = (int)((long)iw * ch / ih);
	}
	if (dw < 1) dw = 1;
	if (dh < 1) dh = 1;
	ox = (cw - dw) / 2;
	oy = (ch - dh) / 2;

	mbx_gpu_wait_ta();
	lv_canvas_fill_bg(paint_canvas, M.surface_c, LV_OPA_COVER);
	for (y = 0; y < dh; y++) {
		uint8_t *dst = paint_buf->data + (size_t)(oy + y) * stride + (size_t)ox * 4;
		int sy = (int)((long)y * ih / dh);
		const unsigned char *srow = img + (size_t)sy * iw * 3;
		for (x = 0; x < dw; x++) {
			int sx = (int)((long)x * iw / dw);
			const unsigned char *s = srow + (size_t)sx * 3;
			dst[x * 4 + 0] = s[2];	/* B */
			dst[x * 4 + 1] = s[1];	/* G */
			dst[x * 4 + 2] = s[0];	/* R */
			dst[x * 4 + 3] = 0xff;
		}
	}
	free(img);
	lv_draw_buf_flush_cache(paint_buf, NULL);
	lv_obj_invalidate(paint_canvas);
	return 0;
}

/* --------------------------------------------------------- the gallery */

static void paint_open_pic_cb(lv_event_t *e)
{
	const char *path = lv_event_get_user_data(e);
	if (path && !paint_load(path))
		go_back();		/* back to the canvas, now holding the picture */
}

/* each row keeps its own path string; free it with the row */
static void paint_free_ud(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

static int paint_name_cmp(const void *a, const void *b)
{
	return strcmp(*(const char *const *)b, *(const char *const *)a);	/* newest first */
}

void open_paint(lv_event_t *e);

static void open_gallery(lv_event_t *e)
{
	char dir[256], path[384];
	const char *home = PAINT_DIR_ENV;
	char **names = NULL;
	int n = 0, cap = 0, i;
	lv_obj_t *scr, *body;
	DIR *d;
	struct dirent *de;

	LV_UNUSED(e);
	nav_mark(open_gallery, NULL);
	body = m3_page("Saved pictures", &scr);

	snprintf(dir, sizeof(dir), "%s/Pictures", home);
	if ((d = opendir(dir))) {
		while ((de = readdir(d))) {
			size_t l = strlen(de->d_name);
			if (l < 5 || strcasecmp(de->d_name + l - 4, ".png"))
				continue;
			if (n == cap) {
				char **g = realloc(names, (cap ? cap * 2 : 16) * sizeof(*g));
				if (!g)
					break;
				names = g;
				cap = cap ? cap * 2 : 16;
			}
			names[n++] = strdup(de->d_name);
		}
		closedir(d);
	}
	if (!n) {
		m3_label(body, "No saved pictures yet. Draw something, then Save.",
			 &lv_font_montserrat_16, M.on_surface_v);
		push(scr);
		free(names);
		return;
	}
	qsort(names, n, sizeof(*names), paint_name_cmp);
	for (i = 0; i < n; i++) {
		lv_obj_t *row;
		char *p;
		snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
		p = strdup(path);
		row = m3_row(body, LV_SYMBOL_IMAGE, names[i], NULL, paint_open_pic_cb, p, NULL);
		if (row)
			lv_obj_add_event_cb(row, paint_free_ud, LV_EVENT_DELETE, p);
		else
			free(p);
		free(names[i]);
	}
	free(names);
	push(scr);
}

/* --------------------------------------------------------- the toolbar */

static void paint_swatch_cb(lv_event_t *e)
{
	lv_obj_t *sw = lv_event_get_target(e);
	int which = (int)(intptr_t)lv_event_get_user_data(e);

	paint_erase = (paint_swatches[which] == SW_ERASE);
	paint_auto = (paint_swatches[which] == SW_AUTO);
	if (!paint_erase && !paint_auto)
		paint_color = tone((uint16_t)paint_swatches[which], 75, conf.dark ? 70 : 50);
	if (paint_sw_sel)
		lv_obj_set_style_border_width(paint_sw_sel, 0, 0);
	paint_sw_sel = sw;
	lv_obj_set_style_border_width(sw, 3, 0);
	lv_obj_set_style_border_color(sw, M.on_surface, 0);
}

static void paint_size_cb(lv_event_t *e)
{
	int i = (int)(intptr_t)lv_event_get_user_data(e);
	paint_width = paint_sizes[i];
	for (int k = 0; k < 3; k++)
		lv_obj_set_style_bg_color(paint_size_btn[k],
					  k == i ? M.primary_c : M.surface_c_high, 0);
}

static void paint_clear_cb(lv_event_t *e)
{
	LV_UNUSED(e);
	if (paint_buf)
		paint_clear();
}

static void paint_delete_cb(lv_event_t *e)
{
	LV_UNUSED(e);
	paint_sw_sel = NULL;
	paint_toast = NULL;
	if (paint_buf) {
		lv_image_cache_drop(paint_buf);
		lv_draw_buf_destroy(paint_buf);
		paint_buf = NULL;
	}
}

void open_paint(lv_event_t *e)
{
	nav_mark(open_paint, NULL);
	lv_obj_t *scr, *body, *btn, *bar;
	int i;

	LV_UNUSED(e);
	body = m3_page("Paint", &scr);
	lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);

	paint_buf = lv_draw_buf_create(PAINT_W, PAINT_H, LV_COLOR_FORMAT_XRGB8888, 0);
	if (!paint_buf) {
		lv_obj_delete(scr);
		return;
	}
	paint_canvas = lv_canvas_create(body);
	obj_track(&paint_canvas);
	lv_canvas_set_draw_buf(paint_canvas, paint_buf);
	lv_obj_align(paint_canvas, LV_ALIGN_TOP_MID, 0, 0);
	lv_obj_add_flag(paint_canvas, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_remove_flag(paint_canvas, LV_OBJ_FLAG_GESTURE_BUBBLE);
	lv_obj_add_event_cb(paint_canvas, paint_event, LV_EVENT_ALL, NULL);
	lv_obj_add_event_cb(scr, paint_delete_cb, LV_EVENT_DELETE, NULL);
	paint_clear();

	/* the transient "Saved" message, hidden until needed */
	paint_toast = m3_card(body, M.surface_c_highest);
	obj_track(&paint_toast);
	lv_obj_set_size(paint_toast, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_pad_all(paint_toast, 10, 0);
	lv_obj_align(paint_toast, LV_ALIGN_TOP_MID, 0, 16);
	lv_obj_center(m3_label(paint_toast, "", &lv_font_montserrat_16, M.on_surface));
	lv_obj_add_flag(paint_toast, LV_OBJ_FLAG_HIDDEN);

	/* the bottom toolbar: colours, brush sizes, Open and Save */
	bar = m3_card(body, M.surface_c_high);
	lv_obj_set_size(bar, PAINT_W, PAINT_BAR_H);
	lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(bar, 8, 0);
	lv_obj_set_style_pad_left(bar, 12, 0);
	lv_obj_set_style_pad_right(bar, 12, 0);
	lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

	/* colour swatches */
	for (i = 0; i < PAINT_NSW; i++) {
		lv_obj_t *sw = lv_button_create(bar);
		plain(sw);
		lv_obj_set_size(sw, 36, 36);
		lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(sw, paint_swatch_color(paint_swatches[i]), 0);
		if (paint_swatches[i] == SW_ERASE)
			lv_obj_center(m3_label(sw, LV_SYMBOL_CLOSE, &lv_font_montserrat_14,
					       M.on_surface_v));
		lv_obj_add_event_cb(sw, paint_swatch_cb, LV_EVENT_CLICKED,
				    (void *)(intptr_t)i);
		if (paint_swatches[i] == SW_AUTO) {	/* the default */
			paint_sw_sel = sw;
			lv_obj_set_style_border_width(sw, 3, 0);
			lv_obj_set_style_border_color(sw, M.on_surface, 0);
		}
	}

	/* a small gap, then three brush sizes */
	for (i = 0; i < 3; i++) {
		lv_obj_t *b = lv_button_create(bar);
		lv_obj_t *dot;
		plain(b);
		lv_obj_set_size(b, 40, 40);
		lv_obj_set_style_radius(b, 12, 0);
		lv_obj_set_style_bg_color(b, i == 1 ? M.primary_c : M.surface_c_high, 0);
		paint_size_btn[i] = b;
		dot = lv_obj_create(b);
		plain(dot);
		lv_obj_set_size(dot, 6 + i * 7, 6 + i * 7);
		lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(dot, M.on_surface, 0);
		lv_obj_center(dot);
		lv_obj_add_event_cb(b, paint_size_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
	}

	/* Open (gallery) and Save, pushed to the right */
	btn = lv_button_create(bar);
	plain(btn);
	lv_obj_set_size(btn, 44, 40);
	lv_obj_set_style_radius(btn, 12, 0);
	lv_obj_set_style_bg_color(btn, M.secondary_c, 0);
	lv_obj_set_style_margin_left(btn, 12, 0);
	lv_obj_add_event_cb(btn, open_gallery, LV_EVENT_CLICKED, NULL);
	lv_obj_center(m3_label(btn, LV_SYMBOL_DIRECTORY, &lv_font_montserrat_16, M.on_secondary_c));

	btn = lv_button_create(bar);
	plain(btn);
	lv_obj_set_size(btn, 44, 40);
	lv_obj_set_style_radius(btn, 12, 0);
	lv_obj_set_style_bg_color(btn, M.primary_c, 0);
	lv_obj_add_event_cb(btn, paint_save_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_center(m3_label(btn, LV_SYMBOL_SAVE, &lv_font_montserrat_16, M.on_primary_c));

	paint_width = paint_sizes[1];
	paint_auto = true;
	paint_erase = false;

	/* clear: a tonal icon button at the right of the top bar */
	btn = lv_button_create(lv_obj_get_child(scr, 0));
	plain(btn);
	lv_obj_set_size(btn, 48, 40);
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(btn, M.secondary_c, 0);
	lv_obj_align(btn, LV_ALIGN_RIGHT_MID, -8, 0);
	lv_obj_add_event_cb(btn, paint_clear_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_center(m3_label(btn, LV_SYMBOL_TRASH, &lv_font_montserrat_16, M.on_secondary_c));
	push(scr);
}

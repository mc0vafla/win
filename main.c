#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <drm_fourcc.h>
#include <errno.h>
#include <linux/input-event-codes.h>
#include <malloc.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/edges.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>

#ifdef HAVE_GDK_PIXBUF
#include <gdk-pixbuf/gdk-pixbuf.h>
#endif
#ifdef HAVE_LIBPNG
#include <png.h>
#endif
#ifdef HAVE_PANGO
#include <cairo/cairo.h>
#include <pango/pangocairo.h>
#endif

#define WM_WORKER_THREADS 2
#define RESIZE_THROTTLE_MS 16
#define ANIM_TICK_MS 16
#define MAX_BINDS 64
#define MAX_WINDOW_RULES 32
#define MAX_AUTOSTART 32
#define MAX_OUTPUT_CFGS 16
#define MAX_SWITCHER_ITEMS 16
#define MAX_WORKSPACES 8
#define WS_DIVIDER_PX 24
#define MAX_LAUNCHER_APPS 512
#define LAUNCHER_MAX_VISIBLE 8
#define TILING_GAP 8
#define TILING_ACTIVE_BORDER_PX 2
#define BAR_H 28

#define DEFAULT_BORDER_PX 2
#define DEFAULT_TITLEBAR_H 0
#define SSD_BTN_SIZE 14
#define SSD_BTN_GAP 4
#define SSD_BTN_MARGIN 4
#define ICON_SIZE 40

enum cursor_mode {
	CURSOR_PASSTHROUGH,
	CURSOR_MOVE,
	CURSOR_RESIZE,
};

enum wm_task_type {
	TASK_SPAWN,
	TASK_WRITE_FILE,
	TASK_SCAN_APPS,
	TASK_POLL_VOL,
};

enum bind_action {
	ACT_NONE = 0,
	ACT_SPAWN,
	ACT_CLOSE,
	ACT_MAXIMIZE,
	ACT_MINIMIZE,
	ACT_NEXT_WINDOW,
	ACT_TOGGLE_TILING,
	ACT_FOCUS_COL_LEFT,
	ACT_FOCUS_COL_RIGHT,
	ACT_MOVE_COL_LEFT,
	ACT_MOVE_COL_RIGHT,
	ACT_COL_WIDTH_DEC,
	ACT_COL_WIDTH_INC,
	ACT_COL_WIDTH_FULL,
	ACT_CENTER_WINDOW,
	ACT_FOCUS_MONITOR_LEFT,
	ACT_FOCUS_MONITOR_RIGHT,
	ACT_MOVE_MONITOR_LEFT,
	ACT_MOVE_MONITOR_RIGHT,
	ACT_TOGGLE_LAUNCHER,
	ACT_TOGGLE_OVERVIEW,
	ACT_SCREENSHOT,
	ACT_WS_UP,
	ACT_WS_DOWN,
	ACT_MOVE_WS_UP,
	ACT_MOVE_WS_DOWN,
	ACT_RELOAD,
	ACT_EXIT,
};

enum anim_kind {
	ANIM_SPRING = 0,
	ANIM_EASE_OUT_QUAD,
};

struct wm_anim_spec {
	enum anim_kind kind;
	double damping_ratio;
	double stiffness;
	double epsilon;
	int duration_ms;
};

struct wm_animations_cfg {
	struct wm_anim_spec screenshot_ui_open;
	struct wm_anim_spec workspace_switch;
	struct wm_anim_spec window_open;
	struct wm_anim_spec window_close;
	struct wm_anim_spec horizontal_view_movement;
	struct wm_anim_spec window_movement;
	struct wm_anim_spec window_resize;
	struct wm_anim_spec config_notification_open_close;
	struct wm_anim_spec overview_open_close;
};

struct wm_bind {
	uint32_t mods;
	bool uses_mod;
	xkb_keysym_t sym;
	enum bind_action action;
	char arg[256];
};

struct wm_output_cfg {
	char name[64];
	int w, h, refresh_mhz;
	float scale;
	enum wl_output_transform transform;
	char wallpaper[512];
	bool bar;
};

struct wm_window_rule {
	char app_id[128];
	char title[128];
	bool has_opacity;
	float opacity;
	int width;
	int height;
	int workspace;
	bool has_floating;
	bool floating;
	bool fullscreen;
};

struct wm_config {
	uint32_t mod_mask;
	uint32_t test_mod_mask;
	char renderer[32];
	int border_px;
	int titlebar_h;
	int corner_radius;
	float window_opacity;
	float inactive_opacity;
	float accent_color[4];
	float border_color[4];
	bool has_border_color;
	float inactive_border_color[4];
	float canvas_color[4];
	bool blur_wallpaper;
	bool blur_windows;
	int color_temp;
	int repeat_rate;
	int repeat_delay;
	char wallpaper[512];

	int output_w;
	int output_h;
	int output_refresh_mhz;
	float output_scale;
	enum wl_output_transform output_transform;
	bool output_bar;
	struct wm_output_cfg output_cfgs[MAX_OUTPUT_CFGS];
	int output_cfg_count;

	char autostart[MAX_AUTOSTART][256];
	int autostart_count;

	struct wm_bind binds[MAX_BINDS];
	int bind_count;

	struct wm_window_rule window_rules[MAX_WINDOW_RULES];
	int window_rule_count;

	struct wm_animations_cfg anims;
};

struct wm_task {
	enum wm_task_type type;
	char cmd[512];
	char *payload;
	struct wm_task *next;
};

struct wm_app_entry {
	char name[128];
	char exec[256];
	char icon[256];
	struct wlr_buffer *icon_buf;
};

struct wm_pixel_buffer {
	struct wlr_buffer base;
	uint8_t *data;
	int width;
	int height;
	size_t stride;
};

struct wm_server {
	struct wl_display *wl_display;
	struct wlr_backend *backend;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_scene *scene;
	struct wlr_scene_output_layout *scene_layout;
	struct wlr_scene_tree *bg_tree;

	struct wlr_xdg_shell *xdg_shell;
	struct wlr_xdg_decoration_manager_v1 *xdg_deco_mgr;
	struct wl_listener new_xdg_toplevel;
	struct wl_listener new_xdg_popup;
	struct wl_listener new_xdg_decoration;
	struct wl_list toplevels;
	struct wl_list tile_order;

	struct wlr_cursor *cursor;
	struct wlr_xcursor_manager *cursor_mgr;
	struct wl_listener cursor_motion;
	struct wl_listener cursor_motion_absolute;
	struct wl_listener cursor_button;
	struct wl_listener cursor_axis;
	struct wl_listener cursor_frame;

	struct wlr_seat *seat;
	struct wl_listener new_input;
	struct wl_listener request_cursor;
	struct wl_listener request_set_selection;
	struct wl_list keyboards;

	enum cursor_mode cursor_mode;
	struct wm_toplevel *grabbed_toplevel;
	double grab_x, grab_y;
	struct wlr_box grab_geobox;
	uint32_t resize_edges;

	struct wlr_scene_tree *resize_outline;
	struct wlr_scene_rect *resize_borders[4];
	struct wl_event_source *resize_timer;
	bool resize_timer_armed;
	bool resize_pending;
	int pending_resize_w;
	int pending_resize_h;
	int last_sent_w;
	int last_sent_h;
	int resize_anchor_right;
	int resize_anchor_bottom;

	struct wlr_scene_tree *switcher_tree;
	bool switcher_active;
	int switcher_index;
	double sw_anim_y, sw_target_y, sw_vel_y;
	bool sw_animating;
	bool overview_mode;
	bool ov_closing;
	bool screenshot_mode;
	bool ss_dragging;
	int ss_start_x, ss_start_y;
	int ss_sel_x, ss_sel_y, ss_sel_w, ss_sel_h;
	struct wlr_scene_tree *ss_tree;
	struct wlr_scene_rect *ss_dim[4];
	struct wlr_scene_rect *ss_bdr[4];
	bool ov_animating_scale;
	double ov_cur_scale, ov_vel_scale, ov_last_scale;
	double ov_alpha, ov_vel_alpha;
	struct wlr_scene_rect *ov_bg_rect;
	struct wlr_scene_rect *ov_ws_bdr_rect;
	struct wlr_scene_rect *ov_ws_bg_rects[MAX_WORKSPACES];
	struct wlr_scene_rect *sw_bdr_rect;
	struct wlr_scene_rect *sw_bg_rect;
	struct wlr_scene_rect *sw_hl_rect;
	double ln_alpha, ln_vel_alpha;
	bool ln_animating_alpha;
	bool ln_closing;
	double sw_alpha, sw_vel_alpha;
	bool sw_animating_alpha;
	bool sw_closing;
	struct wlr_buffer *corner_arc_active;
	struct wlr_buffer *corner_arc_inactive;
	int corner_arc_r;
	int corner_arc_bpx;
	struct wlr_scene_tree *overview_tree;
	double ov_scale;
	int ov_start_x, ov_start_y, ov_ws_w, ov_ws_h, ov_ws_gap, ov_ws_count;
	struct wm_output *ov_output;

	struct wlr_scene_tree *launcher_tree;
	bool launcher_active;
	double ln_anim_y, ln_target_y, ln_vel_y;
	bool ln_animating;
	char launcher_query[128];
	int launcher_sel;
	int launcher_scroll;
	struct wm_app_entry apps[MAX_LAUNCHER_APPS];
	int app_count;
	bool apps_scanned;
	bool apps_loaded;
	struct wl_event_source *ln_repeat_timer;
	uint32_t ln_repeat_keycode;
	struct wm_keyboard *ln_repeat_kb;

	bool tiling_mode;
	struct wl_event_source *anim_timer;
	bool anim_running;
	struct timespec last_anim_time;

	struct wlr_output_layout *output_layout;
	struct wl_list outputs;
	struct wl_listener new_output;
	struct wlr_output_manager_v1 *output_mgr;
	struct wl_listener output_mgr_apply;
	struct wl_listener output_mgr_test;

	bool test_mode;
	uint32_t mod_mask;
	struct wm_config cfg;

	pthread_t workers[WM_WORKER_THREADS];
	pthread_mutex_t queue_mutex;
	pthread_cond_t queue_cond;
	struct wm_task *task_head;
	struct wm_task *task_tail;
	bool workers_stop;
	int notify_fd;
	struct wl_event_source *notify_source;
	int inotify_fd;
	struct wl_event_source *inotify_source;
	int ipc_fd;
	struct wl_event_source *ipc_source;
	char ipc_path[108];
	struct wl_event_source *bar_timer;
	int bar_vol;
	int bar_tick;
};

struct wm_output {
	struct wl_list link;
	struct wm_server *server;
	struct wlr_output *wlr_output;
	struct wl_listener frame;
	struct wl_listener request_state;
	struct wl_listener destroy;

	double scroll_x;
	double target_scroll_x;
	double scroll_vx;
	bool scroll_animating;
	int active_ws;
	double ws_scroll_x[MAX_WORKSPACES];
	double ws_scroll_y;
	double target_ws_scroll_y;
	double ws_scroll_vy;
	bool ws_scroll_animating;
	struct wlr_scene_tree *ws_canvas_tree;
	struct wlr_scene_buffer *ws_bg_nodes[MAX_WORKSPACES];
	struct wlr_buffer *wp_buf;
	struct wlr_scene_buffer *bg_node;
	bool bar_enabled;
	struct wlr_scene_buffer *bar_node;
	struct wlr_scene_rect *warmth_rect;
};

struct wm_toplevel {
	struct wl_list link;
	struct wl_list tile_link;
	struct wm_server *server;
	struct wm_output *output;
	struct wlr_xdg_toplevel *xdg_toplevel;
	struct wlr_scene_tree *scene_tree;
	struct wlr_scene_tree *content_tree;

	struct wlr_scene_rect *border_top;
	struct wlr_scene_rect *border_bottom;
	struct wlr_scene_rect *border_left;
	struct wlr_scene_rect *border_right;
	struct wlr_scene_buffer *border_corners[4];
	struct wlr_scene_rect *titlebar_bg;
	struct wlr_scene_rect *titlebar_side_l;
	struct wlr_scene_rect *titlebar_side_r;

	struct wlr_scene_rect *btn_min_bar;
	struct wlr_scene_rect *btn_max_edges[4];
	struct wlr_scene_rect *btn_close_dots[10];

	struct wlr_buffer *icon_buf;
	char cached_app_id[128];

	double anim_x, anim_y;
	double target_x, target_y;
	double vel_x, vel_y;
	bool animating_pos;
	bool hiding_after_anim;
	struct wm_anim_spec pos_anim_spec;
	double anim_alpha, target_alpha, vel_alpha;
	bool animating_alpha;

	int frame_w;
	int frame_h;
	int tile_width;
	int workspace;
	bool active;
	bool minimized;
	bool maximized;
	bool closing;
	bool force_floating;
	float rule_opacity;
	struct wlr_box saved_geo;
	struct wlr_box pre_tile_geo;
	bool has_pre_tile_geo;

	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener commit;
	struct wl_listener destroy;
	struct wl_listener request_move;
	struct wl_listener request_resize;
	struct wl_listener request_maximize;
	struct wl_listener request_fullscreen;
};

struct wm_decoration {
	struct wlr_xdg_toplevel_decoration_v1 *deco;
	struct wl_listener request_mode;
	struct wl_listener destroy;
};

struct wm_popup {
	struct wlr_xdg_popup *xdg_popup;
	struct wl_listener commit;
	struct wl_listener destroy;
};

struct wm_keyboard {
	struct wl_list link;
	struct wm_server *server;
	struct wlr_keyboard *wlr_keyboard;
	struct wl_listener modifiers;
	struct wl_listener key;
	struct wl_listener destroy;
};

static const float COL_BORDER_ACTIVE[4]   = {0.72f, 0.72f, 0.70f, 0.36f};
static const float COL_TITLE_ACTIVE[4]    = {0.13f, 0.13f, 0.14f, 0.78f};
static const float COL_TITLE_INACTIVE[4]  = {0.10f, 0.10f, 0.11f, 0.68f};
static const float COL_ICON[4]            = {0.72f, 0.72f, 0.72f, 1.00f};
static const float COL_ICON_CLOSE[4]      = {0.82f, 0.45f, 0.45f, 1.00f};

static const float COL_SW_BG[4]           = {0.10f, 0.10f, 0.10f, 0.92f};
static const float COL_SW_BORDER[4]       = {0.42f, 0.42f, 0.42f, 0.95f};
static const float COL_SW_SEL[4]          = {0.35f, 0.50f, 0.65f, 0.95f};
static const float COL_SW_FALLBACK[4]     = {0.25f, 0.25f, 0.25f, 1.00f};
static const float COL_SW_MIN_DOT[4]      = {0.80f, 0.68f, 0.35f, 1.00f};

static void pixel_buffer_destroy(struct wlr_buffer *wlr_buf) {
	struct wm_pixel_buffer *buf = wl_container_of(wlr_buf, buf, base);
	free(buf->data);
	free(buf);
}

static bool pixel_buffer_begin_data_ptr_access(
	struct wlr_buffer *wlr_buf,
	uint32_t flags,
	void **data,
	uint32_t *format,
	size_t *stride
) {
	(void)flags;
	struct wm_pixel_buffer *buf = wl_container_of(wlr_buf, buf, base);
	*data = buf->data;
	*format = DRM_FORMAT_ARGB8888;
	*stride = buf->stride;
	return true;
}

static void pixel_buffer_end_data_ptr_access(struct wlr_buffer *wlr_buf) {
	(void)wlr_buf;
}

static const struct wlr_buffer_impl pixel_buffer_impl = {
	.destroy = pixel_buffer_destroy,
	.begin_data_ptr_access = pixel_buffer_begin_data_ptr_access,
	.end_data_ptr_access = pixel_buffer_end_data_ptr_access,
};

static char *trim_str(char *s) {
	while (*s && isspace((unsigned char)*s)) s++;
	size_t len = strlen(s);
	while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
	return s;
}

#ifdef HAVE_GDK_PIXBUF
static struct wlr_buffer *load_image_via_pixbuf(const char *path) {
	GError *err = NULL;
	GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(
		path,
		ICON_SIZE,
		ICON_SIZE,
		TRUE,
		&err
	);
	if (!pb) {
		wlr_log(WLR_ERROR, "gdk_pixbuf failed on '%s': %s", path, err ? err->message : "unknown");
		if (err) g_error_free(err);
		return NULL;
	}
	if (!gdk_pixbuf_get_has_alpha(pb)) {
		GdkPixbuf *alpha = gdk_pixbuf_add_alpha(pb, FALSE, 0, 0, 0);
		g_object_unref(pb);
		pb = alpha;
	}
	int w = gdk_pixbuf_get_width(pb);
	int h = gdk_pixbuf_get_height(pb);
	int rowstride = gdk_pixbuf_get_rowstride(pb);
	const guchar *pixels = gdk_pixbuf_get_pixels(pb);

	size_t stride = (size_t)w * 4;
	uint8_t *argb = malloc(stride * (size_t)h);
	if (!argb) {
		g_object_unref(pb);
		return NULL;
	}
	for (int y = 0; y < h; y++) {
		const guchar *row = pixels + y * rowstride;
		for (int x = 0; x < w; x++) {
			uint8_t r = row[x * 4 + 0];
			uint8_t g = row[x * 4 + 1];
			uint8_t b = row[x * 4 + 2];
			uint8_t a = row[x * 4 + 3];
			argb[(size_t)y * stride + x * 4 + 0] = (uint8_t)((b * a) / 255);
			argb[(size_t)y * stride + x * 4 + 1] = (uint8_t)((g * a) / 255);
			argb[(size_t)y * stride + x * 4 + 2] = (uint8_t)((r * a) / 255);
			argb[(size_t)y * stride + x * 4 + 3] = a;
		}
	}
	g_object_unref(pb);

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	if (!buf) {
		free(argb);
		return NULL;
	}
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = argb;
	buf->width = w;
	buf->height = h;
	buf->stride = stride;
	return &buf->base;
}
#endif

#ifdef HAVE_LIBPNG
static struct wlr_buffer *load_png_from_fp(FILE *fp) {
	uint8_t header[8];
	if (fread(header, 1, 8, fp) != 8 || png_sig_cmp(header, 0, 8)) {
		return NULL;
	}
	png_structp png =
		png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if (!png) {
		return NULL;
	}
	png_infop info = png_create_info_struct(png);
	if (!info) {
		png_destroy_read_struct(&png, NULL, NULL);
		return NULL;
	}
	if (setjmp(png_jmpbuf(png))) {
		png_destroy_read_struct(&png, &info, NULL);
		return NULL;
	}
	png_init_io(png, fp);
	png_set_sig_bytes(png, 8);
	png_read_info(png, info);

	int width = (int)png_get_image_width(png, info);
	int height = (int)png_get_image_height(png, info);
	png_byte color_type = png_get_color_type(png, info);
	png_byte bit_depth = png_get_bit_depth(png, info);

	if (bit_depth == 16) png_set_strip_16(png);
	if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
	if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
		png_set_expand_gray_1_2_4_to_8(png);
	if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
	if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY ||
	    color_type == PNG_COLOR_TYPE_PALETTE)
		png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
	if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
		png_set_gray_to_rgb(png);
	png_read_update_info(png, info);

	size_t stride = (size_t)width * 4;
	uint8_t *rgba = malloc(stride * (size_t)height);
	png_bytep *rows = malloc(sizeof(png_bytep) * (size_t)height);
	if (!rgba || !rows) {
		free(rgba);
		free(rows);
		png_destroy_read_struct(&png, &info, NULL);
		return NULL;
	}
	for (int y = 0; y < height; y++) rows[y] = rgba + (size_t)y * stride;
	png_read_image(png, rows);
	free(rows);
	png_destroy_read_struct(&png, &info, NULL);

	for (int i = 0; i < width * height; i++) {
		uint8_t r = rgba[i * 4 + 0];
		uint8_t g = rgba[i * 4 + 1];
		uint8_t b = rgba[i * 4 + 2];
		uint8_t a = rgba[i * 4 + 3];
		rgba[i * 4 + 0] = (uint8_t)((b * a) / 255);
		rgba[i * 4 + 1] = (uint8_t)((g * a) / 255);
		rgba[i * 4 + 2] = (uint8_t)((r * a) / 255);
		rgba[i * 4 + 3] = a;
	}

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	if (!buf) {
		free(rgba);
		return NULL;
	}
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, width, height);
	buf->data = rgba;
	buf->width = width;
	buf->height = height;
	buf->stride = stride;
	return &buf->base;
}

static struct wlr_buffer *load_png_as_wlr_buffer(const char *path) {
	FILE *fp = fopen(path, "rb");
	if (!fp) return NULL;
	struct wlr_buffer *b = load_png_from_fp(fp);
	fclose(fp);
	return b;
}

static struct wlr_buffer *load_svg_via_rsvg(const char *path) {
	int pipefd[2];
	if (pipe(pipefd) != 0) return NULL;

	pid_t pid = fork();
	if (pid == 0) {
		close(pipefd[0]);
		dup2(pipefd[1], STDOUT_FILENO);
		close(pipefd[1]);
		execlp("rsvg-convert", "rsvg-convert", "-w", "40", "-h", "40", path, (char *)NULL);
		_exit(127);
	}
	close(pipefd[1]);
	if (pid < 0) {
		close(pipefd[0]);
		return NULL;
	}
	FILE *fp = fdopen(pipefd[0], "rb");
	struct wlr_buffer *b = fp ? load_png_from_fp(fp) : NULL;
	if (fp) fclose(fp);
	else close(pipefd[0]);
	waitpid(pid, NULL, 0);
	return b;
}
#endif

static struct wlr_buffer *try_load_icon_file(const char *path) {
	if (access(path, R_OK) != 0) return NULL;
#ifdef HAVE_GDK_PIXBUF
	return load_image_via_pixbuf(path);
#elif defined(HAVE_LIBPNG)
	size_t len = strlen(path);
	if (len > 4 && strcasecmp(path + len - 4, ".svg") == 0) {
		return load_svg_via_rsvg(path);
	}
	return load_png_as_wlr_buffer(path);
#else
	(void)path;
	return NULL;
#endif
}

static bool extract_icon_from_desktop(
	const char *desktop_path,
	const char *app_id,
	char *out_icon,
	size_t out_sz,
	bool match_wm_or_exec
) {
	FILE *f = fopen(desktop_path, "r");
	if (!f) return false;
	char line[512];
	bool in_entry = false;
	bool matched = !match_wm_or_exec;
	char icon_buf[256] = "";

	while (fgets(line, sizeof(line), f)) {
		char *p = trim_str(line);
		if (*p == '[') {
			in_entry = (strcmp(p, "[Desktop Entry]") == 0);
			continue;
		}
		if (!in_entry) continue;
		if (strncmp(p, "Icon=", 5) == 0) {
			snprintf(icon_buf, sizeof(icon_buf), "%s", trim_str(p + 5));
		} else if (match_wm_or_exec && strncmp(p, "StartupWMClass=", 15) == 0) {
			if (strcasecmp(trim_str(p + 15), app_id) == 0) matched = true;
		} else if (match_wm_or_exec && strncmp(p, "Exec=", 5) == 0) {
			char exec_copy[256];
			snprintf(exec_copy, sizeof(exec_copy), "%s", trim_str(p + 5));
			char *sp = strchr(exec_copy, ' ');
			if (sp) *sp = '\0';
			char *slash = strrchr(exec_copy, '/');
			const char *base = slash ? slash + 1 : exec_copy;
			if (strcasecmp(base, app_id) == 0) matched = true;
		}
	}
	fclose(f);
	if (matched && icon_buf[0] != '\0') {
		snprintf(out_icon, out_sz, "%s", icon_buf);
		return true;
	}
	return false;
}

static bool find_desktop_icon_name(
	const char *app_id,
	char *out_icon,
	size_t out_sz
) {
	if (!app_id || !app_id[0]) return false;
	const char *home = getenv("HOME");
	char user_apps[512] = "";
	if (home && home[0]) {
		snprintf(user_apps, sizeof(user_apps), "%s/.local/share/applications", home);
	}
	const char *dirs[] = {
		"/usr/share/applications",
		user_apps,
		"/usr/local/share/applications",
	};

	for (size_t i = 0; i < 3; i++) {
		if (!dirs[i][0]) continue;
		char path[512];
		snprintf(path, sizeof(path), "%s/%s.desktop", dirs[i], app_id);
		if (extract_icon_from_desktop(path, app_id, out_icon, out_sz, false)) {
			return true;
		}
	}

	for (size_t i = 0; i < 3; i++) {
		if (!dirs[i][0]) continue;
		DIR *d = opendir(dirs[i]);
		if (!d) continue;
		struct dirent *ent;
		while ((ent = readdir(d)) != NULL) {
			size_t len = strlen(ent->d_name);
			if (len <= 8 || strcmp(ent->d_name + len - 8, ".desktop") != 0) continue;
			char path[512];
			snprintf(path, sizeof(path), "%s/%s", dirs[i], ent->d_name);
			if (strncasecmp(ent->d_name, app_id, strlen(app_id)) == 0 &&
			    ent->d_name[strlen(app_id)] == '.') {
				if (extract_icon_from_desktop(path, app_id, out_icon, out_sz, false)) {
					closedir(d);
					return true;
				}
			}
			if (extract_icon_from_desktop(path, app_id, out_icon, out_sz, true)) {
				closedir(d);
				return true;
			}
		}
		closedir(d);
	}
	return false;
}

static struct wlr_buffer *load_app_icon_buffer(const char *app_id) {
	char icon_name[256] = "";
	if (!find_desktop_icon_name(app_id, icon_name, sizeof(icon_name))) {
		wlr_log(WLR_INFO, "No .desktop entry for app_id='%s', trying direct icon name", app_id ? app_id : "");
		if (app_id && app_id[0]) {
			snprintf(icon_name, sizeof(icon_name), "%s", app_id);
		} else {
			return NULL;
		}
	} else {
		wlr_log(WLR_INFO, "Resolved app_id='%s' -> Icon='%s'", app_id, icon_name);
	}

	if (icon_name[0] == '/') {
		return try_load_icon_file(icon_name);
	}

	const char *papirus_dirs[] = {
		"/usr/share/icons/Papirus/64x64/apps",
		"/usr/share/icons/Papirus-Dark/64x64/apps",
		"/usr/share/icons/Papirus/48x48/apps",
		"/usr/share/icons/Papirus/scalable/apps",
	};
	const char *exts[] = {".svg", ".png"};
	char candidate[512];

	for (size_t d = 0; d < 4; d++) {
		for (size_t e = 0; e < 2; e++) {
			snprintf(candidate, sizeof(candidate), "%s/%s%s", papirus_dirs[d], icon_name, exts[e]);
			struct wlr_buffer *b = try_load_icon_file(candidate);
			if (b) {
				wlr_log(WLR_INFO, "Loaded icon: %s", candidate);
				return b;
			}
		}
	}

	const char *home = getenv("HOME");
	char user_icons[512] = "";
	if (home && home[0]) {
		snprintf(user_icons, sizeof(user_icons), "%s/.local/share/icons", home);
	}
	const char *roots[] = {"/usr/share/icons", user_icons};
	const char *sizes[] = {"64x64", "48x48", "scalable", "32x32", "128x128", "256x256"};

	for (size_t r = 0; r < 2; r++) {
		if (!roots[r][0]) continue;
		DIR *td = opendir(roots[r]);
		if (!td) continue;
		struct dirent *theme;
		while ((theme = readdir(td)) != NULL) {
			if (theme->d_name[0] == '.') continue;
			for (size_t s = 0; s < 6; s++) {
				for (size_t e = 0; e < 2; e++) {
					snprintf(
						candidate,
						sizeof(candidate),
						"%s/%s/%s/apps/%s%s",
						roots[r],
						theme->d_name,
						sizes[s],
						icon_name,
						exts[e]
					);
					struct wlr_buffer *b = try_load_icon_file(candidate);
					if (b) {
						closedir(td);
						wlr_log(WLR_INFO, "Loaded icon: %s", candidate);
						return b;
					}
				}
			}
		}
		closedir(td);
	}

	for (size_t e = 0; e < 2; e++) {
		snprintf(candidate, sizeof(candidate), "/usr/share/pixmaps/%s%s", icon_name, exts[e]);
		struct wlr_buffer *b = try_load_icon_file(candidate);
		if (b) return b;
	}
	return NULL;
}

static void init_default_animations(struct wm_animations_cfg *a) {
	a->screenshot_ui_open = (struct wm_anim_spec){
		.kind = ANIM_EASE_OUT_QUAD, .duration_ms = 200
	};
	a->workspace_switch = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 380, .epsilon = 0.0005
	};
	a->window_open = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 380, .epsilon = 0.0005
	};
	a->window_close = (struct wm_anim_spec){
		.kind = ANIM_EASE_OUT_QUAD, .duration_ms = 180
	};
	a->horizontal_view_movement = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 380, .epsilon = 0.0005
	};
	a->window_movement = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 380, .epsilon = 0.0005
	};
	a->window_resize = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 420, .epsilon = 0.0005
	};
	a->config_notification_open_close = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 380, .epsilon = 0.001
	};
	a->overview_open_close = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 380, .epsilon = 0.0005
	};
}

static struct wm_anim_spec *find_anim_spec(
	struct wm_animations_cfg *a,
	const char *name
) {
	if (strcmp(name, "screenshot-ui-open") == 0) return &a->screenshot_ui_open;
	if (strcmp(name, "workspace-switch") == 0) return &a->workspace_switch;
	if (strcmp(name, "window-open") == 0) return &a->window_open;
	if (strcmp(name, "window-close") == 0) return &a->window_close;
	if (strcmp(name, "horizontal-view-movement") == 0) return &a->horizontal_view_movement;
	if (strcmp(name, "window-movement") == 0) return &a->window_movement;
	if (strcmp(name, "window-resize") == 0) return &a->window_resize;
	if (strcmp(name, "config-notification-open-close") == 0) return &a->config_notification_open_close;
	if (strcmp(name, "overview-open-close") == 0) return &a->overview_open_close;
	return NULL;
}

static uint32_t parse_mod_name(const char *val) {
	if (strcasecmp(val, "alt") == 0 || strcasecmp(val, "mod1") == 0) return WLR_MODIFIER_ALT;
	if (strcasecmp(val, "ctrl") == 0 || strcasecmp(val, "control") == 0) return WLR_MODIFIER_CTRL;
	return WLR_MODIFIER_LOGO;
}

static enum wl_output_transform parse_transform(const char *val) {
	if (strcmp(val, "90") == 0) return WL_OUTPUT_TRANSFORM_90;
	if (strcmp(val, "180") == 0) return WL_OUTPUT_TRANSFORM_180;
	if (strcmp(val, "270") == 0) return WL_OUTPUT_TRANSFORM_270;
	return WL_OUTPUT_TRANSFORM_NORMAL;
}

static bool parse_hex_color(const char *s, float out[4], float default_alpha) {
	if (!s) return false;
	while (*s == ' ' || *s == '\t' || *s == '"' || *s == '\'') s++;
	if (*s == '#') s++;
	char clean[16];
	size_t len = 0;
	while (s[len] && s[len] != '"' && s[len] != '\'' && !isspace((unsigned char)s[len]) && len + 1 < sizeof(clean)) {
		clean[len] = s[len];
		len++;
	}
	clean[len] = '\0';
	s = clean;
	if (len != 6 && len != 8) return false;
	unsigned int v = 0;
	for (size_t i = 0; i < len; i++) {
		char c = s[i];
		unsigned int d = 0;
		if (c >= '0' && c <= '9') d = (unsigned int)(c - '0');
		else if (c >= 'a' && c <= 'f') d = 10u + (unsigned int)(c - 'a');
		else if (c >= 'A' && c <= 'F') d = 10u + (unsigned int)(c - 'A');
		else return false;
		v = (v << 4) | d;
	}
	if (len == 6) {
		out[0] = ((v >> 16) & 0xFF) / 255.0f;
		out[1] = ((v >> 8) & 0xFF) / 255.0f;
		out[2] = (v & 0xFF) / 255.0f;
		out[3] = default_alpha;
	} else {
		out[0] = ((v >> 24) & 0xFF) / 255.0f;
		out[1] = ((v >> 16) & 0xFF) / 255.0f;
		out[2] = ((v >> 8) & 0xFF) / 255.0f;
		out[3] = (v & 0xFF) / 255.0f;
	}
	return true;
}

static void add_default_binds(struct wm_config *cfg) {
	struct {
		uint32_t mods;
		bool uses_mod;
		xkb_keysym_t sym;
		enum bind_action act;
		const char *arg;
	} defs[] = {
		{0, true, XKB_KEY_Return, ACT_SPAWN, "l-term"},
		{0, true, XKB_KEY_q, ACT_CLOSE, ""},
		{0, true, XKB_KEY_f, ACT_MAXIMIZE, ""},
		{0, true, XKB_KEY_m, ACT_MINIMIZE, ""},
		{0, true, XKB_KEY_w, ACT_WS_UP, ""},
		{0, true, XKB_KEY_s, ACT_WS_DOWN, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_w, ACT_MOVE_WS_UP, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_s, ACT_MOVE_WS_DOWN, ""},
		{0, true, XKB_KEY_z, ACT_TOGGLE_TILING, ""},
		{0, true, XKB_KEY_x, ACT_COL_WIDTH_DEC, ""},
		{0, true, XKB_KEY_c, ACT_COL_WIDTH_INC, ""},
		{0, true, XKB_KEY_1, ACT_FOCUS_MONITOR_LEFT, ""},
		{0, true, XKB_KEY_2, ACT_FOCUS_MONITOR_RIGHT, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_1, ACT_MOVE_MONITOR_LEFT, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_2, ACT_MOVE_MONITOR_RIGHT, ""},
		{0, true, XKB_KEY_3, ACT_COL_WIDTH_FULL, ""},
		{0, true, XKB_KEY_t, ACT_CENTER_WINDOW, ""},
		{0, true, XKB_KEY_a, ACT_FOCUS_COL_LEFT, ""},
		{0, true, XKB_KEY_d, ACT_FOCUS_COL_RIGHT, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_a, ACT_MOVE_COL_LEFT, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_d, ACT_MOVE_COL_RIGHT, ""},
		{0, true, XKB_KEY_v, ACT_TOGGLE_LAUNCHER, ""},
		{0, true, XKB_KEY_e, ACT_TOGGLE_OVERVIEW, ""},
		{0, true, XKB_KEY_r, ACT_SCREENSHOT, ""},
		{0, true, XKB_KEY_Tab, ACT_NEXT_WINDOW, ""},
		{0, true, XKB_KEY_r, ACT_RELOAD, ""},
		{0, true, XKB_KEY_Escape, ACT_EXIT, ""},
	};
	cfg->bind_count = 0;
	cfg->window_rule_count = 0;
	for (size_t i = 0; i < sizeof(defs) / sizeof(defs[0]); i++) {
		struct wm_bind *b = &cfg->binds[cfg->bind_count++];
		b->mods = defs[i].mods;
		b->uses_mod = defs[i].uses_mod;
		b->sym = defs[i].sym;
		b->action = defs[i].act;
		snprintf(b->arg, sizeof(b->arg), "%s", defs[i].arg);
	}
}

static void write_default_config(const char *path) {
	FILE *f = fopen(path, "w");
	if (!f) return;
	fprintf(
		f,
		"# Configuration for win window manager\n"
		"[general]\n"
		"mod = super\n"
		"test_mod = alt\n"
		"renderer = auto\n"
		"border_px = 2\n"
		"titlebar_h = 0\n"
		"corner_radius = 7\n"
		"window_opacity = 0.90\n"
		"inactive_opacity = 0.84\n"
		"accent_color = #db6d6d80\n"
		"border_color = #db6d6d80\n"
		"inactive_border_color = #dbaba2\n"
		"canvas_color = #3C3835\n"
		"blur_windows = true\n"
		"blur_wallpaper = false\n"
		"# Color temperature in Kelvin (e.g. 4500 for warm, 6500 for neutral)\n"
		"color_temp = 6500\n"
		"repeat_rate = 25\n"
		"repeat_delay = 600\n"
		"\n"
		"[display]\n"
		"mode = preferred\n"
		"scale = 1.0\n"
		"transform = normal\n"
		"# wallpaper = ~/Pictures/wall.png\n"
		"# output.HDMI-A-1 = 1920x1080@60 1.0 normal\n"
		"# wallpaper.HDMI-A-1 = ~/Pictures/wall_hdmi.png\n"
		"\n"
		"[autostart]\n"
		"# exec = l-term\n"
		"\n"
		"[binds]\n"
		"Return = spawn:l-term\n"
		"# p = fish: grim -g (slurp) - | wl-copy\n"
		"q = close\n"
		"f = maximize\n"
		"m = minimize\n"
		"w = focus_workspace_up\n"
		"s = focus_workspace_down\n"
		"Mod+Ctrl+w = move_window_workspace_up\n"
		"Mod+Ctrl+s = move_window_workspace_down\n"
		"z = toggle_tiling\n"
		"x = col_width_dec\n"
		"c = col_width_inc\n"
		"1 = focus_monitor_left\n"
		"2 = focus_monitor_right\n"
		"Mod+Ctrl+1 = move_monitor_left\n"
		"Mod+Ctrl+2 = move_monitor_right\n"
		"3 = col_width_full\n"
		"t = center_window\n"
		"a = focus_column_left\n"
		"d = focus_column_right\n"
		"Mod+Ctrl+a = move_column_left\n"
		"Mod+Ctrl+d = move_column_right\n"
		"v = toggle_launcher\n"
		"e = toggle_overview\n"
		"r = screenshot\n"
		"Tab = next_window\n"
		"\n[window_rules]\n"
		"# rule = app_id:l-term opacity=0.90\n"
		"# rule = app_id:mpv float opacity=1.0\n"
		"r = reload\n"
		"Escape = exit\n"
		"\n"
		"animations {\n"
		"    screenshot-ui-open {\n"
		"        duration-ms 200\n"
		"        curve \"ease-out-quad\"\n"
		"    }\n"
		"    workspace-switch {\n"
		"        spring damping-ratio=0.7 stiffness=1200 epsilon=0.0001\n"
		"    }\n"
		"    window-open {\n"
		"        spring damping-ratio=0.6 stiffness=1000 epsilon=0.0001\n"
		"    }\n"
		"    window-close {\n"
		"        duration-ms 150\n"
		"        curve \"ease-out-quad\"\n"
		"    }\n"
		"    horizontal-view-movement {\n"
		"        spring damping-ratio=0.8 stiffness=800 epsilon=0.0001\n"
		"    }\n"
		"    window-movement {\n"
		"        spring damping-ratio=0.7 stiffness=1000 epsilon=0.0001\n"
		"    }\n"
		"    window-resize {\n"
		"        spring damping-ratio=0.7 stiffness=1500 epsilon=0.0001\n"
		"    }\n"
		"    config-notification-open-close {\n"
		"        spring damping-ratio=0.5 stiffness=1200 epsilon=0.001\n"
		"    }\n"
		"    overview-open-close {\n"
		"        spring damping-ratio=0.8 stiffness=900 epsilon=0.0001\n"
		"    }\n"
		"}\n"
	);
	fclose(f);
}

static bool parse_bind_key(
	const char *key_spec,
	uint32_t *out_mods,
	bool *out_uses_mod,
	xkb_keysym_t *out_sym
) {
	char buf[128];
	snprintf(buf, sizeof(buf), "%s", key_spec);
	*out_mods = 0;
	*out_uses_mod = false;
	*out_sym = XKB_KEY_NoSymbol;

	char *tok = buf;
	while (tok && *tok) {
		char *plus = strchr(tok, '+');
		if (plus) {
			*plus = '\0';
			char *part = trim_str(tok);
			if (strcasecmp(part, "mod") == 0) *out_uses_mod = true;
			else if (strcasecmp(part, "ctrl") == 0 || strcasecmp(part, "control") == 0)
				*out_mods |= WLR_MODIFIER_CTRL;
			else if (strcasecmp(part, "shift") == 0) *out_mods |= WLR_MODIFIER_SHIFT;
			else if (strcasecmp(part, "alt") == 0) *out_mods |= WLR_MODIFIER_ALT;
			else if (strcasecmp(part, "super") == 0) *out_mods |= WLR_MODIFIER_LOGO;
			tok = plus + 1;
		} else {
			char *part = trim_str(tok);
			if (!*out_uses_mod && (*out_mods & (WLR_MODIFIER_LOGO | WLR_MODIFIER_ALT)) == 0) {
				*out_uses_mod = true;
			}
			*out_sym = xkb_keysym_from_name(part, XKB_KEYSYM_CASE_INSENSITIVE);
			break;
		}
	}
	return *out_sym != XKB_KEY_NoSymbol;
}

static void load_config(struct wm_server *server) {
	struct wm_config *cfg = &server->cfg;
	memset(cfg, 0, sizeof(*cfg));
	cfg->mod_mask = WLR_MODIFIER_LOGO;
	cfg->test_mod_mask = WLR_MODIFIER_ALT;
	snprintf(cfg->renderer, sizeof(cfg->renderer), "auto");
	cfg->border_px = DEFAULT_BORDER_PX;
	cfg->titlebar_h = DEFAULT_TITLEBAR_H;
	cfg->corner_radius = 7;
	cfg->window_opacity = 0.90f;
	cfg->inactive_opacity = 0.84f;
	parse_hex_color("#db6d6d80", cfg->accent_color, 1.0f);
	cfg->has_border_color = true;
	parse_hex_color("#db6d6d80", cfg->border_color, 1.0f);
	parse_hex_color("#dbaba2", cfg->inactive_border_color, 1.0f);
	parse_hex_color("#3C3835", cfg->canvas_color, 1.0f);
	cfg->blur_windows = true;
	cfg->color_temp = 6500;
	cfg->repeat_rate = 25;
	cfg->repeat_delay = 600;
	cfg->output_scale = 1.0f;
	cfg->output_transform = WL_OUTPUT_TRANSFORM_NORMAL;
	init_default_animations(&cfg->anims);
	add_default_binds(cfg);

	const char *home = getenv("HOME");
	if (!home || !home[0]) {
		server->mod_mask = server->test_mode ? cfg->test_mod_mask : cfg->mod_mask;
		return;
	}

	char dir1[512], dir2[512], path[512];
	snprintf(dir1, sizeof(dir1), "%s/.config", home);
	snprintf(dir2, sizeof(dir2), "%s/.config/win", home);
	snprintf(path, sizeof(path), "%s/.config/win/config.ini", home);

	mkdir(dir1, 0755);
	mkdir(dir2, 0755);

	FILE *f = fopen(path, "r");
	if (!f) {
		write_default_config(path);
		f = fopen(path, "r");
		if (!f) {
			server->mod_mask =
				server->test_mode ? cfg->test_mod_mask : cfg->mod_mask;
			return;
		}
	}

	char section[64] = "";
	char line[512];
	int anim_depth = 0;
	struct wm_anim_spec *cur_anim = NULL;

	while (fgets(line, sizeof(line), f)) {
		char *p = trim_str(line);
		if (*p == '\0' || *p == '#' || *p == ';') continue;

		if (anim_depth == 0 && strncmp(p, "animations", 10) == 0 &&
		    strchr(p, '{') != NULL) {
			anim_depth = 1;
			cur_anim = NULL;
			continue;
		}
		if (anim_depth > 0) {
			if (strcmp(p, "}") == 0) {
				anim_depth--;
				if (anim_depth == 1) cur_anim = NULL;
				continue;
			}
			if (anim_depth == 1) {
				char *brace = strchr(p, '{');
				if (brace) {
					*brace = '\0';
					cur_anim = find_anim_spec(&cfg->anims, trim_str(p));
					anim_depth = 2;
				}
				continue;
			}
			if (anim_depth == 2 && cur_anim != NULL) {
				if (strncmp(p, "duration-ms", 11) == 0) {
					cur_anim->kind = ANIM_EASE_OUT_QUAD;
					cur_anim->duration_ms = atoi(trim_str(p + 11));
				} else if (strncmp(p, "spring", 6) == 0) {
					cur_anim->kind = ANIM_SPRING;
					char *dp = strstr(p, "damping-ratio=");
					char *sp = strstr(p, "stiffness=");
					char *ep = strstr(p, "epsilon=");
					if (dp) cur_anim->damping_ratio = atof(dp + 14);
					if (sp) cur_anim->stiffness = atof(sp + 10);
					if (ep) cur_anim->epsilon = atof(ep + 8);
				}
				continue;
			}
		}

		if (*p == '[') {
			char *end = strchr(p, ']');
			if (end) {
				*end = '\0';
				snprintf(section, sizeof(section), "%s", trim_str(p + 1));
			}
			continue;
		}

		char *eq = strchr(p, '=');
		if (!eq) continue;
		*eq = '\0';
		char *key = trim_str(p);
		char *val = trim_str(eq + 1);

		if (strcasecmp(section, "general") == 0) {
			if (strcasecmp(key, "mod") == 0) cfg->mod_mask = parse_mod_name(val);
			else if (strcasecmp(key, "test_mod") == 0) cfg->test_mod_mask = parse_mod_name(val);
			else if (strcasecmp(key, "renderer") == 0)
				snprintf(cfg->renderer, sizeof(cfg->renderer), "%s", val);
			else if (strcasecmp(key, "border_px") == 0) {
				int v = atoi(val);
				if (v >= 0 && v <= 10) cfg->border_px = v;
			} else if (strcasecmp(key, "titlebar_h") == 0) {
				int v = atoi(val);
				if (v >= 0 && v <= 48) cfg->titlebar_h = v;
			} else if (strcasecmp(key, "corner_radius") == 0) {
				int v = atoi(val);
				if (v >= 0 && v <= 24) cfg->corner_radius = v;
			} else if (strcasecmp(key, "window_opacity") == 0) {
				float op = strtof(val, NULL);
				if (op >= 0.2f && op <= 1.0f) cfg->window_opacity = op;
			} else if (strcasecmp(key, "inactive_opacity") == 0) {
				float op = strtof(val, NULL);
				if (op >= 0.2f && op <= 1.0f) cfg->inactive_opacity = op;
			} else if (strcasecmp(key, "blur_wallpaper") == 0) {
				cfg->blur_wallpaper = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
			} else if (strcasecmp(key, "blur_windows") == 0) {
				cfg->blur_windows = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
			} else if (strcasecmp(key, "accent_color") == 0) {
				parse_hex_color(val, cfg->accent_color, 0.90f);
				if (!cfg->has_border_color) memcpy(cfg->border_color, cfg->accent_color, sizeof(cfg->border_color));
			} else if (strcasecmp(key, "border_color") == 0) {
				if (parse_hex_color(val, cfg->border_color, 0.90f)) cfg->has_border_color = true;
			} else if (strcasecmp(key, "inactive_border_color") == 0) {
				parse_hex_color(val, cfg->inactive_border_color, 0.33f);
			} else if (strcasecmp(key, "canvas_color") == 0) {
				parse_hex_color(val, cfg->canvas_color, 1.0f);
			} else if (strcasecmp(key, "color_temp") == 0) {
				int ct = atoi(val);
				if (ct >= 2000 && ct <= 10000) cfg->color_temp = ct;
			} else if (strcasecmp(key, "warmth") == 0) {
				float w = strtof(val, NULL);
				if (w < 0.0f) w = 0.0f;
				if (w > 1.0f) w = 1.0f;
				cfg->color_temp = (int)llround(6500.0f - w * 4000.0f);
			} else if (strcasecmp(key, "repeat_rate") == 0) {
				int rr = atoi(val);
				if (rr >= 1 && rr <= 200) cfg->repeat_rate = rr;
			} else if (strcasecmp(key, "repeat_delay") == 0) {
				int rd = atoi(val);
				if (rd >= 50 && rd <= 2000) cfg->repeat_delay = rd;
			}
		} else if (strcasecmp(section, "display") == 0) {
			if (strcasecmp(key, "wallpaper") == 0) {
				snprintf(cfg->wallpaper, sizeof(cfg->wallpaper), "%s", val);
			} else if (strncmp(key, "wallpaper.", 10) == 0) {
				const char *oname = key + 10;
				struct wm_output_cfg *oc = NULL;
				for (int oi = 0; oi < cfg->output_cfg_count; oi++) {
					if (strcmp(cfg->output_cfgs[oi].name, oname) == 0) {
						oc = &cfg->output_cfgs[oi];
						break;
					}
				}
				if (!oc && cfg->output_cfg_count < MAX_OUTPUT_CFGS) {
					oc = &cfg->output_cfgs[cfg->output_cfg_count++];
					snprintf(oc->name, sizeof(oc->name), "%s", oname);
					oc->scale = 1.0f;
					oc->transform = WL_OUTPUT_TRANSFORM_NORMAL;
				}
				if (oc) snprintf(oc->wallpaper, sizeof(oc->wallpaper), "%s", val);
			} else if (strncmp(key, "output.", 7) == 0 &&
			    cfg->output_cfg_count < MAX_OUTPUT_CFGS) {
				struct wm_output_cfg *oc = &cfg->output_cfgs[cfg->output_cfg_count];
				snprintf(oc->name, sizeof(oc->name), "%s", key + 7);
				oc->scale = 1.0f;
				oc->transform = WL_OUTPUT_TRANSFORM_NORMAL;
				char mode_str[64] = "", tr_str[32] = "normal", flag_str[16] = "";
				float sc = 1.0f;
				sscanf(val, "%63s %f %31s %15s", mode_str, &sc, tr_str, flag_str);
				if (strcasecmp(flag_str, "b") == 0 || strcasecmp(flag_str, "bar") == 0) oc->bar = true;
				int w = 0, h = 0, hz = 0;
				if (sscanf(mode_str, "%dx%d@%d", &w, &h, &hz) >= 2) {
					oc->w = w;
					oc->h = h;
					oc->refresh_mhz = hz > 0 ? hz * 1000 : 0;
				}
				if (sc > 0.25f && sc <= 4.0f) oc->scale = sc;
				oc->transform = parse_transform(tr_str);
				cfg->output_cfg_count++;
			} else if (strcasecmp(key, "mode") == 0 && strcasecmp(val, "preferred") != 0) {
				int w = 0, h = 0, hz = 0;
				if (sscanf(val, "%dx%d@%d", &w, &h, &hz) >= 2 && w > 0 && h > 0) {
					cfg->output_w = w;
					cfg->output_h = h;
					cfg->output_refresh_mhz = hz > 0 ? hz * 1000 : 0;
				}
			} else if (strcasecmp(key, "scale") == 0) {
				float sc = strtof(val, NULL);
				if (sc > 0.25f && sc <= 4.0f) cfg->output_scale = sc;
			} else if (strcasecmp(key, "transform") == 0) {
				cfg->output_transform = parse_transform(val);
			} else if (strcasecmp(key, "bar") == 0) {
				cfg->output_bar = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0 || strcasecmp(val, "b") == 0);
			}
		} else if (strcasecmp(section, "autostart") == 0) {
			if (strcasecmp(key, "exec") == 0 &&
			    cfg->autostart_count < MAX_AUTOSTART && val[0] != '\0') {
				snprintf(cfg->autostart[cfg->autostart_count++], 256, "%s", val);
			}
		} else if (strcasecmp(section, "binds") == 0) {
			uint32_t bmods = 0;
			bool uses_mod = false;
			xkb_keysym_t sym = XKB_KEY_NoSymbol;
			if (!parse_bind_key(key, &bmods, &uses_mod, &sym)) continue;

			struct wm_bind *b = NULL;
			for (int bi = 0; bi < cfg->bind_count; bi++) {
				if (cfg->binds[bi].sym == sym &&
				    cfg->binds[bi].mods == bmods &&
				    cfg->binds[bi].uses_mod == uses_mod) {
					b = &cfg->binds[bi];
					break;
				}
			}
			if (!b) {
				if (cfg->bind_count >= MAX_BINDS) continue;
				b = &cfg->binds[cfg->bind_count];
			}
			b->mods = bmods;
			b->uses_mod = uses_mod;
			b->sym = sym;
			b->arg[0] = '\0';

			if (strncasecmp(val, "spawn:", 6) == 0) {
				b->action = ACT_SPAWN;
				snprintf(b->arg, sizeof(b->arg), "%s", trim_str(val + 6));
			} else if (strncasecmp(val, "fish:", 5) == 0) {
				b->action = ACT_SPAWN;
				snprintf(b->arg, sizeof(b->arg), "fish:%s", trim_str(val + 5));
			} else if (strncasecmp(val, "sh:", 3) == 0) {
				b->action = ACT_SPAWN;
				snprintf(b->arg, sizeof(b->arg), "%s", trim_str(val + 3));
			} else if (strcasecmp(val, "close") == 0) b->action = ACT_CLOSE;
			else if (strcasecmp(val, "maximize") == 0) b->action = ACT_MAXIMIZE;
			else if (strcasecmp(val, "minimize") == 0) b->action = ACT_MINIMIZE;
			else if (strcasecmp(val, "next_window") == 0) b->action = ACT_NEXT_WINDOW;
			else if (strcasecmp(val, "toggle_launcher") == 0) b->action = ACT_TOGGLE_LAUNCHER;
			else if (strcasecmp(val, "toggle_overview") == 0) b->action = ACT_TOGGLE_OVERVIEW;
			else if (strcasecmp(val, "screenshot") == 0) b->action = ACT_SCREENSHOT;
			else if (strcasecmp(val, "focus_workspace_up") == 0) b->action = ACT_WS_UP;
			else if (strcasecmp(val, "focus_workspace_down") == 0) b->action = ACT_WS_DOWN;
			else if (strcasecmp(val, "move_window_workspace_up") == 0) b->action = ACT_MOVE_WS_UP;
			else if (strcasecmp(val, "move_window_workspace_down") == 0) b->action = ACT_MOVE_WS_DOWN;
			else if (strcasecmp(val, "toggle_tiling") == 0) b->action = ACT_TOGGLE_TILING;
			else if (strcasecmp(val, "col_width_dec") == 0) b->action = ACT_COL_WIDTH_DEC;
			else if (strcasecmp(val, "col_width_inc") == 0) b->action = ACT_COL_WIDTH_INC;
			else if (strcasecmp(val, "col_width_full") == 0) b->action = ACT_COL_WIDTH_FULL;
			else if (strcasecmp(val, "center_window") == 0 || strcasecmp(val, "center") == 0) b->action = ACT_CENTER_WINDOW;
			else if (strcasecmp(val, "focus_monitor_left") == 0) b->action = ACT_FOCUS_MONITOR_LEFT;
			else if (strcasecmp(val, "focus_monitor_right") == 0) b->action = ACT_FOCUS_MONITOR_RIGHT;
			else if (strcasecmp(val, "move_monitor_left") == 0) b->action = ACT_MOVE_MONITOR_LEFT;
			else if (strcasecmp(val, "move_monitor_right") == 0) b->action = ACT_MOVE_MONITOR_RIGHT;
			else if (strcasecmp(val, "focus_column_left") == 0) b->action = ACT_FOCUS_COL_LEFT;
			else if (strcasecmp(val, "focus_column_right") == 0) b->action = ACT_FOCUS_COL_RIGHT;
			else if (strcasecmp(val, "move_column_left") == 0) b->action = ACT_MOVE_COL_LEFT;
			else if (strcasecmp(val, "move_column_right") == 0) b->action = ACT_MOVE_COL_RIGHT;
			else if (strcasecmp(val, "reload") == 0) b->action = ACT_RELOAD;
			else if (strcasecmp(val, "exit") == 0) b->action = ACT_EXIT;
			else continue;

			if (b == &cfg->binds[cfg->bind_count]) cfg->bind_count++;
		} else if (strcasecmp(section, "window_rules") == 0 && strcasecmp(key, "rule") == 0) {
			if (cfg->window_rule_count < MAX_WINDOW_RULES) {
				struct wm_window_rule *r = &cfg->window_rules[cfg->window_rule_count];
				memset(r, 0, sizeof(*r));
				r->workspace = -1;
				char buf[512];
				snprintf(buf, sizeof(buf), "%s", val);
				char *savep = NULL;
				char *tok = strtok_r(buf, " \t", &savep);
				while (tok) {
					if (strncasecmp(tok, "app_id:", 7) == 0) {
						snprintf(r->app_id, sizeof(r->app_id), "%s", tok + 7);
					} else if (strncasecmp(tok, "title:", 6) == 0) {
						snprintf(r->title, sizeof(r->title), "%s", tok + 6);
					} else if (strncasecmp(tok, "opacity=", 8) == 0) {
						r->opacity = strtof(tok + 8, NULL);
						if (r->opacity >= 0.1f && r->opacity <= 1.0f) r->has_opacity = true;
					} else if (strncasecmp(tok, "width=", 6) == 0) {
						r->width = atoi(tok + 6);
					} else if (strncasecmp(tok, "height=", 7) == 0) {
						r->height = atoi(tok + 7);
					} else if (strncasecmp(tok, "workspace=", 10) == 0) {
						r->workspace = atoi(tok + 10);
					} else if (strcasecmp(tok, "float") == 0) {
						r->has_floating = true; r->floating = true;
					} else if (strcasecmp(tok, "tile") == 0) {
						r->has_floating = true; r->floating = false;
					} else if (strcasecmp(tok, "fullscreen") == 0) {
						r->fullscreen = true;
					}
					tok = strtok_r(NULL, " \t", &savep);
				}
				if (r->app_id[0] || r->title[0]) cfg->window_rule_count++;
			}
		}
	}

	fclose(f);
	server->mod_mask = server->test_mode ? cfg->test_mod_mask : cfg->mod_mask;
	wlr_log(WLR_INFO, "Loaded config from %s (%d binds)", path, cfg->bind_count);
}

static void scan_desktop_apps(struct wm_server *server);

static void *worker_thread_main(void *arg) {
	struct wm_server *server = arg;
	for (;;) {
		pthread_mutex_lock(&server->queue_mutex);
		while (server->task_head == NULL && !server->workers_stop) {
			pthread_cond_wait(&server->queue_cond, &server->queue_mutex);
		}
		if (server->workers_stop && server->task_head == NULL) {
			pthread_mutex_unlock(&server->queue_mutex);
			break;
		}
		struct wm_task *task = server->task_head;
		server->task_head = task->next;
		if (server->task_head == NULL) server->task_tail = NULL;
		pthread_mutex_unlock(&server->queue_mutex);

		if (task->type == TASK_SPAWN) {
			pid_t pid = fork();
			if (pid == 0) {
				signal(SIGCHLD, SIG_DFL);
				setsid();
				if (strncmp(task->cmd, "fish:", 5) == 0) {
					execlp("fish", "fish", "-c", task->cmd + 5, (char *)NULL);
				} else {
					execl("/bin/sh", "sh", "-c", task->cmd, (char *)NULL);
				}
				_exit(127);
			}
			uint64_t one = 1;
			ssize_t ignored = write(server->notify_fd, &one, sizeof(one));
			(void)ignored;
		} else if (task->type == TASK_WRITE_FILE) {
			if (task->cmd[0] && task->payload) {
				FILE *f = fopen(task->cmd, "w");
				if (f) {
					fputs(task->payload, f);
					fclose(f);
				}
			}
			free(task->payload);
		} else if (task->type == TASK_SCAN_APPS) {
			scan_desktop_apps(server);
		} else if (task->type == TASK_POLL_VOL) {
			FILE *fp = popen("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null || pactl get-sink-volume @DEFAULT_SINK@ 2>/dev/null", "r");
			if (fp) {
				char vbuf[256];
				if (fgets(vbuf, sizeof(vbuf), fp)) {
					char *vp = strstr(vbuf, "Volume:");
					if (vp) {
						double fv = atof(vp + 7);
						__atomic_store_n(&server->bar_vol, (int)llround(fv * 100.0), __ATOMIC_RELEASE);
					} else {
						char *pct = strchr(vbuf, '%');
						if (pct) {
							while (pct > vbuf && isdigit((unsigned char)pct[-1])) pct--;
							__atomic_store_n(&server->bar_vol, atoi(pct), __ATOMIC_RELEASE);
						}
					}
				}
				pclose(fp);
			}
		}
		free(task);
	}
	return NULL;
}

static int handle_worker_notify(int fd, uint32_t mask, void *data) {
	(void)mask;
	(void)data;
	uint64_t count = 0;
	while (read(fd, &count, sizeof(count)) > 0) {}
	return 0;
}

static void spawn_command_async(struct wm_server *server, const char *cmd) {
	struct wm_task *task = calloc(1, sizeof(*task));
	if (!task) return;
	task->type = TASK_SPAWN;
	snprintf(task->cmd, sizeof(task->cmd), "%s", cmd);

	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = task;
	else server->task_head = task;
	server->task_tail = task;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

static void init_worker_pool(struct wm_server *server) {
	server->notify_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
	if (server->notify_fd >= 0) {
		server->notify_source = wl_event_loop_add_fd(
			wl_display_get_event_loop(server->wl_display),
			server->notify_fd,
			WL_EVENT_READABLE,
			handle_worker_notify,
			server
		);
	}
	pthread_mutex_init(&server->queue_mutex, NULL);
	pthread_cond_init(&server->queue_cond, NULL);

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 64 * 1024);

	for (int i = 0; i < WM_WORKER_THREADS; i++) {
		pthread_create(&server->workers[i], &attr, worker_thread_main, server);
	}
	pthread_attr_destroy(&attr);

	struct wm_task *scan_task = calloc(1, sizeof(*scan_task));
	if (scan_task) {
		scan_task->type = TASK_SCAN_APPS;
		pthread_mutex_lock(&server->queue_mutex);
		if (server->task_tail) server->task_tail->next = scan_task;
		else server->task_head = scan_task;
		server->task_tail = scan_task;
		pthread_cond_signal(&server->queue_cond);
		pthread_mutex_unlock(&server->queue_mutex);
	}
}

static void destroy_worker_pool(struct wm_server *server) {
	pthread_mutex_lock(&server->queue_mutex);
	server->workers_stop = true;
	pthread_cond_broadcast(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);

	for (int i = 0; i < WM_WORKER_THREADS; i++) {
		pthread_join(server->workers[i], NULL);
	}
	if (server->notify_source) wl_event_source_remove(server->notify_source);
	if (server->notify_fd >= 0) close(server->notify_fd);
	pthread_cond_destroy(&server->queue_cond);
	pthread_mutex_destroy(&server->queue_mutex);
}

static void start_anim_loop(struct wm_server *server) {
	if (!server->anim_running) {
		server->anim_running = true;
		clock_gettime(CLOCK_MONOTONIC, &server->last_anim_time);
		wl_event_source_timer_update(server->anim_timer, ANIM_TICK_MS);
	}
}

static bool step_spring(
	double *val,
	double target,
	double *vel,
	const struct wm_anim_spec *spec,
	double dt
) {
	double k = spec->stiffness > 0 ? spec->stiffness : 420.0;
	double zeta = spec->damping_ratio > 0 ? spec->damping_ratio : 0.88;
	double c = 2.0 * zeta * sqrt(k);

	double sub_dt = dt / 4.0;
	for (int s = 0; s < 4; s++) {
		double disp = *val - target;
		double acc = -k * disp - c * (*vel);
		*vel += acc * sub_dt;
		*val += (*vel) * sub_dt;
	}

	double eps = (spec->epsilon > 0.0 && spec->epsilon <= 0.01) ? spec->epsilon : 0.01;
	double thr = (fabs(target) <= 1.5) ? eps : 0.35;
	if (fabs(*val - target) < thr && fabs(*vel) < (thr * 4.0)) {
		*val = target;
		*vel = 0.0;
		return false;
	}
	return true;
}

static struct wm_output *output_for_toplevel(struct wm_toplevel *t) {
	struct wm_server *server = t->server;
	if (t->output) return t->output;
	double cx = t->scene_tree->node.x + t->frame_w / 2.0;
	double cy = t->scene_tree->node.y + t->frame_h / 2.0;
	struct wlr_output *wlr_out =
		wlr_output_layout_output_at(server->output_layout, cx, cy);
	if (!wlr_out && !wl_list_empty(&server->outputs)) {
		struct wm_output *first = wl_container_of(server->outputs.next, first, link);
		wlr_out = first->wlr_output;
	}
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (out->wlr_output == wlr_out) return out;
	}
	return NULL;
}

static void effective_output_box(struct wm_server *server, struct wm_output *out, struct wlr_box *ob);

static void layout_tiling(struct wm_server *server, struct wm_toplevel *focused_t) {
	if (!server->tiling_mode || server->overview_mode) return;

	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		struct wlr_box out_box;
		effective_output_box(server, out, &out_box);
		if (out_box.width <= 0 || out_box.height <= 0) continue;

		int count = 0;
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (!t->minimized && !t->force_floating && output_for_toplevel(t) == out && t->workspace == out->active_ws) count++;
		}
		if (count == 0) continue;

		int col_w = (int)llround((out_box.width - 2 * TILING_GAP) * 0.6) - 2 * TILING_ACTIVE_BORDER_PX;
		int col_h = out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
		if (col_w < 120) col_w = 120;
		if (col_h < 120) col_h = 120;

		double cur_x = 0.0;
		if (count == 1) {
			struct wm_toplevel *single = NULL;
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (!t->minimized && !t->force_floating && output_for_toplevel(t) == out && t->workspace == out->active_ws) {
					single = t;
					break;
				}
			}
			if (single) {
				int w = (single->tile_width > 0) ? single->tile_width : col_w;
				int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
				if (w < 120) w = 120;
				if (w > max_w) w = max_w;
				int fw = w + 2 * TILING_ACTIVE_BORDER_PX;
				double view_w = out_box.width - 2 * TILING_GAP;
				if (fw < view_w) cur_x = (view_w - fw) / 2.0;
				out->target_scroll_x = 0.0;
				if (fabs(out->scroll_x) > 0.5) {
					out->scroll_animating = true;
					start_anim_loop(server);
				}
			}
		}
		wl_list_for_each(t, &server->tile_order, tile_link) {
			if (t->minimized || t->force_floating || output_for_toplevel(t) != out || t->workspace != out->active_ws) continue;
			int w = (t->tile_width > 0) ? t->tile_width : col_w;
			int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			if (w < 120) w = 120;
			if (w > max_w) w = max_w;
			int fw = w + 2 * TILING_ACTIVE_BORDER_PX;

			if (t == focused_t && count > 1) {
				double item_left = cur_x;
				double item_right = cur_x + fw;
				double view_w = out_box.width - 2 * TILING_GAP;
				if (item_left < out->target_scroll_x) out->target_scroll_x = item_left;
				else if (item_right > out->target_scroll_x + view_w) out->target_scroll_x = item_right - view_w;
				if (fabs(out->scroll_x - out->target_scroll_x) > 0.5) {
					out->scroll_animating = true;
					start_anim_loop(server);
				}
			}

			double tx = out_box.x + TILING_GAP + cur_x - out->scroll_x;
			double ty = out_box.y + TILING_GAP;

			if (t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE) {
				cur_x += fw + TILING_GAP;
				continue;
			}
			t->target_x = tx;
			t->target_y = ty;
			t->pos_anim_spec = server->cfg.anims.window_movement;
			if (!t->animating_pos) {
				t->anim_x = t->scene_tree->node.x;
				t->anim_y = t->scene_tree->node.y;
			}
			bool in_view = !(tx + fw <= out_box.x || tx >= out_box.x + out_box.width);
			if (!t->hiding_after_anim) {
				wlr_scene_node_set_enabled(&t->scene_tree->node, in_view);
			}
			if (fabs(t->anim_x - tx) > 0.5 || fabs(t->anim_y - ty) > 0.5) {
				t->animating_pos = true;
				start_anim_loop(server);
			} else {
				wlr_scene_node_set_position(&t->scene_tree->node, (int)tx, (int)ty);
			}

			wlr_xdg_toplevel_set_size(t->xdg_toplevel, w, col_h);
			cur_x += fw + TILING_GAP;
		}
	}
	wl_display_flush_clients(server->wl_display);
}

static void update_toplevel_blur(struct wm_toplevel *t);
static void opacity_iter(struct wlr_scene_buffer *buffer, int sx, int sy, void *data);
static void apply_toplevel_opacity(struct wm_toplevel *t);
static void apply_overview_scale(struct wm_toplevel *t, double scale);
static void update_toplevel_decorations(struct wm_toplevel *toplevel);
static struct wm_toplevel *focused_wm_toplevel(struct wm_server *server);


static void effective_output_box(struct wm_server *server, struct wm_output *out, struct wlr_box *ob) {
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, ob);
	if (out->bar_enabled && ob->height > BAR_H + 64) {
		ob->y += BAR_H;
		ob->height -= BAR_H;
	}
}

#ifndef HAVE_PANGO
static void fb_draw_text(uint32_t *px, int stride_px, int bw, int bh, int x, int y, int scale, uint32_t col, const char *txt);
#endif

static struct wlr_buffer *render_bar_buffer(struct wm_server *server, struct wm_output *out, int w) {
	int h = BAR_H;
	if (w <= 0) return NULL;
	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return NULL;
	uint32_t *px = (uint32_t *)raw;

	float bg[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.94f};
	uint32_t bg_u32 = ((uint32_t)llround(bg[3] * 255.0f) << 24) |
		((uint32_t)llround(bg[0] * bg[3] * 255.0f) << 16) |
		((uint32_t)llround(bg[1] * bg[3] * 255.0f) << 8) |
		(uint32_t)llround(bg[2] * bg[3] * 255.0f);
	for (int i = 0; i < w * h; i++) px[i] = bg_u32;

	double used_gib = 0.0;
	FILE *mf = fopen("/proc/meminfo", "r");
	if (mf) {
		long mem_total = 0, mem_avail = 0;
		char line[128];
		while (fgets(line, sizeof(line), mf)) {
			if (sscanf(line, "MemTotal: %ld kB", &mem_total) == 1) continue;
			if (sscanf(line, "MemAvailable: %ld kB", &mem_avail) == 1) continue;
		}
		fclose(mf);
		if (mem_total > 0) used_gib = (double)(mem_total - mem_avail) / (1024.0 * 1024.0);
	}

	char left_txt[128];
	snprintf(left_txt, sizeof(left_txt), "RAM %.1f GiB  WS %d", used_gib, out->active_ws + 1);

	const char *layout_code = "US";
	struct wlr_keyboard *kb = wlr_seat_get_keyboard(server->seat);
	if (kb && kb->keymap) {
		xkb_layout_index_t grp = kb->modifiers.group;
		const char *lname = xkb_keymap_layout_get_name(kb->keymap, grp);
		if (lname) {
			if (strcasestr(lname, "Russian")) layout_code = "RU";
			else if (strcasestr(lname, "English")) layout_code = "US";
			else layout_code = lname;
		}
	}
	char lshort[8];
	snprintf(lshort, sizeof(lshort), "%.2s", layout_code);
	for (size_t i = 0; lshort[i]; i++) lshort[i] = (char)toupper((unsigned char)lshort[i]);

	time_t now = time(NULL);
	struct tm tm_now;
	localtime_r(&now, &tm_now);
	char time_str[16];
	strftime(time_str, sizeof(time_str), "%H:%M", &tm_now);

	int vol = __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE);
	char right_txt[128];
	if (vol >= 0) {
		snprintf(right_txt, sizeof(right_txt), "%s  VOL %d%%  %s", lshort, vol, time_str);
	} else {
		snprintf(right_txt, sizeof(right_txt), "%s  %s", lshort, time_str);
	}

	uint32_t fg = 0xFFE6E4E0;
#ifndef HAVE_PANGO
	fb_draw_text(px, w, w, h, 14, 7, 2, fg, left_txt);
	int rw = (int)strlen(right_txt) * 12;
	fb_draw_text(px, w, w, h, w - rw - 14, 7, 2, fg, right_txt);
#else
	(void)fg;
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = pango_font_description_from_string("Monospace 10");
	pango_layout_set_font_description(layout, desc);
	cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);
	pango_layout_set_text(layout, left_txt, -1);
	cairo_move_to(cr, 14, 6);
	pango_cairo_show_layout(cr, layout);
	pango_layout_set_text(layout, right_txt, -1);
	int tw = 0, th = 0;
	pango_layout_get_pixel_size(layout, &tw, &th);
	cairo_move_to(cr, w - tw - 14, 6);
	pango_cairo_show_layout(cr, layout);
	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw;
	buf->width = w;
	buf->height = h;
	buf->stride = stride;
	return &buf->base;
}

static void update_output_bar(struct wm_server *server, struct wm_output *out) {
	if (!out->bar_enabled) {
		if (out->bar_node) {
			wlr_scene_node_destroy(&out->bar_node->node);
			out->bar_node = NULL;
		}
		return;
	}
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;
	struct wlr_buffer *buf = render_bar_buffer(server, out, ob.width);
	if (!buf) return;
	if (!out->bar_node) {
		out->bar_node = wlr_scene_buffer_create(&server->scene->tree, buf);
	} else {
		wlr_scene_buffer_set_buffer(out->bar_node, buf);
	}
	wlr_buffer_drop(buf);
	wlr_scene_node_set_position(&out->bar_node->node, ob.x, ob.y);
	wlr_scene_node_raise_to_top(&out->bar_node->node);
	if (server->launcher_tree) wlr_scene_node_raise_to_top(&server->launcher_tree->node);
	if (server->switcher_tree) wlr_scene_node_raise_to_top(&server->switcher_tree->node);
	if (server->ss_tree) wlr_scene_node_raise_to_top(&server->ss_tree->node);
}

static void apply_output_warmth(struct wm_server *server, struct wm_output *out);

static int bar_timer_cb(void *data) {
	struct wm_server *server = data;
	server->bar_tick++;
	bool any_bar = false;
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (out->bar_enabled) {
			any_bar = true;
			update_output_bar(server, out);
		apply_output_warmth(server, out);
		}
	}
	if (any_bar && (server->bar_tick % 2 == 0)) {
		struct wm_task *t = calloc(1, sizeof(*t));
		if (t) {
			t->type = TASK_POLL_VOL;
			pthread_mutex_lock(&server->queue_mutex);
			if (server->task_tail) server->task_tail->next = t;
			else server->task_head = t;
			server->task_tail = t;
			pthread_cond_signal(&server->queue_cond);
			pthread_mutex_unlock(&server->queue_mutex);
		}
	}
	wl_event_source_timer_update(server->bar_timer, 1000);
	return 0;
}

static int anim_timer_cb(void *data) {
	struct wm_server *server = data;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	double dt = (now.tv_sec - server->last_anim_time.tv_sec) +
		(now.tv_nsec - server->last_anim_time.tv_nsec) / 1e9;
	server->last_anim_time = now;
	if (dt <= 0.0 || dt > 0.05) dt = 0.008;

	bool any_active = false;

	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (out->ws_scroll_animating) {
			out->ws_scroll_animating = step_spring(
				&out->ws_scroll_y,
				out->target_ws_scroll_y,
				&out->ws_scroll_vy,
				&server->cfg.anims.workspace_switch,
				dt
			);
			if (out->ws_canvas_tree) {
				struct wlr_box ob;
				wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
				wlr_scene_node_set_position(&out->ws_canvas_tree->node, ob.x, ob.y - (int)llround(out->ws_scroll_y));
			}
			if (out->ws_scroll_animating) any_active = true;
		}
		if (out->scroll_animating) {
			out->scroll_animating = step_spring(
				&out->scroll_x,
				out->target_scroll_x,
				&out->scroll_vx,
				&server->cfg.anims.horizontal_view_movement,
				dt
			);
			if (out->scroll_animating) any_active = true;
		}
	}

	if (server->tiling_mode && !server->overview_mode) {
		wl_list_for_each(out, &server->outputs, link) {
			struct wlr_box out_box;
			effective_output_box(server, out, &out_box);
			int count = 0;
			struct wm_toplevel *t;
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (!t->minimized && output_for_toplevel(t) == out && t->workspace == out->active_ws) count++;
			}
			if (count == 0) continue;
			int col_w = (int)llround((out_box.width - 2 * TILING_GAP) * 0.6) - 2 * TILING_ACTIVE_BORDER_PX;
			if (col_w < 120) col_w = 120;
			int full_col_w = col_w + 2 * TILING_ACTIVE_BORDER_PX;

			double cur_x = 0.0;
			if (count == 1) {
				wl_list_for_each(t, &server->tile_order, tile_link) {
					if (!t->minimized && !t->force_floating && output_for_toplevel(t) == out && t->workspace == out->active_ws) {
						int w = (t->tile_width > 0) ? t->tile_width : col_w;
						int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
						if (w < 120) w = 120;
						if (w > max_w) w = max_w;
						int fw = w + 2 * TILING_ACTIVE_BORDER_PX;
						double view_w = out_box.width - 2 * TILING_GAP;
						if (fw < view_w) cur_x = (view_w - fw) / 2.0;
						break;
					}
				}
			}
			int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (t->minimized || t->force_floating || output_for_toplevel(t) != out || t->workspace != out->active_ws) continue;
				int w = (t->tile_width > 0) ? t->tile_width : col_w;
				if (w < 120) w = 120;
				if (w > max_w) w = max_w;
				int fw = w + 2 * TILING_ACTIVE_BORDER_PX;
				t->target_x = out_box.x + TILING_GAP + cur_x - out->scroll_x;
				t->target_y = out_box.y + TILING_GAP;
				if (out->scroll_animating && !(t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE)) {
					t->anim_x = t->target_x;
					t->anim_y = t->target_y;
					bool in_view = !(t->anim_x + fw <= out_box.x || t->anim_x >= out_box.x + out_box.width);
					if (!t->hiding_after_anim) wlr_scene_node_set_enabled(&t->scene_tree->node, in_view);
					wlr_scene_node_set_position(&t->scene_tree->node, (int)t->anim_x, (int)t->anim_y);
				}
				cur_x += fw + TILING_GAP;
			}
			(void)full_col_w;
		}
	}

	for (int i = 0; i < 4; i++) {
		if (server->resize_borders[i]) wlr_scene_rect_set_color(server->resize_borders[i], server->cfg.accent_color);
	}
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->animating_alpha) {
			struct wm_anim_spec fade_spec = { .stiffness = 520.0, .damping_ratio = 1.0, .epsilon = 0.02 };
			t->animating_alpha = step_spring(&t->anim_alpha, t->target_alpha, &t->vel_alpha, &fade_spec, dt);
			apply_toplevel_opacity(t);
			if (t->animating_alpha) {
				any_active = true;
			} else if (t->closing) {
				t->closing = false;
				wlr_scene_node_set_enabled(&t->scene_tree->node, false);
				wlr_xdg_toplevel_send_close(t->xdg_toplevel);
			}
		}
		if (t->animating_pos) {
			bool ax = step_spring(&t->anim_x, t->target_x, &t->vel_x, &t->pos_anim_spec, dt);
			bool ay = step_spring(&t->anim_y, t->target_y, &t->vel_y, &t->pos_anim_spec, dt);
			t->animating_pos = ax || ay;
			int nx = (int)llround(t->anim_x);
			int ny = (int)llround(t->anim_y);
			if (nx != t->scene_tree->node.x || ny != t->scene_tree->node.y) {
				wlr_scene_node_set_position(&t->scene_tree->node, nx, ny);
			}
			update_toplevel_blur(t);
			if (t->animating_pos) {
				any_active = true;
			} else if (t->hiding_after_anim) {
				t->hiding_after_anim = false;
				wlr_scene_node_set_enabled(&t->scene_tree->node, false);
			}
		}
	}

	struct wm_anim_spec ui_spec = { .stiffness = 380.0, .damping_ratio = 0.92, .epsilon = 0.001 };
	if ((server->launcher_active || server->ln_closing) && server->launcher_tree && (server->ln_animating || server->ln_animating_alpha)) {
		if (server->ln_animating) {
			server->ln_animating = step_spring(&server->ln_anim_y, server->ln_target_y, &server->ln_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->launcher_tree->node, server->launcher_tree->node.x, (int)llround(server->ln_anim_y));
			if (server->ln_animating) any_active = true;
		}
		if (server->ln_animating_alpha) {
			double ln_ta = server->ln_closing ? 0.0 : 1.0;
			server->ln_animating_alpha = step_spring(&server->ln_alpha, ln_ta, &server->ln_vel_alpha, &ui_spec, dt);
			float a = (float)server->ln_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->launcher_tree->node, opacity_iter, &a);
			if (server->ln_animating_alpha) {
				any_active = true;
			} else if (server->ln_closing) {
				server->ln_closing = false;
				server->launcher_active = false;
				if (server->launcher_tree) {
					wlr_scene_node_destroy(&server->launcher_tree->node);
					server->launcher_tree = NULL;
				}
			}
		}
	}
	if ((server->switcher_active || server->sw_closing) && server->switcher_tree && (server->sw_animating || server->sw_animating_alpha)) {
		if (server->sw_animating) {
			server->sw_animating = step_spring(&server->sw_anim_y, server->sw_target_y, &server->sw_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->switcher_tree->node, server->switcher_tree->node.x, (int)llround(server->sw_anim_y));
			if (server->sw_animating) any_active = true;
		}
		if (server->sw_animating_alpha) {
			double sw_ta = server->sw_closing ? 0.0 : 1.0;
			server->sw_animating_alpha = step_spring(&server->sw_alpha, sw_ta, &server->sw_vel_alpha, &ui_spec, dt);
			float a = (float)server->sw_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->switcher_tree->node, opacity_iter, &a);
			if (server->sw_bg_rect) {
				float c[4] = {0.10f, 0.10f, 0.11f, 0.92f * a};
				float p[4] = {c[0]*c[3], c[1]*c[3], c[2]*c[3], c[3]};
				wlr_scene_rect_set_color(server->sw_bg_rect, p);
			}
			if (server->sw_bdr_rect) {
				float c[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.70f * a};
				float p[4] = {c[0]*c[3], c[1]*c[3], c[2]*c[3], c[3]};
				wlr_scene_rect_set_color(server->sw_bdr_rect, p);
			}
			if (server->sw_hl_rect) {
				float c[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.35f * a};
				float p[4] = {c[0]*c[3], c[1]*c[3], c[2]*c[3], c[3]};
				wlr_scene_rect_set_color(server->sw_hl_rect, p);
			}
			if (server->sw_animating_alpha) {
				any_active = true;
			} else if (server->sw_closing) {
				server->sw_closing = false;
				server->switcher_active = false;
				if (server->switcher_tree) {
					wlr_scene_node_destroy(&server->switcher_tree->node);
					server->switcher_tree = NULL;
					server->sw_bdr_rect = NULL;
					server->sw_bg_rect = NULL;
					server->sw_hl_rect = NULL;
				}
			}
		}
	}
	if (server->ov_animating_scale) {
		double target_al = server->ov_closing ? 0.0 : 1.0;
		server->ov_animating_scale = step_spring(&server->ov_alpha, target_al, &server->ov_vel_alpha, &ui_spec, dt);
		float a = (float)server->ov_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->overview_tree) {
			wlr_scene_node_for_each_buffer(&server->overview_tree->node, opacity_iter, &a);
			if (server->ov_bg_rect) {
				float bgc[4] = {server->cfg.canvas_color[0] * 0.7f, server->cfg.canvas_color[1] * 0.7f, server->cfg.canvas_color[2] * 0.7f, 0.94f * a};
				float bgp[4] = {bgc[0]*bgc[3], bgc[1]*bgc[3], bgc[2]*bgc[3], bgc[3]};
				wlr_scene_rect_set_color(server->ov_bg_rect, bgp);
			}
			if (server->ov_ws_bdr_rect) {
				float bc[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.80f * a};
				float bp[4] = {bc[0]*bc[3], bc[1]*bc[3], bc[2]*bc[3], bc[3]};
				wlr_scene_rect_set_color(server->ov_ws_bdr_rect, bp);
			}
			for (int wi = 0; wi < MAX_WORKSPACES; wi++) {
				if (server->ov_ws_bg_rects[wi]) {
					float wc[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.95f * a};
					float wp[4] = {wc[0]*wc[3], wc[1]*wc[3], wc[2]*wc[3], wc[3]};
					wlr_scene_rect_set_color(server->ov_ws_bg_rects[wi], wp);
				}
			}
		}
		if (server->ov_animating_scale) {
			any_active = true;
		} else if (server->ov_closing) {
			server->ov_closing = false;
			if (server->overview_tree) {
				wlr_scene_node_destroy(&server->overview_tree->node);
				server->overview_tree = NULL;
				server->ov_bg_rect = NULL;
				server->ov_ws_bdr_rect = NULL;
				memset(server->ov_ws_bg_rects, 0, sizeof(server->ov_ws_bg_rects));
			}
		}
	}

	if (any_active) {
		wl_list_for_each(out, &server->outputs, link) {
			wlr_output_schedule_frame(out->wlr_output);
		}
		wl_event_source_timer_update(server->anim_timer, ANIM_TICK_MS);
	} else {
		server->anim_running = false;
	}
	return 0;
}

static struct wlr_buffer *load_icon_by_name(const char *raw_icon) {
	if (!raw_icon || !raw_icon[0]) return NULL;

	char icon_name[512];
	snprintf(icon_name, sizeof(icon_name), "%s", raw_icon);
	size_t ilen = strlen(icon_name);
	if (ilen >= 2 && ((icon_name[0] == '"' && icon_name[ilen - 1] == '"') ||
	    (icon_name[0] == '\'' && icon_name[ilen - 1] == '\''))) {
		icon_name[ilen - 1] = '\0';
		memmove(icon_name, icon_name + 1, ilen - 1);
	}

	if (icon_name[0] == '~' && icon_name[1] == '/') {
		const char *home = getenv("HOME");
		if (home && home[0]) {
			char expanded[512];
			snprintf(expanded, sizeof(expanded), "%s%s", home, icon_name + 1);
			snprintf(icon_name, sizeof(icon_name), "%s", expanded);
		}
	}

	if (icon_name[0] == '/') {
		struct wlr_buffer *b = try_load_icon_file(icon_name);
		if (b) return b;
		const char *pexts[] = {".png", ".svg", ".jpg", ".jpeg", ".ico"};
		for (size_t e = 0; e < 5; e++) {
			char with_ext[544];
			snprintf(with_ext, sizeof(with_ext), "%s%s", icon_name, pexts[e]);
			b = try_load_icon_file(with_ext);
			if (b) return b;
		}
		return NULL;
	}

	const char *papirus_dirs[] = {
		"/usr/share/icons/Papirus/64x64/apps",
		"/usr/share/icons/Papirus-Dark/64x64/apps",
		"/usr/share/icons/Papirus/48x48/apps",
		"/usr/share/icons/Papirus/scalable/apps",
	};
	const char *exts[] = {".svg", ".png"};
	char candidate[512];

	for (size_t d = 0; d < 4; d++) {
		for (size_t e = 0; e < 2; e++) {
			snprintf(candidate, sizeof(candidate), "%s/%s%s", papirus_dirs[d], icon_name, exts[e]);
			struct wlr_buffer *b = try_load_icon_file(candidate);
			if (b) return b;
		}
	}

	const char *home = getenv("HOME");
	char user_icons[512] = "", dot_icons[512] = "";
	if (home && home[0]) {
		snprintf(user_icons, sizeof(user_icons), "%s/.local/share/icons", home);
		snprintf(dot_icons, sizeof(dot_icons), "%s/.icons", home);
	}
	const char *roots[] = {"/usr/share/icons", user_icons, dot_icons};
	const char *sizes[] = {"64x64", "48x48", "128x128", "256x256", "512x512", "scalable", "32x32", "24x24", "16x16"};

	for (size_t r = 0; r < 3; r++) {
		if (!roots[r][0]) continue;
		DIR *td = opendir(roots[r]);
		if (!td) continue;
		struct dirent *theme;
		while ((theme = readdir(td)) != NULL) {
			if (theme->d_name[0] == '.') continue;
			for (size_t s = 0; s < 9; s++) {
				for (size_t e = 0; e < 2; e++) {
					snprintf(candidate, sizeof(candidate), "%s/%s/%s/apps/%s%s",
						roots[r], theme->d_name, sizes[s], icon_name, exts[e]);
					struct wlr_buffer *b = try_load_icon_file(candidate);
					if (b) {
						closedir(td);
						return b;
					}
				}
			}
		}
		closedir(td);
	}
	return NULL;
}

static void clean_desktop_exec(const char *raw, char *out, size_t out_sz) {
	size_t j = 0;
	for (size_t i = 0; raw[i] && j + 1 < out_sz; i++) {
		if (raw[i] == '%' && raw[i + 1]) {
			i++;
			continue;
		}
		out[j++] = raw[i];
	}
	out[j] = '\0';
	char *t = trim_str(out);
	if (t != out) memmove(out, t, strlen(t) + 1);
}

static int cmp_app_entry(const void *a, const void *b) {
	const struct wm_app_entry *ea = a;
	const struct wm_app_entry *eb = b;
	return strcasecmp(ea->name, eb->name);
}

static void scan_desktop_apps(struct wm_server *server) {
	if (__atomic_exchange_n(&server->apps_scanned, true, __ATOMIC_ACQ_REL)) return;
	if (server->apps_loaded) return;
	server->apps_loaded = true;
	server->app_count = 0;

	const char *home = getenv("HOME");
	char user_apps[512] = "";
	if (home && home[0]) snprintf(user_apps, sizeof(user_apps), "%s/.local/share/applications", home);
	const char *dirs[] = {"/usr/share/applications", user_apps, "/usr/local/share/applications"};

	for (size_t d = 0; d < 3; d++) {
		if (!dirs[d][0]) continue;
		DIR *dir = opendir(dirs[d]);
		if (!dir) continue;
		struct dirent *ent;
		while ((ent = readdir(dir)) != NULL && server->app_count < MAX_LAUNCHER_APPS) {
			size_t len = strlen(ent->d_name);
			if (len <= 8 || strcmp(ent->d_name + len - 8, ".desktop") != 0) continue;
			char path[512];
			snprintf(path, sizeof(path), "%s/%s", dirs[d], ent->d_name);
			FILE *f = fopen(path, "r");
			if (!f) continue;

			bool in_entry = false, hidden = false;
			char name[128] = "", exec[256] = "", icon[256] = "";
			char line[512];
			while (fgets(line, sizeof(line), f)) {
				char *p = trim_str(line);
				if (*p == '[') {
					if (in_entry) break;
					in_entry = (strcmp(p, "[Desktop Entry]") == 0);
					continue;
				}
				if (!in_entry) continue;
				if (strncmp(p, "Name=", 5) == 0 && !name[0]) {
					snprintf(name, sizeof(name), "%s", trim_str(p + 5));
				} else if (strncmp(p, "Exec=", 5) == 0 && !exec[0]) {
					clean_desktop_exec(trim_str(p + 5), exec, sizeof(exec));
				} else if (strncmp(p, "Icon=", 5) == 0 && !icon[0]) {
					snprintf(icon, sizeof(icon), "%s", trim_str(p + 5));
				} else if (strcmp(p, "NoDisplay=true") == 0 || strcmp(p, "Hidden=true") == 0) {
					hidden = true;
				}
			}
			fclose(f);
			if (!hidden && name[0] && exec[0]) {
				struct wm_app_entry *e = &server->apps[server->app_count++];
				snprintf(e->name, sizeof(e->name), "%s", name);
				snprintf(e->exec, sizeof(e->exec), "%s", exec);
				snprintf(e->icon, sizeof(e->icon), "%s", icon);
				e->icon_buf = NULL;
			}
		}
		closedir(dir);
	}
	qsort(server->apps, (size_t)server->app_count, sizeof(server->apps[0]), cmp_app_entry);
	wlr_log(WLR_INFO, "Launcher indexed %d .desktop applications", server->app_count);
	malloc_trim(0);
}

static bool str_icontains(const char *hay, const char *needle) {
	if (!needle || !needle[0]) return true;
	size_t nlen = strlen(needle);
	for (const char *p = hay; *p; p++) {
		if (strncasecmp(p, needle, nlen) == 0) return true;
	}
	return false;
}

static int filter_launcher_apps(
	struct wm_server *server,
	int *out_indices,
	int max_out
) {
	int n = 0;
	for (int i = 0; i < server->app_count && n < max_out; i++) {
		if (str_icontains(server->apps[i].name, server->launcher_query) ||
		    str_icontains(server->apps[i].exec, server->launcher_query)) {
			out_indices[n++] = i;
		}
	}
	return n;
}

#ifndef HAVE_PANGO
static const uint8_t FONT_5X7[][5] = {
	{0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x5f,0x00,0x00},
	{0x00,0x07,0x00,0x07,0x00},
	{0x14,0x7f,0x14,0x7f,0x14},
	{0x24,0x2a,0x7f,0x2a,0x12},
	{0x23,0x13,0x08,0x64,0x62},
	{0x36,0x49,0x55,0x22,0x50},
	{0x00,0x05,0x03,0x00,0x00},
	{0x00,0x1c,0x22,0x41,0x00},
	{0x00,0x41,0x22,0x1c,0x00},
	{0x14,0x08,0x3e,0x08,0x14},
	{0x08,0x08,0x3e,0x08,0x08},
	{0x00,0x50,0x30,0x00,0x00},
	{0x08,0x08,0x08,0x08,0x08},
	{0x00,0x60,0x60,0x00,0x00},
	{0x20,0x10,0x08,0x04,0x02},
	{0x3e,0x51,0x49,0x45,0x3e},
	{0x00,0x42,0x7f,0x40,0x00},
	{0x42,0x61,0x51,0x49,0x46},
	{0x21,0x41,0x45,0x4b,0x31},
	{0x18,0x14,0x12,0x7f,0x10},
	{0x27,0x45,0x45,0x45,0x39},
	{0x3c,0x4a,0x49,0x49,0x30},
	{0x01,0x71,0x09,0x05,0x03},
	{0x36,0x49,0x49,0x49,0x36},
	{0x06,0x49,0x49,0x29,0x1e},
	{0x00,0x36,0x36,0x00,0x00},
	{0x00,0x56,0x36,0x00,0x00},
	{0x08,0x14,0x22,0x41,0x00},
	{0x14,0x14,0x14,0x14,0x14},
	{0x00,0x41,0x22,0x14,0x08},
	{0x02,0x01,0x51,0x09,0x06},
	{0x32,0x49,0x79,0x41,0x3e},
	{0x7e,0x11,0x11,0x11,0x7e},
	{0x7f,0x49,0x49,0x49,0x36},
	{0x3e,0x41,0x41,0x41,0x22},
	{0x7f,0x41,0x41,0x22,0x1c},
	{0x7f,0x49,0x49,0x49,0x41},
	{0x7f,0x09,0x09,0x09,0x01},
	{0x3e,0x41,0x49,0x49,0x7a},
	{0x7f,0x08,0x08,0x08,0x7f},
	{0x00,0x41,0x7f,0x41,0x00},
	{0x20,0x40,0x41,0x3f,0x01},
	{0x7f,0x08,0x14,0x22,0x41},
	{0x7f,0x40,0x40,0x40,0x40},
	{0x7f,0x02,0x0c,0x02,0x7f},
	{0x7f,0x04,0x08,0x10,0x7f},
	{0x3e,0x41,0x41,0x41,0x3e},
	{0x7f,0x09,0x09,0x09,0x06},
	{0x3e,0x41,0x51,0x21,0x5e},
	{0x7f,0x09,0x19,0x29,0x46},
	{0x46,0x49,0x49,0x49,0x31},
	{0x01,0x01,0x7f,0x01,0x01},
	{0x3f,0x40,0x40,0x40,0x3f},
	{0x1f,0x20,0x40,0x20,0x1f},
	{0x3f,0x40,0x38,0x40,0x3f},
	{0x63,0x14,0x08,0x14,0x63},
	{0x07,0x08,0x70,0x08,0x07},
	{0x61,0x51,0x49,0x45,0x43},
	{0x00,0x7f,0x41,0x41,0x00},
	{0x02,0x04,0x08,0x10,0x20},
	{0x00,0x41,0x41,0x7f,0x00},
	{0x04,0x02,0x01,0x02,0x04},
	{0x40,0x40,0x40,0x40,0x40},
	{0x00,0x01,0x02,0x04,0x00},
	{0x20,0x54,0x54,0x54,0x78},
	{0x7f,0x48,0x44,0x44,0x38},
	{0x38,0x44,0x44,0x44,0x20},
	{0x38,0x44,0x44,0x48,0x7f},
	{0x38,0x54,0x54,0x54,0x18},
	{0x08,0x7e,0x09,0x01,0x02},
	{0x0c,0x52,0x52,0x52,0x3e},
	{0x7f,0x08,0x04,0x04,0x78},
	{0x00,0x44,0x7d,0x40,0x00},
	{0x20,0x40,0x44,0x3d,0x00},
	{0x7f,0x10,0x28,0x44,0x00},
	{0x00,0x41,0x7f,0x40,0x00},
	{0x7c,0x04,0x18,0x04,0x78},
	{0x7c,0x08,0x04,0x04,0x78},
	{0x38,0x44,0x44,0x44,0x38},
	{0x7c,0x14,0x14,0x14,0x08},
	{0x08,0x14,0x14,0x18,0x7c},
	{0x7c,0x08,0x04,0x04,0x08},
	{0x48,0x54,0x54,0x54,0x20},
	{0x04,0x3f,0x44,0x40,0x20},
	{0x3c,0x40,0x40,0x20,0x7c},
	{0x1c,0x20,0x40,0x20,0x1c},
	{0x3c,0x40,0x38,0x40,0x3c},
	{0x44,0x28,0x10,0x28,0x44},
	{0x0c,0x50,0x50,0x50,0x3c},
	{0x44,0x64,0x54,0x4c,0x44},
};

static void fb_fill_rect(
	uint32_t *px,
	int stride_px,
	int bw,
	int bh,
	int rx,
	int ry,
	int rw,
	int rh,
	uint32_t col
) {
	for (int y = ry; y < ry + rh; y++) {
		if (y < 0 || y >= bh) continue;
		for (int x = rx; x < rx + rw; x++) {
			if (x < 0 || x >= bw) continue;
			px[y * stride_px + x] = col;
		}
	}
}

static void fb_draw_text(
	uint32_t *px,
	int stride_px,
	int bw,
	int bh,
	int x,
	int y,
	int scale,
	uint32_t col,
	const char *txt
) {
	for (size_t i = 0; txt[i]; i++) {
		unsigned char c = (unsigned char)txt[i];
		if (c < 32 || c > 122) c = ' ';
		const uint8_t *glyph = FONT_5X7[c - 32];
		for (int gx = 0; gx < 5; gx++) {
			uint8_t bits = glyph[gx];
			for (int gy = 0; gy < 7; gy++) {
				if (bits & (1 << gy)) {
					fb_fill_rect(px, stride_px, bw, bh, x + gx * scale, y + gy * scale, scale, scale, col);
				}
			}
		}
		x += 6 * scale;
	}
}
#endif

static struct wlr_buffer *render_rounded_box_buf(
	int w,
	int h,
	int r,
	int bpx,
	const float bg[4],
	const float bdr[4]
) {
	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return NULL;
	uint32_t *px = (uint32_t *)raw;

	if (r < 0) r = 0;
	if (r > w / 2) r = w / 2;
	if (r > h / 2) r = h / 2;

	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			double dx = 0.0, dy = 0.0;
			if (x < r) dx = (r - 0.5) - x;
			else if (x >= w - r) dx = x - (w - r - 0.5);
			if (y < r) dy = (r - 0.5) - y;
			else if (y >= h - r) dy = y - (h - r - 0.5);

			double outer_cov = 1.0;
			double bdr_cov = 0.0;
			if (dx > 0.0 && dy > 0.0) {
				double dist = sqrt(dx * dx + dy * dy);
				outer_cov = (double)r - dist + 0.5;
				if (outer_cov < 0.0) outer_cov = 0.0;
				if (outer_cov > 1.0) outer_cov = 1.0;
				double inner_cov = dist - (double)(r - bpx) + 0.5;
				if (inner_cov < 0.0) inner_cov = 0.0;
				if (inner_cov > 1.0) inner_cov = 1.0;
				bdr_cov = outer_cov < inner_cov ? outer_cov : inner_cov;
			} else {
				if (x < bpx || x >= w - bpx || y < bpx || y >= h - bpx) bdr_cov = 1.0;
			}

			if (outer_cov > 0.001) {
				double bg_cov = outer_cov - bdr_cov;
				if (bg_cov < 0.0) bg_cov = 0.0;
				double r_f = bg[0] * bg[3] * bg_cov + bdr[0] * bdr[3] * bdr_cov;
				double g_f = bg[1] * bg[3] * bg_cov + bdr[1] * bdr[3] * bdr_cov;
				double b_f = bg[2] * bg[3] * bg_cov + bdr[2] * bdr[3] * bdr_cov;
				double a_f = bg[3] * bg_cov + bdr[3] * bdr_cov;
				uint8_t A = (uint8_t)llround(fmin(1.0, a_f) * 255.0);
				uint8_t R = (uint8_t)llround(fmin(1.0, r_f) * 255.0);
				uint8_t G = (uint8_t)llround(fmin(1.0, g_f) * 255.0);
				uint8_t B = (uint8_t)llround(fmin(1.0, b_f) * 255.0);
				px[y * w + x] = ((uint32_t)A << 24) | ((uint32_t)R << 16) | ((uint32_t)G << 8) | B;
			}
		}
	}

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw;
	buf->width = w;
	buf->height = h;
	buf->stride = stride;
	return &buf->base;
}

static struct wlr_buffer *render_launcher_canvas(
	struct wm_server *server,
	int w,
	int h,
	const int *matches,
	int match_count
) {
#ifdef HAVE_PANGO
	cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
	cairo_t *cr = cairo_create(surf);

	cairo_set_source_rgba(cr, 0.09, 0.09, 0.10, 0.95);
	cairo_rectangle(cr, 0, 0, w, h);
	cairo_fill(cr);
	cairo_set_source_rgba(cr, 0.42, 0.42, 0.45, 0.95);
	cairo_set_line_width(cr, 1.0);
	cairo_rectangle(cr, 0.5, 0.5, w - 1.0, h - 1.0);
	cairo_stroke(cr);

	cairo_set_source_rgba(cr, 0.14, 0.15, 0.17, 1.0);
	cairo_rectangle(cr, 12, 12, w - 24, 34);
	cairo_fill(cr);

	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = pango_font_description_from_string("Sans 11");
	pango_layout_set_font_description(layout, desc);

	char search_txt[160];
	if (server->launcher_query[0]) {
		snprintf(search_txt, sizeof(search_txt), "> %s_", server->launcher_query);
		cairo_set_source_rgba(cr, 0.92, 0.93, 0.95, 1.0);
	} else {
		snprintf(search_txt, sizeof(search_txt), "> Search apps...");
		cairo_set_source_rgba(cr, 0.50, 0.52, 0.56, 1.0);
	}
	pango_layout_set_text(layout, search_txt, -1);
	cairo_move_to(cr, 22, 19);
	pango_cairo_show_layout(cr, layout);

	for (int i = 0; i < match_count; i++) {
		int ry = 56 + i * 38;
		if (i + server->launcher_scroll == server->launcher_sel) {
			cairo_set_source_rgba(cr, server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.35);
			cairo_rectangle(cr, 12, ry, w - 24, 34);
			cairo_fill(cr);
		}
		struct wm_app_entry *app = &server->apps[matches[i]];
		cairo_set_source_rgba(cr, 0.90, 0.91, 0.93, 1.0);
		pango_layout_set_text(layout, app->name, -1);
		cairo_move_to(cr, 52, ry + 7);
		pango_cairo_show_layout(cr, layout);
	}

	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_surface_flush(surf);

	size_t stride = (size_t)cairo_image_surface_get_stride(surf);
	uint8_t *copy = malloc(stride * (size_t)h);
	memcpy(copy, cairo_image_surface_get_data(surf), stride * (size_t)h);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = copy;
	buf->width = w;
	buf->height = h;
	buf->stride = stride;
	return &buf->base;
#else
	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return NULL;
	uint32_t *px = (uint32_t *)raw;

	int r = server->cfg.corner_radius;
	int bpx_ln = 2;
	float ln_bg[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.94f};
	float ln_bdr[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.82f};
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			double dx = 0.0, dy = 0.0;
			if (x < r) dx = (r - 0.5) - x;
			else if (x >= w - r) dx = x - (w - r - 0.5);
			if (y < r) dy = (r - 0.5) - y;
			else if (y >= h - r) dy = y - (h - r - 0.5);
			double outer_cov = 1.0, bdr_cov = 0.0;
			if (dx > 0.0 && dy > 0.0) {
				double dist = sqrt(dx * dx + dy * dy);
				outer_cov = (double)r - dist + 0.5;
				if (outer_cov < 0.0) outer_cov = 0.0;
				if (outer_cov > 1.0) outer_cov = 1.0;
				double inner_cov = dist - (double)(r - bpx_ln) + 0.5;
				if (inner_cov < 0.0) inner_cov = 0.0;
				if (inner_cov > 1.0) inner_cov = 1.0;
				bdr_cov = outer_cov < inner_cov ? outer_cov : inner_cov;
			} else {
				if (x < bpx_ln || x >= w - bpx_ln || y < bpx_ln || y >= h - bpx_ln) bdr_cov = 1.0;
			}
			if (outer_cov > 0.001) {
				double bg_cov = outer_cov - bdr_cov;
				if (bg_cov < 0.0) bg_cov = 0.0;
				double rf = ln_bg[0] * ln_bg[3] * bg_cov + ln_bdr[0] * ln_bdr[3] * bdr_cov;
				double gf = ln_bg[1] * ln_bg[3] * bg_cov + ln_bdr[1] * ln_bdr[3] * bdr_cov;
				double bf = ln_bg[2] * ln_bg[3] * bg_cov + ln_bdr[2] * ln_bdr[3] * bdr_cov;
				double af = ln_bg[3] * bg_cov + ln_bdr[3] * bdr_cov;
				uint8_t A = (uint8_t)llround(fmin(1.0, af) * 255.0);
				uint8_t R = (uint8_t)llround(fmin(1.0, rf) * 255.0);
				uint8_t G = (uint8_t)llround(fmin(1.0, gf) * 255.0);
				uint8_t B = (uint8_t)llround(fmin(1.0, bf) * 255.0);
				px[y * w + x] = ((uint32_t)A << 24) | ((uint32_t)R << 16) | ((uint32_t)G << 8) | B;
			}
		}
	}
	fb_fill_rect(px, w, w, h, 12, 12, w - 24, 34, 0xFF24262B);

	char search_txt[160];
	if (server->launcher_query[0]) {
		snprintf(search_txt, sizeof(search_txt), "> %s_", server->launcher_query);
		fb_draw_text(px, w, w, h, 22, 22, 2, 0xFFEAECEF, search_txt);
	} else {
		fb_draw_text(px, w, w, h, 22, 22, 2, 0xFF80858E, "> Search apps...");
	}

	for (int i = 0; i < match_count; i++) {
		int ry = 56 + i * 38;
		if (i + server->launcher_scroll == server->launcher_sel) {
			float ha = 0.48f;
			float hr = ln_bg[0] * (1.0f - ha) + server->cfg.accent_color[0] * ha;
			float hg = ln_bg[1] * (1.0f - ha) + server->cfg.accent_color[1] * ha;
			float hb = ln_bg[2] * (1.0f - ha) + server->cfg.accent_color[2] * ha;
			float oa = 0.96f;
			uint32_t hl_u32 = ((uint32_t)llround(oa * 255.0f) << 24) |
				((uint32_t)llround(hr * oa * 255.0f) << 16) |
				((uint32_t)llround(hg * oa * 255.0f) << 8) |
				(uint32_t)llround(hb * oa * 255.0f);
			fb_fill_rect(px, w, w, h, 12, ry, w - 24, 34, hl_u32);
		}
		struct wm_app_entry *app = &server->apps[matches[i]];
		fb_draw_text(px, w, w, h, 52, ry + 10, 2, 0xFFE5E7EB, app->name);
	}

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw;
	buf->width = w;
	buf->height = h;
	buf->stride = stride;
	return &buf->base;
#endif
}

static void expand_user_path(const char *in, char *out, size_t out_sz) {
	if (in[0] == '~' && in[1] == '/') {
		const char *home = getenv("HOME");
		if (home && home[0]) {
			snprintf(out, out_sz, "%s%s", home, in + 1);
			return;
		}
	}
	snprintf(out, out_sz, "%s", in);
}

static struct wlr_buffer *load_wallpaper_buffer(const char *raw_path, bool blur) {
	if (!raw_path || !raw_path[0]) return NULL;
	char path[512];
	expand_user_path(raw_path, path, sizeof(path));
	if (access(path, R_OK) != 0) return NULL;

	struct wlr_buffer *buf = NULL;
#ifdef HAVE_GDK_PIXBUF
	GError *err = NULL;
	GdkPixbuf *pb = gdk_pixbuf_new_from_file(path, &err);
	if (!pb) {
		if (err) g_error_free(err);
		return NULL;
	}
	if (!gdk_pixbuf_get_has_alpha(pb)) {
		GdkPixbuf *a = gdk_pixbuf_add_alpha(pb, FALSE, 0, 0, 0);
		g_object_unref(pb);
		pb = a;
	}
	int w = gdk_pixbuf_get_width(pb);
	int h = gdk_pixbuf_get_height(pb);
	int rs = gdk_pixbuf_get_rowstride(pb);
	const guchar *px = gdk_pixbuf_get_pixels(pb);
	size_t stride = (size_t)w * 4;
	uint8_t *argb = malloc(stride * (size_t)h);
	if (argb) {
		for (int y = 0; y < h; y++) {
			const guchar *row = px + y * rs;
			for (int x = 0; x < w; x++) {
				argb[(size_t)y * stride + x * 4 + 0] = row[x * 4 + 2];
				argb[(size_t)y * stride + x * 4 + 1] = row[x * 4 + 1];
				argb[(size_t)y * stride + x * 4 + 2] = row[x * 4 + 0];
				argb[(size_t)y * stride + x * 4 + 3] = 255;
			}
		}
		struct wm_pixel_buffer *pbuf = calloc(1, sizeof(*pbuf));
		if (pbuf) {
			wlr_buffer_init(&pbuf->base, &pixel_buffer_impl, w, h);
			pbuf->data = argb;
			pbuf->width = w;
			pbuf->height = h;
			pbuf->stride = stride;
			buf = &pbuf->base;
		} else {
			free(argb);
		}
	}
	g_object_unref(pb);
#elif defined(HAVE_LIBPNG)
	size_t plen = strlen(path);
	if (plen > 4 && strcasecmp(path + plen - 4, ".svg") == 0) {
		buf = load_svg_via_rsvg(path);
	} else if (plen > 4 && strcasecmp(path + plen - 4, ".png") == 0) {
		buf = load_png_as_wlr_buffer(path);
	} else {
		int pipefd[2];
		if (pipe(pipefd) == 0) {
			pid_t pid = fork();
			if (pid == 0) {
				close(pipefd[0]);
				dup2(pipefd[1], STDOUT_FILENO);
				close(pipefd[1]);
				signal(SIGCHLD, SIG_DFL);
				execlp("ffmpeg", "ffmpeg", "-v", "quiet", "-i", path,
					"-vf", "scale='min(1920,iw)':'min(1080,ih)':force_original_aspect_ratio=decrease",
					"-f", "image2pipe", "-vcodec", "ppm", "-", (char *)NULL);
				_exit(127);
			}
			close(pipefd[1]);
			if (pid > 0) {
				FILE *fp = fdopen(pipefd[0], "rb");
				if (fp) {
					char magic[4] = "";
					int pw = 0, ph = 0, pmax = 0;
					if (fscanf(fp, "%3s %d %d %d", magic, &pw, &ph, &pmax) == 4 &&
					    strcmp(magic, "P6") == 0 && pw > 0 && ph > 0 && pw <= 8192 && ph <= 8192) {
						fgetc(fp);
						size_t rgb_sz = (size_t)pw * (size_t)ph * 3;
						uint8_t *rgb = malloc(rgb_sz);
						size_t stride = (size_t)pw * 4;
						uint8_t *argb = malloc(stride * (size_t)ph);
						if (rgb && argb && fread(rgb, 1, rgb_sz, fp) == rgb_sz) {
							for (size_t i = 0, npix = (size_t)pw * (size_t)ph; i < npix; i++) {
								argb[i * 4 + 0] = rgb[i * 3 + 2];
								argb[i * 4 + 1] = rgb[i * 3 + 1];
								argb[i * 4 + 2] = rgb[i * 3 + 0];
								argb[i * 4 + 3] = 255;
							}
							struct wm_pixel_buffer *pbuf = calloc(1, sizeof(*pbuf));
							if (pbuf) {
								wlr_buffer_init(&pbuf->base, &pixel_buffer_impl, pw, ph);
								pbuf->data = argb;
								pbuf->width = pw;
								pbuf->height = ph;
								pbuf->stride = stride;
								buf = &pbuf->base;
							} else free(argb);
						} else free(argb);
						free(rgb);
					}
					fclose(fp);
				} else close(pipefd[0]);
				waitpid(pid, NULL, 0);
			} else close(pipefd[0]);
		}
	}
#endif
	if (buf && blur) {
		struct wm_pixel_buffer *pb = wl_container_of(buf, pb, base);
		int bw = pb->width, bh = pb->height;
		uint8_t *tmp = malloc(pb->stride * (size_t)bh);
		if (tmp) {
			for (int pass = 0; pass < 3; pass++) {
				memcpy(tmp, pb->data, pb->stride * (size_t)bh);
				for (int y = 1; y < bh - 1; y++) {
					for (int x = 1; x < bw - 1; x++) {
						for (int c = 0; c < 3; c++) {
							int sum = 0;
							for (int dy = -1; dy <= 1; dy++) {
								for (int dx = -1; dx <= 1; dx++) {
									sum += tmp[(size_t)(y + dy) * pb->stride + (x + dx) * 4 + c];
								}
							}
							pb->data[(size_t)y * pb->stride + x * 4 + c] = (uint8_t)(sum / 9);
						}
					}
				}
			}
			free(tmp);
		}
	}
	malloc_trim(0);
	return buf;
}

static void update_toplevel_blur(struct wm_toplevel *t) { (void)t; }

static void apply_output_wallpaper(struct wm_output *output) {
	struct wm_server *server = output->server;
	struct wlr_box out_box;
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &out_box);
	if (out_box.width <= 0 || out_box.height <= 0) return;

	if (output->wp_buf == NULL) {
		const char *wp_path = server->cfg.wallpaper;
		for (int i = 0; i < server->cfg.output_cfg_count; i++) {
			if (strcmp(server->cfg.output_cfgs[i].name, output->wlr_output->name) == 0 &&
			    server->cfg.output_cfgs[i].wallpaper[0] != '\0') {
				wp_path = server->cfg.output_cfgs[i].wallpaper;
				break;
			}
		}
		output->wp_buf = load_wallpaper_buffer(wp_path, server->cfg.blur_wallpaper);
	}

	if (output->ws_canvas_tree == NULL) {
		output->ws_canvas_tree = wlr_scene_tree_create(server->bg_tree);
	} else {
		wlr_scene_node_destroy(&output->ws_canvas_tree->node);
		output->ws_canvas_tree = wlr_scene_tree_create(server->bg_tree);
		memset(output->ws_bg_nodes, 0, sizeof(output->ws_bg_nodes));
	}

	int ws_stride = out_box.height + WS_DIVIDER_PX;
	wlr_scene_node_set_position(
		&output->ws_canvas_tree->node,
		out_box.x,
		out_box.y - (int)llround(output->ws_scroll_y)
	);

	float COL_EMPTY_WS[4] = {
		server->cfg.canvas_color[0],
		server->cfg.canvas_color[1],
		server->cfg.canvas_color[2],
		1.0f
	};
	float COL_DIVIDER[4] = {
		server->cfg.canvas_color[0],
		server->cfg.canvas_color[1],
		server->cfg.canvas_color[2],
		1.0f
	};
	struct wlr_scene_rect *top_div = wlr_scene_rect_create(
		output->ws_canvas_tree, out_box.width, out_box.height, COL_DIVIDER
	);
	wlr_scene_node_set_position(&top_div->node, 0, -out_box.height);
	struct wlr_scene_rect *bot_div = wlr_scene_rect_create(
		output->ws_canvas_tree, out_box.width, out_box.height, COL_DIVIDER
	);
	wlr_scene_node_set_position(&bot_div->node, 0, MAX_WORKSPACES * ws_stride);

	for (int ws = 0; ws < MAX_WORKSPACES; ws++) {
		int wy = ws * ws_stride;
		if (output->wp_buf) {
			struct wlr_scene_buffer *sb = wlr_scene_buffer_create(output->ws_canvas_tree, output->wp_buf);
			int bw = output->wp_buf->width;
			int bh = output->wp_buf->height;
			if (bw > 0 && bh > 0) {
				double scale_x = (double)out_box.width / bw;
				double scale_y = (double)out_box.height / bh;
				double scale = scale_x > scale_y ? scale_x : scale_y;
				double src_w = out_box.width / scale;
				double src_h = out_box.height / scale;
				struct wlr_fbox src_box = {
					.x = (bw - src_w) / 2.0,
					.y = (bh - src_h) / 2.0,
					.width = src_w,
					.height = src_h,
				};
				wlr_scene_buffer_set_source_box(sb, &src_box);
			}
			wlr_scene_buffer_set_dest_size(sb, out_box.width, out_box.height);
			wlr_scene_node_set_position(&sb->node, 0, wy);
			output->ws_bg_nodes[ws] = sb;
		} else {
			struct wlr_scene_rect *bg = wlr_scene_rect_create(
				output->ws_canvas_tree, out_box.width, out_box.height, COL_EMPTY_WS
			);
			wlr_scene_node_set_position(&bg->node, 0, wy);
		}
		
		struct wlr_scene_rect *div = wlr_scene_rect_create(
			output->ws_canvas_tree, out_box.width, WS_DIVIDER_PX, COL_DIVIDER
		);
		wlr_scene_node_set_position(&div->node, 0, wy + out_box.height);
	}
}

static void ensure_output_in_config(const char *out_name) {
	const char *home = getenv("HOME");
	if (!home || !home[0] || !out_name || !out_name[0]) return;
	char path[512];
	snprintf(path, sizeof(path), "%s/.config/win/config.ini", home);
	FILE *f = fopen(path, "r");
	if (!f) return;

	char needle[96];
	snprintf(needle, sizeof(needle), "output.%s", out_name);
	bool found = false;
	char line[512];
	while (fgets(line, sizeof(line), f)) {
		if (strstr(line, needle) != NULL) {
			found = true;
			break;
		}
	}
	fclose(f);
	if (found) return;

	f = fopen(path, "a");
	if (!f) return;
	fprintf(
		f,
		"\n[display]\n"
		"# Automatically detected output %s\n"
		"output.%s = preferred 1.0 normal\n"
		"# wallpaper.%s = ~/Pictures/wallpaper.png\n",
		out_name,
		out_name,
		out_name
	);
	fclose(f);
}

static void scale_buffer_iter(
	struct wlr_scene_buffer *buffer,
	int sx,
	int sy,
	void *data
) {
	(void)sx;
	(void)sy;
	double *sc = data;
	if (*sc >= 0.99) {
		if (buffer->dst_width != 0 || buffer->dst_height != 0) {
			wlr_scene_buffer_set_dest_size(buffer, 0, 0);
		}
	} else {
		struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(buffer);
		int bw = ss ? ss->surface->current.width : (buffer->buffer ? buffer->buffer->width : 0);
		int bh = ss ? ss->surface->current.height : (buffer->buffer ? buffer->buffer->height : 0);
		if (bw > 0 && bh > 0) {
			int dw = (int)llround(bw * (*sc));
			int dh = (int)llround(bh * (*sc));
			if (dw < 1) dw = 1;
			if (dh < 1) dh = 1;
			if (buffer->dst_width != dw || buffer->dst_height != dh) {
				wlr_scene_buffer_set_dest_size(buffer, dw, dh);
			}
		}
	}
}

static void apply_overview_scale(struct wm_toplevel *t, double scale) {
	wlr_scene_node_for_each_buffer(&t->content_tree->node, scale_buffer_iter, &scale);
}

static void opacity_iter(
	struct wlr_scene_buffer *buffer,
	int sx,
	int sy,
	void *data
) {
	(void)sx;
	(void)sy;
	float *op = data;
	if (fabsf(buffer->opacity - *op) > 0.002f) {
		wlr_scene_buffer_set_opacity(buffer, *op);
	}
}

static void apply_toplevel_content_opacity(struct wm_toplevel *t) {
	float base_op = (t->rule_opacity >= 0.05f) ? t->rule_opacity : (t->active ? t->server->cfg.window_opacity : t->server->cfg.inactive_opacity);
	float op = (t->maximized || t->xdg_toplevel->current.fullscreen) ? 1.0f : base_op;
	if (op < 0.2f) op = 0.2f;
	if (op > 1.0f) op = 1.0f;
	float a = (float)(t->anim_alpha > 0.0 || t->animating_alpha ? t->anim_alpha : 1.0);
	if (a < 0.0f) a = 0.0f;
	if (a > 1.0f) a = 1.0f;
	float final_op = op * a;
	wlr_scene_node_for_each_buffer(&t->content_tree->node, opacity_iter, &final_op);
}

static void apply_toplevel_opacity(struct wm_toplevel *t) {
	float base_op = (t->rule_opacity >= 0.05f) ? t->rule_opacity : (t->active ? t->server->cfg.window_opacity : t->server->cfg.inactive_opacity);
	float op = (t->maximized || t->xdg_toplevel->current.fullscreen) ? 1.0f : base_op;
	if (op < 0.2f) op = 0.2f;
	if (op > 1.0f) op = 1.0f;
	float a = (float)(t->anim_alpha > 0.0 || t->animating_alpha ? t->anim_alpha : 1.0);
	if (a < 0.0f) a = 0.0f;
	if (a > 1.0f) a = 1.0f;
	float final_op = op * a;
	wlr_scene_node_for_each_buffer(&t->content_tree->node, opacity_iter, &final_op);

	const float *base_bcol = t->active
		? t->server->cfg.border_color
		: t->server->cfg.inactive_border_color;
	float bcol[4] = { base_bcol[0], base_bcol[1], base_bcol[2], base_bcol[3] * a };
	float bp[4] = { bcol[0] * bcol[3], bcol[1] * bcol[3], bcol[2] * bcol[3], bcol[3] };
	if (t->border_top) wlr_scene_rect_set_color(t->border_top, bp);
	if (t->border_bottom) wlr_scene_rect_set_color(t->border_bottom, bp);
	if (t->border_left) wlr_scene_rect_set_color(t->border_left, bp);
	if (t->border_right) wlr_scene_rect_set_color(t->border_right, bp);
	for (int i = 0; i < 4; i++) {
		if (t->border_corners[i] && fabsf(t->border_corners[i]->opacity - a) > 0.002f) {
			wlr_scene_buffer_set_opacity(t->border_corners[i], a);
		}
	}
}

static void update_toplevel_decorations(struct wm_toplevel *toplevel);
static struct wm_toplevel *focused_wm_toplevel(struct wm_server *server);

static void reload_runtime_config(struct wm_server *server) {
	load_config(server);
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		update_toplevel_decorations(t);
		apply_toplevel_opacity(t);
	}
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (out->wp_buf) {
			wlr_buffer_drop(out->wp_buf);
			out->wp_buf = NULL;
		}
		out->bar_enabled = server->cfg.output_bar;
		for (int i = 0; i < server->cfg.output_cfg_count; i++) {
			if (strcmp(server->cfg.output_cfgs[i].name, out->wlr_output->name) == 0 && server->cfg.output_cfgs[i].bar) {
				out->bar_enabled = true;
				break;
			}
		}
		apply_output_wallpaper(out);
		update_output_bar(server, out);
	}
	struct wm_keyboard *kb;
	wl_list_for_each(kb, &server->keyboards, link) {
		wlr_keyboard_set_repeat_info(kb->wlr_keyboard, server->cfg.repeat_rate, server->cfg.repeat_delay);
	}
	if (server->tiling_mode) {
		layout_tiling(server, focused_wm_toplevel(server));
	}
}

static int handle_config_inotify(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct wm_server *server = data;
	char buf[1024];
	bool changed = false;
	ssize_t n;
	while ((n = read(fd, buf, sizeof(buf))) > 0) {
		ssize_t off = 0;
		while (off < n) {
			struct inotify_event *ev = (struct inotify_event *)(buf + off);
			if (ev->len > 0 && strcmp(ev->name, "config.ini") == 0) {
				changed = true;
			}
			off += (ssize_t)sizeof(struct inotify_event) + (ssize_t)ev->len;
		}
	}
	if (changed) {
		wlr_log(WLR_INFO, "Detected config.ini change, reloading automatically");
		reload_runtime_config(server);
	}
	return 0;
}

static void init_config_watcher(struct wm_server *server) {
	const char *home = getenv("HOME");
	if (!home || !home[0]) return;
	char dir[512];
	snprintf(dir, sizeof(dir), "%s/.config/win", home);
	server->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (server->inotify_fd < 0) return;
	inotify_add_watch(server->inotify_fd, dir, IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE);
	server->inotify_source = wl_event_loop_add_fd(
		wl_display_get_event_loop(server->wl_display),
		server->inotify_fd,
		WL_EVENT_READABLE,
		handle_config_inotify,
		server
	);
}

static void hide_screenshot_ui(struct wm_server *server) {
	server->screenshot_mode = false;
	server->ss_dragging = false;
	if (server->ss_tree) {
		wlr_scene_node_destroy(&server->ss_tree->node);
		server->ss_tree = NULL;
	}
	memset(server->ss_dim, 0, sizeof(server->ss_dim));
	memset(server->ss_bdr, 0, sizeof(server->ss_bdr));
	wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
}

static void update_screenshot_ui(struct wm_server *server) {
	if (!server->screenshot_mode || !server->ss_tree) return;
	struct wlr_output *out = wlr_output_layout_output_at(server->output_layout, server->cursor->x, server->cursor->y);
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	int sx = server->ss_sel_x;
	int sy = server->ss_sel_y;
	int sw = server->ss_sel_w;
	int sh = server->ss_sel_h;
	if (sw <= 0 || sh <= 0) {
		wlr_scene_node_set_position(&server->ss_dim[0]->node, ob.x, ob.y);
		wlr_scene_rect_set_size(server->ss_dim[0], ob.width, ob.height);
		wlr_scene_node_set_enabled(&server->ss_dim[0]->node, true);
		for (int i = 1; i < 4; i++) wlr_scene_node_set_enabled(&server->ss_dim[i]->node, false);
		for (int i = 0; i < 4; i++) wlr_scene_node_set_enabled(&server->ss_bdr[i]->node, false);
		return;
	}

	
	wlr_scene_node_set_position(&server->ss_dim[0]->node, ob.x, ob.y);
	wlr_scene_rect_set_size(server->ss_dim[0], ob.width, sy > ob.y ? sy - ob.y : 0);
	wlr_scene_node_set_enabled(&server->ss_dim[0]->node, sy > ob.y);

	int by = sy + sh;
	int bh = (ob.y + ob.height) - by;
	wlr_scene_node_set_position(&server->ss_dim[1]->node, ob.x, by);
	wlr_scene_rect_set_size(server->ss_dim[1], ob.width, bh > 0 ? bh : 0);
	wlr_scene_node_set_enabled(&server->ss_dim[1]->node, bh > 0);

	wlr_scene_node_set_position(&server->ss_dim[2]->node, ob.x, sy);
	wlr_scene_rect_set_size(server->ss_dim[2], sx > ob.x ? sx - ob.x : 0, sh);
	wlr_scene_node_set_enabled(&server->ss_dim[2]->node, sx > ob.x);

	int rx = sx + sw;
	int rw = (ob.x + ob.width) - rx;
	wlr_scene_node_set_position(&server->ss_dim[3]->node, rx, sy);
	wlr_scene_rect_set_size(server->ss_dim[3], rw > 0 ? rw : 0, sh);
	wlr_scene_node_set_enabled(&server->ss_dim[3]->node, rw > 0);

	
	wlr_scene_node_set_position(&server->ss_bdr[0]->node, sx, sy);
	wlr_scene_rect_set_size(server->ss_bdr[0], sw, 2);
	wlr_scene_node_set_position(&server->ss_bdr[1]->node, sx, sy + sh - 2);
	wlr_scene_rect_set_size(server->ss_bdr[1], sw, 2);
	wlr_scene_node_set_position(&server->ss_bdr[2]->node, sx, sy);
	wlr_scene_rect_set_size(server->ss_bdr[2], 2, sh);
	wlr_scene_node_set_position(&server->ss_bdr[3]->node, sx + sw - 2, sy);
	wlr_scene_rect_set_size(server->ss_bdr[3], 2, sh);
	for (int i = 0; i < 4; i++) wlr_scene_node_set_enabled(&server->ss_bdr[i]->node, true);
}

static void set_rect_color_premul(struct wlr_scene_rect *rect, const float col[4]);

static void start_screenshot_mode(struct wm_server *server) {
	if (server->screenshot_mode) {
		hide_screenshot_ui(server);
		return;
	}
	server->screenshot_mode = true;
	server->ss_dragging = false;
	server->ss_sel_x = 0; server->ss_sel_y = 0;
	server->ss_sel_w = 0; server->ss_sel_h = 0;
	server->ss_tree = wlr_scene_tree_create(&server->scene->tree);
	float dim_c[4] = {0.0f, 0.0f, 0.0f, 0.42f};
	float bdr_c[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.95f};
	for (int i = 0; i < 4; i++) {
		server->ss_dim[i] = wlr_scene_rect_create(server->ss_tree, 1, 1, dim_c);
		set_rect_color_premul(server->ss_dim[i], dim_c);
		server->ss_bdr[i] = wlr_scene_rect_create(server->ss_tree, 1, 1, bdr_c);
		set_rect_color_premul(server->ss_bdr[i], bdr_c);
	}
	wlr_scene_node_raise_to_top(&server->ss_tree->node);
	update_screenshot_ui(server);
	wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "crosshair");
}

static void execute_screenshot(struct wm_server *server, bool copy_to_clipboard) {
	int sx = server->ss_sel_x, sy = server->ss_sel_y;
	int sw = server->ss_sel_w, sh = server->ss_sel_h;
	struct wlr_output *ss_out = wlr_output_layout_output_at(server->output_layout, server->cursor->x, server->cursor->y);
	if (!ss_out && !wl_list_empty(&server->outputs)) {
		struct wm_output *first = wl_container_of(server->outputs.next, first, link);
		ss_out = first->wlr_output;
	}
	struct wlr_box ob = {0};
	if (ss_out) wlr_output_layout_get_box(server->output_layout, ss_out, &ob);
	if (sw < 2 || sh < 2) {
		sx = ob.x; sy = ob.y; sw = ob.width; sh = ob.height;
	} else if (ob.width > 0 && ob.height > 0) {
		int x2 = sx + sw, y2 = sy + sh;
		if (sx < ob.x) sx = ob.x;
		if (sy < ob.y) sy = ob.y;
		if (x2 > ob.x + ob.width) x2 = ob.x + ob.width;
		if (y2 > ob.y + ob.height) y2 = ob.y + ob.height;
		sw = x2 - sx;
		sh = y2 - sy;
		if (sw < 1 || sh < 1) {
			sx = ob.x; sy = ob.y; sw = ob.width; sh = ob.height;
		}
	}
	hide_screenshot_ui(server);
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) wlr_output_schedule_frame(out->wlr_output);

	char cmd[512];
	if (copy_to_clipboard) {
		snprintf(cmd, sizeof(cmd), "sleep 0.08 && grim -g \"%d,%d %dx%d\" /tmp/win-ss.png && wl-copy -t image/png < /tmp/win-ss.png; rm -f /tmp/win-ss.png", sx, sy, sw, sh);
	} else {
		time_t now = time(NULL);
		struct tm tm_now;
		localtime_r(&now, &tm_now);
		char ts[64];
		strftime(ts, sizeof(ts), "%Y-%m-%d_%H-%M-%S", &tm_now);
		snprintf(cmd, sizeof(cmd), "sleep 0.05 && mkdir -p ~/Pictures/Screenshots && grim -g \"%d,%d %dx%d\" ~/Pictures/Screenshots/sc-%s.png", sx, sy, sw, sh, ts);
	}
	wlr_log(WLR_INFO, "Screenshot cmd: %s", cmd);
	spawn_command_async(server, cmd);
}

static void hide_launcher(struct wm_server *server) {
	if (server->ln_repeat_timer) wl_event_source_timer_update(server->ln_repeat_timer, 0);
	server->ln_repeat_kb = NULL;
	if (!server->launcher_active && !server->ln_closing) return;
	server->launcher_active = false;
	if (server->launcher_tree != NULL && !server->ln_closing) {
		server->ln_closing = true;
		server->ln_target_y = server->ln_anim_y + 12.0;
		server->ln_vel_y = 0.0;
		server->ln_animating = true;
		server->ln_vel_alpha = 0.0;
		server->ln_animating_alpha = true;
		start_anim_loop(server);
	}
}

static void update_launcher_ui(struct wm_server *server) {
	if (server->launcher_tree != NULL) {
		wlr_scene_node_destroy(&server->launcher_tree->node);
		server->launcher_tree = NULL;
	}

	struct wlr_output *cur_out = wlr_output_layout_output_at(
		server->output_layout,
		server->cursor->x,
		server->cursor->y
	);
	struct wlr_box out_box;
	wlr_output_layout_get_box(server->output_layout, cur_out, &out_box);
	if (out_box.width <= 0 || out_box.height <= 0) return;

	int all_matches[MAX_LAUNCHER_APPS];
	int total_count = filter_launcher_apps(server, all_matches, MAX_LAUNCHER_APPS);
	if (server->launcher_sel >= total_count) server->launcher_sel = total_count > 0 ? total_count - 1 : 0;
	if (server->launcher_sel < 0) server->launcher_sel = 0;
	if (server->launcher_scroll > server->launcher_sel) server->launcher_scroll = server->launcher_sel;
	if (server->launcher_sel >= server->launcher_scroll + LAUNCHER_MAX_VISIBLE) {
		server->launcher_scroll = server->launcher_sel - LAUNCHER_MAX_VISIBLE + 1;
	}
	int max_scroll = total_count > LAUNCHER_MAX_VISIBLE ? total_count - LAUNCHER_MAX_VISIBLE : 0;
	if (server->launcher_scroll > max_scroll) server->launcher_scroll = max_scroll;
	if (server->launcher_scroll < 0) server->launcher_scroll = 0;
	int count = total_count - server->launcher_scroll;
	if (count > LAUNCHER_MAX_VISIBLE) count = LAUNCHER_MAX_VISIBLE;
	int *matches = all_matches + server->launcher_scroll;

	const int w = 480;
	const int h = 68 + LAUNCHER_MAX_VISIBLE * 38;
	int bx = out_box.x + (out_box.width - w) / 2;
	int by = out_box.y + (out_box.height - h) / 2;

	bool first_open = !server->launcher_active || server->ln_closing;
	server->ln_closing = false;
	server->launcher_tree = wlr_scene_tree_create(&server->scene->tree);
	server->ln_anim_y = first_open ? (by - 14) : by;
	server->ln_target_y = by;
	server->ln_vel_y = 0;
	server->ln_animating = first_open;
	server->ln_alpha = first_open ? 0.0 : 1.0;
	server->ln_vel_alpha = 0;
	server->ln_animating_alpha = first_open;
	wlr_scene_node_set_position(&server->launcher_tree->node, bx, (int)server->ln_anim_y);

	struct wlr_buffer *canvas = render_launcher_canvas(server, w, h, matches, count);
	if (canvas) {
		wlr_scene_buffer_create(server->launcher_tree, canvas);
		wlr_buffer_drop(canvas);
	} else {
		wlr_scene_rect_create(server->launcher_tree, w, h, COL_SW_BORDER);
		struct wlr_scene_rect *bg = wlr_scene_rect_create(server->launcher_tree, w - 2, h - 2, COL_SW_BG);
		wlr_scene_node_set_position(&bg->node, 1, 1);
		for (int i = 0; i < count; i++) {
			int ry = 56 + i * 38;
			if (i + server->launcher_scroll == server->launcher_sel) {
				struct wlr_scene_rect *hl = wlr_scene_rect_create(server->launcher_tree, w - 24, 34, COL_SW_SEL);
				wlr_scene_node_set_position(&hl->node, 12, ry);
			}
		}
	}

	for (int i = 0; i < count; i++) {
		int ry = 56 + i * 38;
		struct wm_app_entry *app = &server->apps[matches[i]];
		if (!app->icon_buf && app->icon[0]) {
			app->icon_buf = load_icon_by_name(app->icon);
		}
		if (app->icon_buf) {
			struct wlr_scene_buffer *sb = wlr_scene_buffer_create(server->launcher_tree, app->icon_buf);
			wlr_scene_buffer_set_dest_size(sb, 26, 26);
			wlr_scene_node_set_position(&sb->node, 18, ry + 4);
		} else {
			struct wlr_scene_rect *fb = wlr_scene_rect_create(server->launcher_tree, 26, 26, COL_SW_FALLBACK);
			wlr_scene_node_set_position(&fb->node, 18, ry + 4);
		}
	}

	if (first_open) {
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->launcher_tree->node, opacity_iter, &a0);
	}
	wlr_scene_node_raise_to_top(&server->launcher_tree->node);
	server->launcher_active = true;
	start_anim_loop(server);
}

static void toggle_launcher(struct wm_server *server) {
	if (server->launcher_active) {
		hide_launcher(server);
		return;
	}
	scan_desktop_apps(server);
	server->launcher_query[0] = '\0';
	server->launcher_sel = 0;
	server->launcher_scroll = 0;
	update_launcher_ui(server);
}

static void hide_switcher(struct wm_server *server) {
	if (!server->switcher_active && !server->sw_closing) return;
	server->switcher_active = false;
	if (server->switcher_tree != NULL && !server->sw_closing) {
		server->sw_closing = true;
		server->sw_target_y = server->sw_anim_y + 14.0;
		server->sw_vel_y = 0.0;
		server->sw_animating = true;
		server->sw_vel_alpha = 0.0;
		server->sw_animating_alpha = true;
		start_anim_loop(server);
	}
}

static void set_toplevel_deco_active(struct wm_toplevel *toplevel, bool active);
static void layout_overview(struct wm_server *server);
static void switch_workspace(struct wm_server *server, struct wm_output *out, int new_ws);

static void show_switcher(struct wm_server *server) {
	if (server->switcher_tree != NULL) {
		wlr_scene_node_destroy(&server->switcher_tree->node);
		server->switcher_tree = NULL;
	}

	int count = wl_list_length(&server->toplevels);
	if (count == 0) {
		server->switcher_active = false;
		return;
	}
	if (count > MAX_SWITCHER_ITEMS) count = MAX_SWITCHER_ITEMS;
	if (server->switcher_index >= count) server->switcher_index = 0;
	if (server->switcher_index < 0) server->switcher_index = 0;

	struct wlr_output *cur_out = wlr_output_layout_output_at(
		server->output_layout,
		server->cursor->x,
		server->cursor->y
	);
	struct wlr_box out_box;
	wlr_output_layout_get_box(server->output_layout, cur_out, &out_box);
	if (out_box.width <= 0 || out_box.height <= 0) return;

	const int slot = ICON_SIZE + 8;
	const int pad = 10;
	const int gap = 8;
	int box_w = count * slot + (count - 1) * gap + pad * 2;
	int box_h = slot + pad * 2;
	int box_x = out_box.x + (out_box.width - box_w) / 2;
	int box_y = out_box.y + (out_box.height - box_h) / 2;

	bool first_sw = !server->switcher_active || server->sw_closing;
	server->sw_closing = false;
	server->switcher_tree = wlr_scene_tree_create(&server->scene->tree);
	server->sw_anim_y = first_sw ? (box_y - 14) : box_y;
	server->sw_target_y = box_y;
	server->sw_vel_y = 0;
	server->sw_animating = first_sw;
	server->sw_alpha = first_sw ? 0.0 : 1.0;
	server->sw_vel_alpha = 0;
	server->sw_animating_alpha = first_sw;
	wlr_scene_node_set_position(&server->switcher_tree->node, box_x, (int)server->sw_anim_y);
	start_anim_loop(server);

	float sw_bdr_c[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.80f};
	float sw_bg_c[4]  = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.94f};
	float sw_hl_c[4]  = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], first_sw ? 0.0f : 0.35f};
	server->sw_bdr_rect = NULL;
	server->sw_bg_rect = NULL;
	server->sw_hl_rect = NULL;
	struct wlr_buffer *sw_box_buf = render_rounded_box_buf(box_w, box_h, server->cfg.corner_radius, 2, sw_bg_c, sw_bdr_c);
	if (sw_box_buf) {
		wlr_scene_buffer_create(server->switcher_tree, sw_box_buf);
		wlr_buffer_drop(sw_box_buf);
	} else {
		server->sw_bdr_rect = wlr_scene_rect_create(server->switcher_tree, box_w, box_h, sw_bdr_c);
		server->sw_bg_rect = wlr_scene_rect_create(server->switcher_tree, box_w - 2, box_h - 2, sw_bg_c);
		wlr_scene_node_set_position(&server->sw_bg_rect->node, 1, 1);
	}

	int idx = 0;
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (idx >= count) break;
		int sx = pad + idx * (slot + gap);
		int sy = pad;

		bool is_sel = (idx == server->switcher_index);
		set_toplevel_deco_active(t, is_sel);
		if (is_sel) {
			if (!t->minimized) {
				wlr_scene_node_raise_to_top(&t->scene_tree->node);
				struct wm_output *tout = output_for_toplevel(t);
				if (tout && t->workspace != tout->active_ws) {
					switch_workspace(server, tout, t->workspace);
				}
				if (server->overview_mode) layout_overview(server);
				else if (server->tiling_mode) layout_tiling(server, t);
			}
			server->sw_hl_rect = wlr_scene_rect_create(
				server->switcher_tree,
				slot,
				slot,
				sw_hl_c
			);
			wlr_scene_node_set_position(&server->sw_hl_rect->node, sx, sy);
		}

		const char *app_id = t->xdg_toplevel->app_id;
		if (app_id && strcmp(app_id, t->cached_app_id) != 0) {
			snprintf(t->cached_app_id, sizeof(t->cached_app_id), "%s", app_id);
			if (t->icon_buf) {
				wlr_buffer_drop(t->icon_buf);
				t->icon_buf = NULL;
			}
			t->icon_buf = load_app_icon_buffer(app_id);
		}

		if (t->icon_buf) {
			struct wlr_scene_buffer *sb =
				wlr_scene_buffer_create(server->switcher_tree, t->icon_buf);
			wlr_scene_buffer_set_dest_size(sb, ICON_SIZE, ICON_SIZE);
			wlr_scene_node_set_position(&sb->node, sx + 4, sy + 4);
		} else {
			struct wlr_scene_rect *fb = wlr_scene_rect_create(
				server->switcher_tree,
				ICON_SIZE,
				ICON_SIZE,
				COL_SW_FALLBACK
			);
			wlr_scene_node_set_position(&fb->node, sx + 4, sy + 4);
		}

		if (t->minimized) {
			struct wlr_scene_rect *dot = wlr_scene_rect_create(
				server->switcher_tree,
				8,
				4,
				COL_SW_MIN_DOT
			);
			wlr_scene_node_set_position(&dot->node, sx + (slot - 8) / 2, sy + slot - 5);
			wlr_scene_node_raise_to_top(&dot->node);
		}
		idx++;
	}

	if (first_sw) {
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->switcher_tree->node, opacity_iter, &a0);
	}
	wlr_scene_node_raise_to_top(&server->switcher_tree->node);
	server->switcher_active = true;
}

static void effective_deco_insets(struct wm_server *server, struct wm_toplevel *toplevel, int *bpx_out, int *tbh_out) {
	if (server->overview_mode && (!server->ov_output || !toplevel || output_for_toplevel(toplevel) == server->ov_output)) {
		*bpx_out = 0;
		*tbh_out = 0;
	} else if (server->tiling_mode) {
		*bpx_out = TILING_ACTIVE_BORDER_PX;
		*tbh_out = TILING_ACTIVE_BORDER_PX;
	} else {
		*bpx_out = server->cfg.border_px;
		*tbh_out = (server->cfg.titlebar_h >= SSD_BTN_SIZE) ? server->cfg.titlebar_h : server->cfg.border_px;
	}
}

static struct wlr_buffer *make_corner_arc_buf(int r, int bpx, const float col[4]) {
	if (r <= 0 || bpx <= 0) return NULL;
	size_t stride = (size_t)r * 4;
	uint8_t *raw = calloc((size_t)r, stride);
	if (!raw) return NULL;
	uint32_t *px = (uint32_t *)raw;

	for (int y = 0; y < r; y++) {
		for (int x = 0; x < r; x++) {
			double dx = (r - 0.5) - x;
			double dy = (r - 0.5) - y;
			double dist = sqrt(dx * dx + dy * dy);
			double outer = (double)r - dist + 0.5;
			if (outer < 0.0) outer = 0.0;
			if (outer > 1.0) outer = 1.0;
			double inner = dist - (double)(r - bpx) + 0.5;
			if (inner < 0.0) inner = 0.0;
			if (inner > 1.0) inner = 1.0;
			double cov = (outer < inner) ? outer : inner;
			if (cov > 0.001) {
				uint8_t a = (uint8_t)llround(cov * col[3] * 255.0);
				uint8_t cr = (uint8_t)llround(col[0] * a);
				uint8_t cg = (uint8_t)llround(col[1] * a);
				uint8_t cb = (uint8_t)llround(col[2] * a);
				px[y * r + x] = ((uint32_t)a << 24) | ((uint32_t)cr << 16) | ((uint32_t)cg << 8) | cb;
			}
		}
	}

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, r, r);
	buf->data = raw;
	buf->width = r;
	buf->height = r;
	buf->stride = stride;
	return &buf->base;
}

static void set_rect_color_premul(struct wlr_scene_rect *rect, const float col[4]) {
	float p[4] = { col[0] * col[3], col[1] * col[3], col[2] * col[3], col[3] };
	wlr_scene_rect_set_color(rect, p);
}

static void ensure_corner_arc_buffers(struct wm_server *server, int r, int bpx) {
	if (r <= 0 || bpx <= 0) return;
	if (server->corner_arc_r == r && server->corner_arc_bpx == bpx && server->corner_arc_active) return;
	if (server->corner_arc_active) wlr_buffer_drop(server->corner_arc_active);
	if (server->corner_arc_inactive) wlr_buffer_drop(server->corner_arc_inactive);
	server->corner_arc_active = make_corner_arc_buf(r, bpx, server->cfg.border_color);
	server->corner_arc_inactive = make_corner_arc_buf(r, bpx, server->cfg.inactive_border_color);
	server->corner_arc_r = r;
	server->corner_arc_bpx = bpx;
}

static void create_toplevel_decorations(struct wm_toplevel *toplevel) {
	struct wlr_scene_tree *parent = toplevel->scene_tree;
	struct wm_server *server = toplevel->server;

	toplevel->border_top = wlr_scene_rect_create(parent, 1, 1, COL_BORDER_ACTIVE);
	toplevel->border_bottom = wlr_scene_rect_create(parent, 1, 1, COL_BORDER_ACTIVE);
	toplevel->border_left = wlr_scene_rect_create(parent, 1, 1, COL_BORDER_ACTIVE);
	toplevel->border_right = wlr_scene_rect_create(parent, 1, 1, COL_BORDER_ACTIVE);
	for (int i = 0; i < 4; i++) {
		toplevel->border_corners[i] = wlr_scene_buffer_create(parent, NULL);
		wlr_scene_node_set_enabled(&toplevel->border_corners[i]->node, false);
	}
	toplevel->titlebar_bg = wlr_scene_rect_create(parent, 1, 1, COL_TITLE_ACTIVE);
	toplevel->titlebar_side_l = wlr_scene_rect_create(parent, 1, 1, COL_TITLE_ACTIVE);
	toplevel->titlebar_side_r = wlr_scene_rect_create(parent, 1, 1, COL_TITLE_ACTIVE);

	toplevel->btn_min_bar = wlr_scene_rect_create(parent, 8, 1, COL_ICON);
	for (int i = 0; i < 4; i++) {
		toplevel->btn_max_edges[i] = wlr_scene_rect_create(parent, 1, 1, COL_ICON);
	}
	for (int i = 0; i < 10; i++) {
		toplevel->btn_close_dots[i] =
			wlr_scene_rect_create(parent, 1, 1, COL_ICON_CLOSE);
	}

	int bpx, tbh;
	effective_deco_insets(server, NULL, &bpx, &tbh);
	wlr_scene_node_set_position(&toplevel->content_tree->node, bpx, tbh);
}

static void update_toplevel_decorations(struct wm_toplevel *toplevel) {
	struct wm_server *server = toplevel->server;
	if (server->overview_mode) {
		const float *obcol = toplevel->active ? server->cfg.border_color : server->cfg.inactive_border_color;
		set_rect_color_premul(toplevel->border_top, obcol);
		set_rect_color_premul(toplevel->border_bottom, obcol);
		set_rect_color_premul(toplevel->border_left, obcol);
		set_rect_color_premul(toplevel->border_right, obcol);
		return;
	}
	bool tiling = server->tiling_mode;

	struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
	int cw = geo.width > 0 ? geo.width : 640;
	int ch = geo.height > 0 ? geo.height : 400;

	int bpx, tbh;
	effective_deco_insets(server, NULL, &bpx, &tbh);
	int fw = cw + 2 * bpx;
	int fh = ch + tbh + bpx;
	toplevel->frame_w = fw;
	toplevel->frame_h = fh;

	wlr_scene_node_set_position(&toplevel->content_tree->node, bpx, tbh);
	update_toplevel_blur(toplevel);

	bool show_bdr = (bpx > 0);
	const float *bcol = toplevel->active ? server->cfg.border_color : server->cfg.inactive_border_color;
	int r = server->cfg.corner_radius;
	if (r < 0) r = 0;
	if (r > 16) r = 16;
	if (r > fw / 2) r = fw / 2;
	if (r > fh / 2) r = fh / 2;

	set_rect_color_premul(toplevel->border_top, bcol);
	set_rect_color_premul(toplevel->border_bottom, bcol);
	set_rect_color_premul(toplevel->border_left, bcol);
	set_rect_color_premul(toplevel->border_right, bcol);

	wlr_scene_node_set_enabled(&toplevel->border_top->node, show_bdr && (fw > 2 * r));
	wlr_scene_node_set_enabled(&toplevel->border_bottom->node, show_bdr && (fw > 2 * r));
	wlr_scene_node_set_enabled(&toplevel->border_left->node, show_bdr && (fh > 2 * r));
	wlr_scene_node_set_enabled(&toplevel->border_right->node, show_bdr && (fh > 2 * r));

	wlr_scene_node_set_position(&toplevel->border_top->node, r, 0);
	wlr_scene_rect_set_size(toplevel->border_top, fw > 2 * r ? fw - 2 * r : 1, bpx > 0 ? bpx : 1);
	wlr_scene_node_set_position(&toplevel->border_bottom->node, r, fh - bpx);
	wlr_scene_rect_set_size(toplevel->border_bottom, fw > 2 * r ? fw - 2 * r : 1, bpx > 0 ? bpx : 1);
	wlr_scene_node_set_position(&toplevel->border_left->node, 0, r);
	wlr_scene_rect_set_size(toplevel->border_left, bpx > 0 ? bpx : 1, fh > 2 * r ? fh - 2 * r : 1);
	wlr_scene_node_set_position(&toplevel->border_right->node, fw - bpx, r);
	wlr_scene_rect_set_size(toplevel->border_right, bpx > 0 ? bpx : 1, fh > 2 * r ? fh - 2 * r : 1);

	if (show_bdr && r > 0) {
		ensure_corner_arc_buffers(server, r, bpx);
		struct wlr_buffer *cbuf = toplevel->active
			? server->corner_arc_active
			: server->corner_arc_inactive;
		static const enum wl_output_transform trs[4] = {
			WL_OUTPUT_TRANSFORM_NORMAL,
			WL_OUTPUT_TRANSFORM_FLIPPED,
			WL_OUTPUT_TRANSFORM_FLIPPED_180,
			WL_OUTPUT_TRANSFORM_180
		};
		int cx[4] = {0, fw - r, 0, fw - r};
		int cy[4] = {0, 0, fh - r, fh - r};
		for (int i = 0; i < 4; i++) {
			wlr_scene_buffer_set_buffer(toplevel->border_corners[i], cbuf);
			wlr_scene_buffer_set_transform(toplevel->border_corners[i], trs[i]);
			wlr_scene_node_set_position(&toplevel->border_corners[i]->node, cx[i], cy[i]);
			wlr_scene_node_set_enabled(&toplevel->border_corners[i]->node, cbuf != NULL);
			wlr_scene_node_raise_to_top(&toplevel->border_corners[i]->node);
		}
	} else {
		for (int i = 0; i < 4; i++) {
			wlr_scene_node_set_enabled(&toplevel->border_corners[i]->node, false);
		}
	}

	bool show_tb = (!tiling && tbh >= SSD_BTN_SIZE);
	const float *tcol = toplevel->active ? COL_TITLE_ACTIVE : COL_TITLE_INACTIVE;
	wlr_scene_rect_set_color(toplevel->titlebar_bg, tcol);
	wlr_scene_node_set_enabled(&toplevel->titlebar_bg->node, show_tb);
	wlr_scene_node_set_enabled(&toplevel->titlebar_side_l->node, false);
	wlr_scene_node_set_enabled(&toplevel->titlebar_side_r->node, false);
	wlr_scene_node_set_enabled(&toplevel->btn_min_bar->node, show_tb);
	for (int i = 0; i < 4; i++) wlr_scene_node_set_enabled(&toplevel->btn_max_edges[i]->node, show_tb);
	for (int i = 0; i < 10; i++) wlr_scene_node_set_enabled(&toplevel->btn_close_dots[i]->node, show_tb);

	if (!show_tb) return;

	wlr_scene_node_set_position(&toplevel->titlebar_bg->node, bpx, bpx);
	wlr_scene_rect_set_size(toplevel->titlebar_bg, cw, tbh - bpx);

	int by = (tbh - SSD_BTN_SIZE) / 2;
	int close_x = fw - bpx - SSD_BTN_MARGIN - SSD_BTN_SIZE - 4;
	int max_x = close_x - SSD_BTN_GAP - SSD_BTN_SIZE;
	int min_x = max_x - SSD_BTN_GAP - SSD_BTN_SIZE;

	wlr_scene_node_set_position(&toplevel->btn_min_bar->node, min_x + 3, by + SSD_BTN_SIZE - 4);

	int mx = max_x + 3, my = by + 3, ms = 8;
	wlr_scene_node_set_position(&toplevel->btn_max_edges[0]->node, mx, my);
	wlr_scene_rect_set_size(toplevel->btn_max_edges[0], ms, toplevel->maximized ? 2 : 1);
	wlr_scene_node_set_position(&toplevel->btn_max_edges[1]->node, mx, my + ms - 1);
	wlr_scene_rect_set_size(toplevel->btn_max_edges[1], ms, 1);
	wlr_scene_node_set_position(&toplevel->btn_max_edges[2]->node, mx, my);
	wlr_scene_rect_set_size(toplevel->btn_max_edges[2], 1, ms);
	wlr_scene_node_set_position(&toplevel->btn_max_edges[3]->node, mx + ms - 1, my);
	wlr_scene_rect_set_size(toplevel->btn_max_edges[3], 1, ms);

	int cx = close_x + 4, cy = by + 4;
	wlr_scene_node_raise_to_top(&toplevel->btn_min_bar->node);
	for (int i = 0; i < 4; i++) wlr_scene_node_raise_to_top(&toplevel->btn_max_edges[i]->node);
	for (int i = 0; i < 5; i++) {
		wlr_scene_node_set_position(&toplevel->btn_close_dots[i]->node, cx + i, cy + i);
		wlr_scene_node_set_position(&toplevel->btn_close_dots[5 + i]->node, cx + (4 - i), cy + i);
		wlr_scene_node_raise_to_top(&toplevel->btn_close_dots[i]->node);
		wlr_scene_node_raise_to_top(&toplevel->btn_close_dots[5 + i]->node);
	}
}

static void set_toplevel_deco_active(struct wm_toplevel *toplevel, bool active) {
	toplevel->active = active;
	update_toplevel_decorations(toplevel);
	apply_toplevel_opacity(toplevel);
}

static void update_resize_outline(
	struct wm_server *server,
	int x,
	int y,
	int w,
	int h
) {
	wlr_scene_node_set_position(&server->resize_outline->node, x, y);
	wlr_scene_node_set_position(&server->resize_borders[0]->node, 0, 0);
	wlr_scene_rect_set_size(server->resize_borders[0], w, 1);
	wlr_scene_node_set_position(&server->resize_borders[1]->node, 0, h - 1);
	wlr_scene_rect_set_size(server->resize_borders[1], w, 1);
	wlr_scene_node_set_position(&server->resize_borders[2]->node, 0, 0);
	wlr_scene_rect_set_size(server->resize_borders[2], 1, h);
	wlr_scene_node_set_position(&server->resize_borders[3]->node, w - 1, 0);
	wlr_scene_rect_set_size(server->resize_borders[3], 1, h);
	wlr_scene_node_set_enabled(&server->resize_outline->node, true);
	wlr_scene_node_raise_to_top(&server->resize_outline->node);
}

static void flush_pending_resize(struct wm_server *server) {
	if (server->grabbed_toplevel == NULL || !server->resize_pending) return;
	server->resize_pending = false;
	if (server->pending_resize_w == server->last_sent_w &&
	    server->pending_resize_h == server->last_sent_h) {
		return;
	}
	server->last_sent_w = server->pending_resize_w;
	server->last_sent_h = server->pending_resize_h;

	wlr_xdg_toplevel_set_size(
		server->grabbed_toplevel->xdg_toplevel,
		server->last_sent_w,
		server->last_sent_h
	);
	wl_display_flush_clients(server->wl_display);
}

static int resize_timer_cb(void *data) {
	struct wm_server *server = data;
	server->resize_timer_armed = false;
	if (server->cursor_mode == CURSOR_RESIZE) flush_pending_resize(server);
	return 0;
}

static void focus_toplevel_ex(struct wm_toplevel *toplevel, bool scroll_tiling) {
	if (toplevel == NULL) return;
	struct wm_server *server = toplevel->server;
	if (toplevel->minimized) {
		toplevel->minimized = false;
		toplevel->hiding_after_anim = false;
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
		toplevel->anim_alpha = 0.35;
		toplevel->target_alpha = 1.0;
		toplevel->vel_alpha = 0.0;
		toplevel->animating_alpha = true;
		start_anim_loop(server);
		if (server->tiling_mode) layout_tiling(server, scroll_tiling ? toplevel : NULL);
	}

	struct wlr_seat *seat = server->seat;
	struct wlr_surface *prev_surface = seat->keyboard_state.focused_surface;
	struct wlr_surface *surface = toplevel->xdg_toplevel->base->surface;

	if (prev_surface == surface) {
		wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
		if (scroll_tiling && server->tiling_mode) layout_tiling(server, toplevel);
		return;
	}
	if (prev_surface != NULL) {
		struct wlr_xdg_toplevel *prev_toplevel =
			wlr_xdg_toplevel_try_from_wlr_surface(prev_surface);
		if (prev_toplevel != NULL) wlr_xdg_toplevel_set_activated(prev_toplevel, false);
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (t->xdg_toplevel->base->surface == prev_surface) {
				set_toplevel_deco_active(t, false);
				break;
			}
		}
	}

	wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
	wl_list_remove(&toplevel->link);
	wl_list_insert(&server->toplevels, &toplevel->link);
	wlr_xdg_toplevel_set_activated(toplevel->xdg_toplevel, true);
	set_toplevel_deco_active(toplevel, true);

	if (scroll_tiling && server->tiling_mode) layout_tiling(server, toplevel);

	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	if (keyboard != NULL) {
		wlr_seat_keyboard_notify_enter(
			seat,
			surface,
			keyboard->keycodes,
			keyboard->num_keycodes,
			&keyboard->modifiers
		);
	}
}

static void focus_toplevel(struct wm_toplevel *toplevel) {
	focus_toplevel_ex(toplevel, true);
}

static void minimize_toplevel(struct wm_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->minimized) return;
	struct wm_server *server = toplevel->server;
	toplevel->minimized = true;
	set_toplevel_deco_active(toplevel, false);
	toplevel->hiding_after_anim = true;
	toplevel->anim_x = toplevel->scene_tree->node.x;
	toplevel->anim_y = toplevel->scene_tree->node.y;
	toplevel->target_x = toplevel->anim_x;
	toplevel->target_y = toplevel->anim_y + 16;
	toplevel->pos_anim_spec = server->cfg.anims.window_close;
	toplevel->animating_pos = true;
	toplevel->target_alpha = 0.0;
	toplevel->vel_alpha = 0.0;
	toplevel->animating_alpha = true;
	start_anim_loop(server);

	if (server->seat->keyboard_state.focused_surface ==
	    toplevel->xdg_toplevel->base->surface) {
		wlr_seat_keyboard_notify_clear_focus(server->seat);
	}

	struct wm_toplevel *next;
	wl_list_for_each(next, &server->toplevels, link) {
		if (!next->minimized) {
			focus_toplevel(next);
			break;
		}
	}
	if (server->tiling_mode) layout_tiling(server, NULL);
}

static void toggle_maximize_toplevel(struct wm_toplevel *toplevel) {
	if (toplevel == NULL) return;
	struct wm_server *server = toplevel->server;

	if (server->tiling_mode) {
		struct wm_output *out = output_for_toplevel(toplevel);
		struct wlr_box out_box = {0};
		if (out) wlr_output_layout_get_box(server->output_layout, out->wlr_output, &out_box);
		if (!toplevel->maximized) {
			toplevel->saved_geo.width = toplevel->tile_width;
			toplevel->maximized = true;
			int full_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			if (full_w > 120) toplevel->tile_width = full_w;
		} else {
			toplevel->maximized = false;
			toplevel->tile_width = toplevel->saved_geo.width;
		}
		layout_tiling(server, toplevel);
		return;
	}

	int bpx, tbh;
	effective_deco_insets(server, NULL, &bpx, &tbh);

	if (!toplevel->maximized) {
		struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
		toplevel->saved_geo.x = toplevel->scene_tree->node.x;
		toplevel->saved_geo.y = toplevel->scene_tree->node.y;
		toplevel->saved_geo.width = geo.width > 0 ? geo.width : 640;
		toplevel->saved_geo.height = geo.height > 0 ? geo.height : 400;

		double cx = toplevel->scene_tree->node.x + toplevel->frame_w / 2.0;
		double cy = toplevel->scene_tree->node.y + toplevel->frame_h / 2.0;
		struct wlr_output *out =
			wlr_output_layout_output_at(server->output_layout, cx, cy);
		struct wlr_box out_box;
		wlr_output_layout_get_box(server->output_layout, out, &out_box);

		int target_w = out_box.width - 2 * bpx;
		int target_h = out_box.height - tbh - bpx;
		if (target_w < 64) target_w = 64;
		if (target_h < 64) target_h = 64;

		toplevel->maximized = true;
		wlr_xdg_toplevel_set_maximized(toplevel->xdg_toplevel, true);
		toplevel->anim_x = toplevel->scene_tree->node.x;
		toplevel->anim_y = toplevel->scene_tree->node.y;
		toplevel->target_x = out_box.x;
		toplevel->target_y = out_box.y;
		toplevel->pos_anim_spec = server->cfg.anims.window_movement;
		toplevel->animating_pos = true;
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, target_w, target_h);
	} else {
		toplevel->maximized = false;
		wlr_xdg_toplevel_set_maximized(toplevel->xdg_toplevel, false);
		toplevel->anim_x = toplevel->scene_tree->node.x;
		toplevel->anim_y = toplevel->scene_tree->node.y;
		toplevel->target_x = toplevel->saved_geo.x;
		toplevel->target_y = toplevel->saved_geo.y;
		toplevel->pos_anim_spec = server->cfg.anims.window_movement;
		toplevel->animating_pos = true;
		wlr_xdg_toplevel_set_size(
			toplevel->xdg_toplevel,
			toplevel->saved_geo.width,
			toplevel->saved_geo.height
		);
	}
	start_anim_loop(server);
	update_toplevel_decorations(toplevel);
	wl_display_flush_clients(server->wl_display);
}

static struct wm_toplevel *focused_wm_toplevel(struct wm_server *server) {
	struct wlr_surface *focused = server->seat->keyboard_state.focused_surface;
	if (!focused) return NULL;
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->xdg_toplevel->base->surface == focused) return t;
	}
	return NULL;
}

static void dump_windows_state(struct wm_server *server) {
	const char *rt = getenv("XDG_RUNTIME_DIR");
	char path[512];
	if (rt && rt[0]) snprintf(path, sizeof(path), "%s/win-windows.txt", rt);
	else snprintf(path, sizeof(path), "/tmp/win-windows.txt");

	size_t cap = 4096, len = 0;
	char *buf = malloc(cap);
	if (!buf) return;
	buf[0] = '\0';

	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		const char *aid = (t->xdg_toplevel && t->xdg_toplevel->app_id) ? t->xdg_toplevel->app_id : "";
		const char *ttl = (t->xdg_toplevel && t->xdg_toplevel->title) ? t->xdg_toplevel->title : "";
		struct wlr_box geo = t->xdg_toplevel->base->geometry;
		char line[512];
		int n = snprintf(
			line, sizeof(line),
			"app_id=\"%s\" title=\"%s\" ws=%d pos=%d,%d size=%dx%d mode=%s%s%s%s\n",
			aid, ttl, t->workspace,
			t->scene_tree->node.x, t->scene_tree->node.y,
			geo.width, geo.height,
			(server->tiling_mode && !t->force_floating) ? "tiling" : "floating",
			t->minimized ? ",minimized" : "",
			t->maximized ? ",maximized" : "",
			t->active ? ",focused" : ""
		);
		if (n > 0) {
			if (len + (size_t)n + 1 > cap) {
				cap *= 2;
				char *nb = realloc(buf, cap);
				if (!nb) { free(buf); return; }
				buf = nb;
			}
			memcpy(buf + len, line, (size_t)n);
			len += (size_t)n;
			buf[len] = '\0';
		}
	}

	struct wm_task *task = calloc(1, sizeof(*task));
	if (!task) { free(buf); return; }
	task->type = TASK_WRITE_FILE;
	snprintf(task->cmd, sizeof(task->cmd), "%s", path);
	task->payload = buf;
	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = task;
	else server->task_head = task;
	server->task_tail = task;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

static void apply_window_rules(struct wm_toplevel *t) {
	struct wm_server *server = t->server;
	const char *aid = (t->xdg_toplevel && t->xdg_toplevel->app_id) ? t->xdg_toplevel->app_id : "";
	const char *ttl = (t->xdg_toplevel && t->xdg_toplevel->title) ? t->xdg_toplevel->title : "";
	for (int i = 0; i < server->cfg.window_rule_count; i++) {
		struct wm_window_rule *r = &server->cfg.window_rules[i];
		if (r->app_id[0] && (!aid[0] || strcasestr(aid, r->app_id) == NULL)) continue;
		if (r->title[0] && (!ttl[0] || strcasestr(ttl, r->title) == NULL)) continue;
		if (r->has_opacity) t->rule_opacity = r->opacity;
		if (r->has_floating) t->force_floating = r->floating;
		if (r->workspace >= 0 && r->workspace < MAX_WORKSPACES) t->workspace = r->workspace;
		if (r->width > 0 || r->height > 0) {
			struct wlr_box g = t->xdg_toplevel->base->geometry;
			int nw = r->width > 0 ? r->width : g.width;
			int nh = r->height > 0 ? r->height : g.height;
			wlr_xdg_toplevel_set_size(t->xdg_toplevel, nw, nh);
		}
		if (r->fullscreen) wlr_xdg_toplevel_set_fullscreen(t->xdg_toplevel, true);
	}
}

static void close_toplevel_animated(struct wm_toplevel *t) {
	if (!t) return;
	struct wm_server *server = t->server;
	if (t->closing) {
		t->closing = false;
		wlr_xdg_toplevel_send_close(t->xdg_toplevel);
		return;
	}
	t->closing = true;
	t->anim_x = t->scene_tree->node.x;
	t->anim_y = t->scene_tree->node.y;
	t->target_x = t->anim_x;
	t->target_y = t->anim_y + 14;
	t->pos_anim_spec = server->cfg.anims.window_close;
	t->animating_pos = true;
	t->target_alpha = 0.0;
	t->vel_alpha = 0.0;
	t->animating_alpha = true;
	start_anim_loop(server);
}

static void layout_overview(struct wm_server *server);
static void reset_cursor_mode(struct wm_server *server);

static void switch_workspace(struct wm_server *server, struct wm_output *out, int new_ws) {
	if (!out || new_ws < 0 || new_ws >= MAX_WORKSPACES || new_ws == out->active_ws) return;
	int old_ws = out->active_ws;
	int dir = (new_ws > old_ws) ? 1 : -1;
	if (old_ws >= 0 && old_ws < MAX_WORKSPACES) {
		out->ws_scroll_x[old_ws] = out->target_scroll_x;
	}
	out->active_ws = new_ws;
	out->scroll_x = out->ws_scroll_x[new_ws];
	out->target_scroll_x = out->ws_scroll_x[new_ws];
	out->scroll_vx = 0.0;
	out->scroll_animating = false;

	struct wm_toplevel *t;
	struct wm_toplevel *new_focus = NULL;
	wl_list_for_each(t, &server->toplevels, link) {
		if (output_for_toplevel(t) == out && !t->minimized && t->workspace == new_ws) {
			new_focus = t;
			break;
		}
	}

	if (server->overview_mode) {
		if (new_focus) focus_toplevel(new_focus);
		else wlr_seat_keyboard_notify_clear_focus(server->seat);
		layout_overview(server);
		update_output_bar(server, out);
		return;
	}

	struct wlr_box full_box;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &full_box);
	int ws_stride = full_box.height + WS_DIVIDER_PX;

	struct wlr_box out_box;
	effective_output_box(server, out, &out_box);

	out->target_ws_scroll_y = (double)new_ws * ws_stride;
	out->ws_scroll_animating = true;

	struct wm_toplevel *dragged = (server->cursor_mode == CURSOR_MOVE) ? server->grabbed_toplevel : NULL;
	if (dragged && output_for_toplevel(dragged) == out) {
		dragged->workspace = new_ws;
	}

	wl_list_for_each(t, &server->toplevels, link) {
		if (output_for_toplevel(t) != out || t->minimized || t == dragged) continue;
		if (t->workspace == old_ws) {
			if (!server->tiling_mode && !t->hiding_after_anim) {
				struct wlr_box g = t->xdg_toplevel->base->geometry;
				t->pre_tile_geo.x = t->scene_tree->node.x;
				t->pre_tile_geo.y = t->scene_tree->node.y;
				t->pre_tile_geo.width = g.width > 0 ? g.width : 640;
				t->pre_tile_geo.height = g.height > 0 ? g.height : 400;
				t->has_pre_tile_geo = true;
			}
			t->hiding_after_anim = true;
			t->anim_x = t->scene_tree->node.x;
			t->anim_y = t->scene_tree->node.y;
			t->vel_x = 0.0;
			t->vel_y = 0.0;
			t->target_x = t->anim_x;
			t->target_y = t->anim_y - dir * ws_stride;
			t->pos_anim_spec = server->cfg.anims.workspace_switch;
			t->animating_pos = true;
		} else if (t->workspace == new_ws) {
			t->hiding_after_anim = false;
			wlr_scene_node_set_enabled(&t->scene_tree->node, true);
			int rest_x = (!server->tiling_mode && t->has_pre_tile_geo) ? t->pre_tile_geo.x : t->scene_tree->node.x;
			int rest_y = server->tiling_mode ? (out_box.y + TILING_GAP) : (t->has_pre_tile_geo ? t->pre_tile_geo.y : (out_box.y + 40));
			t->anim_x = rest_x;
			t->anim_y = rest_y + dir * ws_stride;
			t->vel_x = 0.0;
			t->vel_y = 0.0;
			t->target_x = rest_x;
			t->target_y = rest_y;
			t->pos_anim_spec = server->cfg.anims.workspace_switch;
			t->animating_pos = true;
			wlr_scene_node_set_position(&t->scene_tree->node, (int)t->anim_x, (int)t->anim_y);
		}
	}
	if (new_focus) focus_toplevel(new_focus);
	else wlr_seat_keyboard_notify_clear_focus(server->seat);
	if (server->tiling_mode) {
		layout_tiling(server, new_focus);
		out->scroll_x = out->target_scroll_x;
		out->scroll_vx = 0.0;
		out->scroll_animating = false;
		layout_tiling(server, new_focus);
		wl_list_for_each(t, &server->toplevels, link) {
			if (output_for_toplevel(t) == out && !t->minimized && t != dragged && t->workspace == new_ws) {
				t->anim_x = t->target_x;
				t->anim_y = t->target_y + dir * ws_stride;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
				t->pos_anim_spec = server->cfg.anims.workspace_switch;
				t->animating_pos = true;
				wlr_scene_node_set_position(&t->scene_tree->node, (int)t->anim_x, (int)t->anim_y);
			}
		}
	}
	update_output_bar(server, out);
	start_anim_loop(server);
}

static void move_focused_to_workspace(struct wm_server *server, int delta) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t) return;
	struct wm_output *out = output_for_toplevel(t);
	if (!out) return;
	int new_ws = out->active_ws + delta;
	if (new_ws < 0) return;
	t->workspace = new_ws;
	switch_workspace(server, out, new_ws);
}

static struct wm_output *current_cursor_output(struct wm_server *server);

static void focus_tile_direction(struct wm_server *server, int dir) {
	struct wm_output *co = current_cursor_output(server);
	struct wm_toplevel *cur = focused_wm_toplevel(server);
	if (!cur || (co && cur->workspace != co->active_ws)) {
		if (!co) return;
		struct wm_toplevel *it;
		wl_list_for_each(it, &server->tile_order, tile_link) {
			if (!it->minimized && output_for_toplevel(it) == co && it->workspace == co->active_ws) {
				focus_toplevel(it);
				if (server->overview_mode) layout_overview(server);
				return;
			}
		}
		return;
	}

	struct wl_list *node = (dir < 0) ? cur->tile_link.prev : cur->tile_link.next;
	while (node != &server->tile_order) {
		struct wm_toplevel *cand = wl_container_of(node, cand, tile_link);
		if (!cand->minimized && output_for_toplevel(cand) == output_for_toplevel(cur) && cand->workspace == cur->workspace) {
			focus_toplevel(cand);
			if (server->overview_mode) layout_overview(server);
			return;
		}
		node = (dir < 0) ? node->prev : node->next;
	}
}

static void move_tile_direction(struct wm_server *server, int dir) {
	struct wm_toplevel *cur = focused_wm_toplevel(server);
	if (!cur || !server->tiling_mode) return;

	struct wl_list *target = (dir < 0) ? cur->tile_link.prev : cur->tile_link.next;
	while (target != &server->tile_order) {
		struct wm_toplevel *other = wl_container_of(target, other, tile_link);
		if (!other->minimized && output_for_toplevel(other) == output_for_toplevel(cur) && other->workspace == cur->workspace) {
			wl_list_remove(&cur->tile_link);
			if (dir < 0) {
				wl_list_insert(other->tile_link.prev, &cur->tile_link);
			} else {
				wl_list_insert(&other->tile_link, &cur->tile_link);
			}
			if (server->overview_mode) layout_overview(server);
			else layout_tiling(server, cur);
			return;
		}
		target = (dir < 0) ? target->prev : target->next;
	}
}

static void layout_overview(struct wm_server *server) {
	if (!server->overview_mode) return;
	struct wlr_output *cur_out = wlr_output_layout_output_at(
		server->output_layout, server->cursor->x, server->cursor->y
	);
	struct wlr_box out_box;
	wlr_output_layout_get_box(server->output_layout, cur_out, &out_box);
	if (out_box.width <= 0 || out_box.height <= 0) return;

	if (server->overview_tree) {
		wlr_scene_node_destroy(&server->overview_tree->node);
		server->overview_tree = NULL;
	}
	server->ov_bg_rect = NULL;
	server->ov_ws_bdr_rect = NULL;
	memset(server->ov_ws_bg_rects, 0, sizeof(server->ov_ws_bg_rects));
	server->overview_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_node_place_above(&server->overview_tree->node, &server->bg_tree->node);

	float COL_OV_BG[4] = {server->cfg.canvas_color[0] * 0.7f, server->cfg.canvas_color[1] * 0.7f, server->cfg.canvas_color[2] * 0.7f, 0.94f};
	float COL_OV_WS_BORDER[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.80f};
	float COL_OV_WS_BG[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.95f};

	server->ov_bg_rect = wlr_scene_rect_create(
		server->overview_tree, out_box.width, out_box.height, COL_OV_BG
	);
	wlr_scene_node_set_position(&server->ov_bg_rect->node, out_box.x, out_box.y);

	struct wm_output *cur_wm_out = NULL;
	struct wm_output *o_it;
	wl_list_for_each(o_it, &server->outputs, link) {
		if (o_it->wlr_output == cur_out) { cur_wm_out = o_it; break; }
	}
	if (server->ov_output && server->ov_output != cur_wm_out) {
		cur_wm_out = server->ov_output;
		cur_out = cur_wm_out->wlr_output;
		wlr_output_layout_get_box(server->output_layout, cur_out, &out_box);
	}
	server->ov_output = cur_wm_out;

	int max_ws = 0;
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (!t->minimized && output_for_toplevel(t) == cur_wm_out && t->workspace > max_ws) max_ws = t->workspace;
	}
	if (cur_wm_out && cur_wm_out->active_ws > max_ws) max_ws = cur_wm_out->active_ws;
	int ws_count = max_ws + 1;
	if (ws_count < 2) ws_count = 2;
	if (ws_count > 4) ws_count = 4;

	double scale = 0.44;
	int ws_w = (int)(out_box.width * scale);
	int ws_h = (int)(out_box.height * scale);
	int ws_gap = 16;
	int total_h = ws_count * ws_h + (ws_count - 1) * ws_gap;
	if (total_h > out_box.height - 40) {
		scale = (double)(out_box.height - 40 - (ws_count - 1) * ws_gap) / (ws_count * out_box.height);
		ws_w = (int)(out_box.width * scale);
		ws_h = (int)(out_box.height * scale);
		total_h = ws_count * ws_h + (ws_count - 1) * ws_gap;
	}

	int start_x = out_box.x + (out_box.width - ws_w) / 2;
	int start_y = out_box.y + (out_box.height - total_h) / 2;
	server->ov_scale = scale;
	server->ov_start_x = start_x;
	server->ov_start_y = start_y;
	server->ov_ws_w = ws_w;
	server->ov_ws_h = ws_h;
	server->ov_ws_gap = ws_gap;
	server->ov_ws_count = ws_count;

	for (int ws = 0; ws < ws_count; ws++) {
		int wy = start_y + ws * (ws_h + ws_gap);
		bool is_cur_ws = (cur_wm_out && ws == cur_wm_out->active_ws);

		if (is_cur_ws) {
			server->ov_ws_bdr_rect = wlr_scene_rect_create(
				server->overview_tree, ws_w + 4, ws_h + 4, COL_OV_WS_BORDER
			);
			wlr_scene_node_set_position(&server->ov_ws_bdr_rect->node, start_x - 2, wy - 2);
		}

		if (cur_wm_out && cur_wm_out->wp_buf) {
			struct wlr_scene_buffer *wp = wlr_scene_buffer_create(server->overview_tree, cur_wm_out->wp_buf);
			wlr_scene_buffer_set_dest_size(wp, ws_w, ws_h);
			wlr_scene_node_set_position(&wp->node, start_x, wy);
		} else {
			server->ov_ws_bg_rects[ws] = wlr_scene_rect_create(
				server->overview_tree, ws_w, ws_h, COL_OV_WS_BG
			);
			wlr_scene_node_set_position(&server->ov_ws_bg_rects[ws]->node, start_x, wy);
		}

		int gap_s = (int)llround(TILING_GAP * scale);
		if (gap_s < 4) gap_s = 4;
		int total_tile_w = 0;
		if (server->tiling_mode) {
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (t->minimized || output_for_toplevel(t) != cur_wm_out || t->workspace != ws) continue;
				struct wlr_box geo = t->xdg_toplevel->base->geometry;
				int full_w = geo.width > 0 ? geo.width : 640;
				total_tile_w += (int)llround(full_w * scale) + gap_s;
			}
			if (total_tile_w > gap_s) total_tile_w -= gap_s;
		}
		int ov_scroll = 0;
		if (server->tiling_mode && total_tile_w + 2 * gap_s > ws_w) {
			struct wm_toplevel *ft = focused_wm_toplevel(server);
			int scan_x = 0;
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (t->minimized || output_for_toplevel(t) != cur_wm_out || t->workspace != ws) continue;
				struct wlr_box geo = t->xdg_toplevel->base->geometry;
				int full_w = geo.width > 0 ? geo.width : 640;
				int sw_i = (int)llround(full_w * scale);
				if (t == ft || t->active) {
					ov_scroll = scan_x + sw_i / 2 - ws_w / 2;
					break;
				}
				scan_x += sw_i + gap_s;
			}
			int max_ov_scroll = total_tile_w + 2 * gap_s - ws_w;
			if (ov_scroll < 0) ov_scroll = 0;
			if (ov_scroll > max_ov_scroll) ov_scroll = max_ov_scroll;
		}
		int cur_x = (total_tile_w > 0 && total_tile_w + 2 * gap_s <= ws_w)
			? (ws_w - total_tile_w) / 2
			: (gap_s - ov_scroll);
		wl_list_for_each(t, &server->tile_order, tile_link) {
			if (t->minimized || output_for_toplevel(t) != cur_wm_out || t->workspace != ws) continue;
			struct wlr_box geo = t->xdg_toplevel->base->geometry;
			int def_w = server->tiling_mode ? ((out_box.width - 3 * TILING_GAP) / 2 - 2 * TILING_ACTIVE_BORDER_PX) : 640;
			int def_h = server->tiling_mode ? (out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX) : 400;
			int full_w = geo.width > 0 ? geo.width : def_w;
			int full_h = geo.height > 0 ? geo.height : def_h;

			int sw = (int)llround(full_w * scale);
			int sh = (int)llround(full_h * scale);
			int rel_x = t->pre_tile_geo.x - out_box.x;
			int rel_y = t->pre_tile_geo.y - out_box.y;
			int max_rx = out_box.width - full_w;
			int max_ry = out_box.height - full_h;
			if (max_rx < 0) max_rx = 0;
			if (max_ry < 0) max_ry = 0;
			if (rel_x < 0) rel_x = 0;
			if (rel_x > max_rx) rel_x = max_rx;
			if (rel_y < 0) rel_y = 0;
			if (rel_y > max_ry) rel_y = max_ry;
			int tx = server->tiling_mode
				? (start_x + cur_x)
				: (start_x + (int)llround(rel_x * scale));
			int ty = server->tiling_mode
				? (wy + (ws_h - sh) / 2)
				: (wy + (int)llround(rel_y * scale));

			wlr_scene_node_set_enabled(&t->scene_tree->node, true);
			wlr_scene_node_raise_to_top(&t->scene_tree->node);
			apply_overview_scale(t, scale);

			const float *obcol = t->active ? server->cfg.border_color : server->cfg.inactive_border_color;
			set_rect_color_premul(t->border_top, obcol);
			set_rect_color_premul(t->border_bottom, obcol);
			set_rect_color_premul(t->border_left, obcol);
			set_rect_color_premul(t->border_right, obcol);
			wlr_scene_node_set_enabled(&t->border_top->node, true);
			wlr_scene_node_set_enabled(&t->border_bottom->node, true);
			wlr_scene_node_set_enabled(&t->border_left->node, true);
			wlr_scene_node_set_enabled(&t->border_right->node, true);
			wlr_scene_node_set_position(&t->border_top->node, 0, 0);
			wlr_scene_rect_set_size(t->border_top, sw > 0 ? sw : 1, 1);
			wlr_scene_node_set_position(&t->border_bottom->node, 0, sh > 1 ? sh - 1 : 0);
			wlr_scene_rect_set_size(t->border_bottom, sw > 0 ? sw : 1, 1);
			wlr_scene_node_set_position(&t->border_left->node, 0, 0);
			wlr_scene_rect_set_size(t->border_left, 1, sh > 0 ? sh : 1);
			wlr_scene_node_set_position(&t->border_right->node, sw > 1 ? sw - 1 : 0, 0);
			wlr_scene_rect_set_size(t->border_right, 1, sh > 0 ? sh : 1);
			for (int i = 0; i < 4; i++) wlr_scene_node_set_enabled(&t->border_corners[i]->node, false);
			wlr_scene_node_set_enabled(&t->titlebar_bg->node, false);
			wlr_scene_node_set_enabled(&t->btn_min_bar->node, false);
			for (int i = 0; i < 4; i++) wlr_scene_node_set_enabled(&t->btn_max_edges[i]->node, false);
			for (int i = 0; i < 10; i++) wlr_scene_node_set_enabled(&t->btn_close_dots[i]->node, false);
			int child_x = 0, child_y = 0;
			if (!wl_list_empty(&t->content_tree->children)) {
				struct wlr_scene_node *ch = wl_container_of(t->content_tree->children.next, ch, link);
				child_x = ch->x;
				child_y = ch->y;
			}
			wlr_scene_node_set_position(&t->content_tree->node, -child_x - (int)llround(geo.x * scale), -child_y - (int)llround(geo.y * scale));
			t->frame_w = sw;
			t->frame_h = sh;

			if (t != server->grabbed_toplevel || server->cursor_mode == CURSOR_PASSTHROUGH) {
				t->hiding_after_anim = false;
				if (!t->animating_pos) {
					t->anim_x = t->scene_tree->node.x;
					t->anim_y = t->scene_tree->node.y;
					t->vel_x = 0.0;
					t->vel_y = 0.0;
				}
				t->target_x = tx;
				t->target_y = ty;
				t->pos_anim_spec = server->cfg.anims.overview_open_close;
				if (abs(t->scene_tree->node.x - tx) > 1 || abs(t->scene_tree->node.y - ty) > 1) {
					t->animating_pos = true;
				}
			}
			cur_x += sw + gap_s;
		}
	}
	float oa = (float)server->ov_alpha;
	if (oa < 0.0f) oa = 0.0f;
	if (oa > 1.0f) oa = 1.0f;
	if (server->overview_tree) {
		wlr_scene_node_for_each_buffer(&server->overview_tree->node, opacity_iter, &oa);
		if (server->ov_bg_rect) {
			float bgc[4] = {server->cfg.canvas_color[0] * 0.7f, server->cfg.canvas_color[1] * 0.7f, server->cfg.canvas_color[2] * 0.7f, 0.94f * oa};
			float bgp[4] = {bgc[0]*bgc[3], bgc[1]*bgc[3], bgc[2]*bgc[3], bgc[3]};
			wlr_scene_rect_set_color(server->ov_bg_rect, bgp);
		}
		if (server->ov_ws_bdr_rect) {
			float bc[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.80f * oa};
			float bp[4] = {bc[0]*bc[3], bc[1]*bc[3], bc[2]*bc[3], bc[3]};
			wlr_scene_rect_set_color(server->ov_ws_bdr_rect, bp);
		}
		for (int wi = 0; wi < MAX_WORKSPACES; wi++) {
			if (server->ov_ws_bg_rects[wi]) {
				float wc[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.95f * oa};
				float wp[4] = {wc[0]*wc[3], wc[1]*wc[3], wc[2]*wc[3], wc[3]};
				wlr_scene_rect_set_color(server->ov_ws_bg_rects[wi], wp);
			}
		}
	}
	start_anim_loop(server);
}

static void toggle_overview(struct wm_server *server) {
	if (server->cursor_mode != CURSOR_PASSTHROUGH) reset_cursor_mode(server);
	if (server->overview_mode) {
		server->overview_mode = false;
		server->ov_closing = true;
		server->ov_animating_scale = true;
		server->ov_vel_scale = 0.0;
		server->ov_vel_alpha = 0.0;
		struct wm_output *ov_out = server->ov_output;
		server->ov_output = NULL;
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (ov_out && output_for_toplevel(t) != ov_out) continue;
			apply_overview_scale(t, 1.0);
			update_toplevel_decorations(t);
			struct wm_output *out = output_for_toplevel(t);
			bool vis = (!t->minimized && out && t->workspace == out->active_ws);
			wlr_scene_node_set_enabled(&t->scene_tree->node, vis);
			t->anim_alpha = 0.25;
			t->target_alpha = 1.0;
			t->vel_alpha = 0.0;
			t->animating_alpha = true;
			apply_toplevel_opacity(t);
			if (!server->tiling_mode && t->has_pre_tile_geo) {
				wlr_xdg_toplevel_set_size(
					t->xdg_toplevel,
					t->pre_tile_geo.width,
					t->pre_tile_geo.height
				);
				t->target_x = t->pre_tile_geo.x;
				t->target_y = t->pre_tile_geo.y;
				t->pos_anim_spec = server->cfg.anims.overview_open_close;
				t->anim_x = t->pre_tile_geo.x;
				t->anim_y = t->pre_tile_geo.y + 14;
				wlr_scene_node_set_position(&t->scene_tree->node, (int)t->anim_x, (int)t->anim_y);
				t->animating_pos = true;
			}
		}
		if (server->tiling_mode) {
			layout_tiling(server, focused_wm_toplevel(server));
		}
		start_anim_loop(server);
		return;
	}

	struct wm_output *cur_wm_out = current_cursor_output(server);
	server->ov_output = cur_wm_out;
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (cur_wm_out && output_for_toplevel(t) != cur_wm_out) continue;
		if (!server->tiling_mode) {
			struct wm_output *out = output_for_toplevel(t);
			bool is_active_vis = (out && t->workspace == out->active_ws && !t->hiding_after_anim && !t->minimized);
			if (is_active_vis || !t->has_pre_tile_geo) {
				struct wlr_box geo = t->xdg_toplevel->base->geometry;
				t->pre_tile_geo.x = is_active_vis ? t->scene_tree->node.x : 40;
				t->pre_tile_geo.y = is_active_vis ? t->scene_tree->node.y : 40;
				t->pre_tile_geo.width = geo.width > 0 ? geo.width : 640;
				t->pre_tile_geo.height = geo.height > 0 ? geo.height : 400;
				t->has_pre_tile_geo = true;
			}
		}
	}
	server->overview_mode = true;
	server->ov_closing = false;
	server->ov_cur_scale = 1.0;
	server->ov_last_scale = 1.0;
	server->ov_vel_scale = 0.0;
	server->ov_alpha = 0.0;
	server->ov_vel_alpha = 0.0;
	server->ov_animating_scale = true;
	layout_overview(server);
	wl_list_for_each(t, &server->toplevels, link) {
		if ((!server->ov_output || output_for_toplevel(t) == server->ov_output) && !t->minimized) {
			t->anim_x = t->target_x;
			t->anim_y = t->target_y - 14;
			wlr_scene_node_set_position(&t->scene_tree->node, (int)t->anim_x, (int)t->anim_y);
			t->animating_pos = true;
			t->anim_alpha = 0.25;
			t->target_alpha = 1.0;
			t->vel_alpha = 0.0;
			t->animating_alpha = true;
			apply_toplevel_opacity(t);
		}
	}
}

static void toggle_tiling_mode(struct wm_server *server) {
	server->tiling_mode = !server->tiling_mode;
	struct wm_toplevel *t;

	if (server->overview_mode) {
		if (server->tiling_mode) {
			struct wm_output *out;
			wl_list_for_each(out, &server->outputs, link) {
				struct wlr_box out_box;
				wlr_output_layout_get_box(server->output_layout, out->wlr_output, &out_box);
				if (out_box.width <= 0 || out_box.height <= 0) continue;
				for (int ws = 0; ws < MAX_WORKSPACES; ws++) {
					int count = 0;
					wl_list_for_each(t, &server->tile_order, tile_link) {
						if (!t->minimized && !t->force_floating && output_for_toplevel(t) == out && t->workspace == ws) count++;
					}
					if (count == 0) continue;
					int col_w = (int)llround((out_box.width - 2 * TILING_GAP) * 0.6) - 2 * TILING_ACTIVE_BORDER_PX;
					int col_h = out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
					if (col_w < 120) col_w = 120;
					if (col_h < 120) col_h = 120;
					int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
					wl_list_for_each(t, &server->tile_order, tile_link) {
						if (t->minimized || t->force_floating || output_for_toplevel(t) != out || t->workspace != ws) continue;
						int w = (t->tile_width > 0) ? t->tile_width : col_w;
						if (w < 120) w = 120;
						if (w > max_w) w = max_w;
						wlr_xdg_toplevel_set_size(t->xdg_toplevel, w, col_h);
					}
				}
			}
		} else {
			wl_list_for_each(t, &server->toplevels, link) {
				if (t->has_pre_tile_geo) {
					wlr_xdg_toplevel_set_size(
						t->xdg_toplevel,
						t->pre_tile_geo.width,
						t->pre_tile_geo.height
					);
				}
			}
		}
		wl_display_flush_clients(server->wl_display);
		layout_overview(server);
		return;
	}

	if (server->tiling_mode) {
		wl_list_for_each(t, &server->toplevels, link) {
			struct wm_output *out = output_for_toplevel(t);
			bool is_active_vis = (out && t->workspace == out->active_ws && !t->hiding_after_anim && !t->minimized);
			if (is_active_vis || !t->has_pre_tile_geo) {
				struct wlr_box geo = t->xdg_toplevel->base->geometry;
				t->pre_tile_geo.x = is_active_vis ? t->scene_tree->node.x : 40;
				t->pre_tile_geo.y = is_active_vis ? t->scene_tree->node.y : 40;
				t->pre_tile_geo.width = geo.width > 0 ? geo.width : 640;
				t->pre_tile_geo.height = geo.height > 0 ? geo.height : 400;
				t->has_pre_tile_geo = true;
			}
			update_toplevel_decorations(t);
		}
		layout_tiling(server, focused_wm_toplevel(server));
	} else {
		wl_list_for_each(t, &server->toplevels, link) {
			update_toplevel_decorations(t);
			if (t->has_pre_tile_geo) {
				struct wm_output *out = output_for_toplevel(t);
				bool is_vis = (out && t->workspace == out->active_ws && !t->minimized);
				wlr_xdg_toplevel_set_size(
					t->xdg_toplevel,
					t->pre_tile_geo.width,
					t->pre_tile_geo.height
				);
				if (is_vis) {
					t->target_x = t->pre_tile_geo.x;
					t->target_y = t->pre_tile_geo.y;
					t->pos_anim_spec = server->cfg.anims.window_movement;
					t->anim_x = t->scene_tree->node.x;
					t->anim_y = t->scene_tree->node.y;
					t->animating_pos = true;
				}
			}
		}
		start_anim_loop(server);
		wl_display_flush_clients(server->wl_display);
	}
}

static struct wm_toplevel *desktop_toplevel_at(
	struct wm_server *server,
	double lx,
	double ly,
	struct wlr_surface **surface,
	double *sx,
	double *sy
) {
	struct wlr_scene_node *node =
		wlr_scene_node_at(&server->scene->tree.node, lx, ly, sx, sy);
	if (node == NULL) return NULL;

	if (node->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_buffer *scene_buffer = wlr_scene_buffer_from_node(node);
		struct wlr_scene_surface *scene_surface =
			wlr_scene_surface_try_from_buffer(scene_buffer);
		if (!scene_surface) return NULL;
		*surface = scene_surface->surface;
	} else if (node->type == WLR_SCENE_NODE_RECT) {
		*surface = NULL;
	} else {
		return NULL;
	}

	struct wlr_scene_tree *tree = node->parent;
	while (tree != NULL && tree->node.data == NULL) {
		tree = tree->node.parent;
	}
	return tree ? tree->node.data : NULL;
}

static void reset_cursor_mode(struct wm_server *server) {
	if (server->cursor_mode == CURSOR_MOVE && server->grabbed_toplevel != NULL && server->overview_mode) {
		struct wm_toplevel *t = server->grabbed_toplevel;
		struct wm_output *out = output_for_toplevel(t);
		struct wlr_box out_box = {0};
		if (out) wlr_output_layout_get_box(server->output_layout, out->wlr_output, &out_box);
		int stride = server->ov_ws_h + server->ov_ws_gap;
		int drop_ws = (stride > 0) ? ((int)server->cursor->y - server->ov_start_y) / stride : t->workspace;
		if (drop_ws < 0) drop_ws = 0;
		if (drop_ws >= MAX_WORKSPACES) drop_ws = MAX_WORKSPACES - 1;
		t->workspace = drop_ws;
		if (out) out->active_ws = drop_ws;
		if (server->tiling_mode) {
			int drop_cx = t->scene_tree->node.x + t->frame_w / 2;
			wl_list_remove(&t->tile_link);
			struct wl_list *ins_before = &server->tile_order;
			struct wm_toplevel *other;
			wl_list_for_each(other, &server->tile_order, tile_link) {
				if (other->minimized || other->workspace != drop_ws) continue;
				int ocx = other->scene_tree->node.x + other->frame_w / 2;
				if (drop_cx < ocx) {
					ins_before = &other->tile_link;
					break;
				}
			}
			wl_list_insert(ins_before->prev, &t->tile_link);
		} else if (server->ov_scale > 0.05) {
			int wy = server->ov_start_y + drop_ws * stride;
			t->pre_tile_geo.x = out_box.x + (int)llround((t->scene_tree->node.x - server->ov_start_x) / server->ov_scale);
			t->pre_tile_geo.y = out_box.y + (int)llround((t->scene_tree->node.y - wy) / server->ov_scale);
			t->has_pre_tile_geo = true;
		}
		server->cursor_mode = CURSOR_PASSTHROUGH;
		server->grabbed_toplevel = NULL;
		layout_overview(server);
	} else if (server->cursor_mode == CURSOR_MOVE && server->grabbed_toplevel != NULL && server->tiling_mode) {
		struct wm_toplevel *t = server->grabbed_toplevel;
		server->cursor_mode = CURSOR_PASSTHROUGH;
		server->grabbed_toplevel = NULL;
		layout_tiling(server, t);
	} else if (server->cursor_mode == CURSOR_MOVE && server->grabbed_toplevel != NULL) {
		struct wm_toplevel *t = server->grabbed_toplevel;
		int fx = t->scene_tree->node.x;
		int fy = t->scene_tree->node.y;
		struct wm_output *out = output_for_toplevel(t);
		if (out) {
			struct wlr_box ob;
			wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
			int max_x = ob.x + ob.width - t->frame_w;
			int max_y = ob.y + ob.height - t->frame_h;
			if (max_x < ob.x) max_x = ob.x;
			if (max_y < ob.y) max_y = ob.y;
			if (fx < ob.x) fx = ob.x;
			if (fx > max_x) fx = max_x;
			if (fy < ob.y) fy = ob.y;
			if (fy > max_y) fy = max_y;
			if (fx != t->scene_tree->node.x || fy != t->scene_tree->node.y) {
				t->anim_x = t->scene_tree->node.x;
				t->anim_y = t->scene_tree->node.y;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
				t->target_x = fx;
				t->target_y = fy;
				t->pos_anim_spec = server->cfg.anims.window_movement;
				t->animating_pos = true;
				start_anim_loop(server);
			}
		}
		struct wlr_output *drop_wo = wlr_output_layout_output_at(server->output_layout, fx + t->frame_w / 2.0, fy + t->frame_h / 2.0);
		if (drop_wo) {
			struct wm_output *do_it;
			wl_list_for_each(do_it, &server->outputs, link) {
				if (do_it->wlr_output == drop_wo) { t->output = do_it; break; }
			}
		}
		t->pre_tile_geo.x = fx;
		t->pre_tile_geo.y = fy;
		t->has_pre_tile_geo = true;
	}
	if (server->cursor_mode == CURSOR_RESIZE && server->grabbed_toplevel != NULL) {
		flush_pending_resize(server);
		if (server->tiling_mode) {
			server->grabbed_toplevel->tile_width = server->last_sent_w;
			layout_tiling(server, server->grabbed_toplevel);
		}
		wlr_xdg_toplevel_set_resizing(server->grabbed_toplevel->xdg_toplevel, false);
		wlr_scene_node_set_enabled(&server->resize_outline->node, false);
		if (server->resize_timer_armed) {
			wl_event_source_timer_update(server->resize_timer, 0);
			server->resize_timer_armed = false;
		}
	}
	server->cursor_mode = CURSOR_PASSTHROUGH;
	server->grabbed_toplevel = NULL;
	server->resize_pending = false;
	wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
}

static void begin_interactive(
	struct wm_toplevel *toplevel,
	enum cursor_mode mode,
	uint32_t edges
) {
	struct wm_server *server = toplevel->server;
	if (toplevel->maximized && mode == CURSOR_MOVE) {
		toggle_maximize_toplevel(toplevel);
	}
	server->grabbed_toplevel = toplevel;
	server->cursor_mode = mode;

	toplevel->animating_pos = false;
	toplevel->vel_x = 0.0;
	toplevel->vel_y = 0.0;

	if (mode == CURSOR_MOVE) {
		server->grab_x = server->cursor->x - toplevel->scene_tree->node.x;
		server->grab_y = server->cursor->y - toplevel->scene_tree->node.y;
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "fleur");
	} else {
		struct wlr_box geo_box = toplevel->xdg_toplevel->base->geometry;
		double sc = (server->overview_mode && server->ov_scale > 0.05) ? server->ov_scale : 1.0;
		int bpx, tbh;
		effective_deco_insets(server, NULL, &bpx, &tbh);
		int content_x = toplevel->scene_tree->node.x + bpx;
		int content_y = toplevel->scene_tree->node.y + tbh;
		int cw = (int)((geo_box.width > 0 ? geo_box.width : 640) * sc);
		int ch = (int)((geo_box.height > 0 ? geo_box.height : 400) * sc);

		server->grab_geobox.x = content_x;
		server->grab_geobox.y = content_y;
		server->grab_geobox.width = cw;
		server->grab_geobox.height = ch;

		double border_x = content_x + ((edges & WLR_EDGE_RIGHT) ? cw : 0);
		double border_y = content_y + ((edges & WLR_EDGE_BOTTOM) ? ch : 0);
		server->grab_x = server->cursor->x - border_x;
		server->grab_y = server->cursor->y - border_y;

		server->resize_edges = edges;
		server->resize_anchor_right = content_x + cw;
		server->resize_anchor_bottom = content_y + ch;
		server->last_sent_w = cw;
		server->last_sent_h = ch;
		server->pending_resize_w = cw;
		server->pending_resize_h = ch;
		server->resize_pending = false;

		wlr_xdg_toplevel_set_resizing(toplevel->xdg_toplevel, true);
		update_resize_outline(
			server,
			toplevel->scene_tree->node.x,
			toplevel->scene_tree->node.y,
			toplevel->frame_w,
			toplevel->frame_h
		);
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "se-resize");
	}
}

static void process_cursor_move(struct wm_server *server) {
	struct wm_toplevel *toplevel = server->grabbed_toplevel;
	int nx = (int)(server->cursor->x - server->grab_x);
	int ny = (int)(server->cursor->y - server->grab_y);

	wlr_scene_node_set_position(&toplevel->scene_tree->node, nx, ny);
	update_toplevel_blur(toplevel);

	if (server->tiling_mode) {
		double cx = nx + toplevel->frame_w / 2.0;
		struct wl_list *prev = toplevel->tile_link.prev;
		if (prev != &server->tile_order) {
			struct wm_toplevel *left = wl_container_of(prev, left, tile_link);
			if (!left->minimized && left->workspace == toplevel->workspace &&
			    cx < left->scene_tree->node.x + left->frame_w / 2.0) {
				wl_list_remove(&toplevel->tile_link);
				wl_list_insert(left->tile_link.prev, &toplevel->tile_link);
				layout_tiling(server, toplevel);
				wlr_scene_node_set_position(&toplevel->scene_tree->node, nx, ny);
				update_toplevel_blur(toplevel);
				toplevel->animating_pos = false;
				return;
			}
		}
		struct wl_list *next = toplevel->tile_link.next;
		if (next != &server->tile_order) {
			struct wm_toplevel *right = wl_container_of(next, right, tile_link);
			if (!right->minimized && right->workspace == toplevel->workspace &&
			    cx > right->scene_tree->node.x + right->frame_w / 2.0) {
				wl_list_remove(&toplevel->tile_link);
				wl_list_insert(&right->tile_link, &toplevel->tile_link);
				layout_tiling(server, toplevel);
				wlr_scene_node_set_position(&toplevel->scene_tree->node, nx, ny);
				update_toplevel_blur(toplevel);
				toplevel->animating_pos = false;
			}
		}
	}
}

static void process_cursor_resize(struct wm_server *server) {
	int bpx, tbh;
	effective_deco_insets(server, NULL, &bpx, &tbh);
	double border_x = server->cursor->x - server->grab_x;
	double border_y = server->cursor->y - server->grab_y;
	int cur_x = server->grabbed_toplevel->scene_tree->node.x + bpx;
	int cur_y = server->grabbed_toplevel->scene_tree->node.y + tbh;
	int new_left = cur_x;
	int new_right = (server->resize_edges & WLR_EDGE_LEFT) ? server->resize_anchor_right : (cur_x + server->grab_geobox.width);
	int new_top = cur_y;
	int new_bottom = (server->resize_edges & WLR_EDGE_TOP) ? server->resize_anchor_bottom : (cur_y + server->grab_geobox.height);

	if (server->resize_edges & WLR_EDGE_TOP) {
		new_top = (int)border_y;
		if (new_top > new_bottom - 64) new_top = new_bottom - 64;
	} else if (server->resize_edges & WLR_EDGE_BOTTOM) {
		new_bottom = (int)border_y;
		if (new_bottom < new_top + 64) new_bottom = new_top + 64;
	}

	if (server->resize_edges & WLR_EDGE_LEFT) {
		new_left = (int)border_x;
		if (new_left > new_right - 64) new_left = new_right - 64;
	} else if (server->resize_edges & WLR_EDGE_RIGHT) {
		new_right = (int)border_x;
		if (new_right < new_left + 64) new_right = new_left + 64;
	}

	if (server->overview_mode) {
		int wy = server->ov_start_y + server->grabbed_toplevel->workspace * (server->ov_ws_h + server->ov_ws_gap);
		if (new_left < server->ov_start_x) new_left = server->ov_start_x;
		if (new_right > server->ov_start_x + server->ov_ws_w) new_right = server->ov_start_x + server->ov_ws_w;
		if (new_top < wy) new_top = wy;
		if (new_bottom > wy + server->ov_ws_h) new_bottom = wy + server->ov_ws_h;
	} else if (!server->tiling_mode) {
		struct wm_output *out = output_for_toplevel(server->grabbed_toplevel);
		if (out) {
			struct wlr_box ob;
			wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
			if (new_left - bpx < ob.x) new_left = ob.x + bpx;
			if (new_right + bpx > ob.x + ob.width) new_right = ob.x + ob.width - bpx;
			if (new_top - tbh < ob.y) new_top = ob.y + tbh;
			if (new_bottom + bpx > ob.y + ob.height) new_bottom = ob.y + ob.height - bpx;
		}
	}
	int new_width = new_right - new_left;
	int new_height = new_bottom - new_top;
	if (new_width < 64) new_width = 64;
	if (new_height < 64) new_height = 64;

	update_resize_outline(
		server,
		new_left - bpx,
		new_top - tbh,
		new_width + 2 * bpx,
		new_height + tbh + bpx
	);

	double sc = (server->overview_mode && server->ov_scale > 0.05) ? server->ov_scale : 1.0;
	server->pending_resize_w = (int)(new_width / sc);
	server->pending_resize_h = (int)(new_height / sc);
	server->resize_pending = true;

	if (!server->resize_timer_armed) {
		flush_pending_resize(server);
		wl_event_source_timer_update(server->resize_timer, RESIZE_THROTTLE_MS);
		server->resize_timer_armed = true;
	}
}

static void process_cursor_motion(struct wm_server *server, uint32_t time) {
	if (server->screenshot_mode) {
		if (server->ss_dragging) {
			int cx = (int)llround(server->cursor->x);
			int cy = (int)llround(server->cursor->y);
			server->ss_sel_x = cx < server->ss_start_x ? cx : server->ss_start_x;
			server->ss_sel_y = cy < server->ss_start_y ? cy : server->ss_start_y;
			server->ss_sel_w = abs(cx - server->ss_start_x);
			server->ss_sel_h = abs(cy - server->ss_start_y);
			update_screenshot_ui(server);
		}
		return;
	}
	if (server->launcher_active && server->launcher_tree) {
		int lx0 = server->launcher_tree->node.x;
		int ly0 = server->launcher_tree->node.y;
		int lw = 480;
		int all_m[MAX_LAUNCHER_APPS];
		int total_c = filter_launcher_apps(server, all_m, MAX_LAUNCHER_APPS);
		int vis_c = total_c - server->launcher_scroll;
		if (vis_c > LAUNCHER_MAX_VISIBLE) vis_c = LAUNCHER_MAX_VISIBLE;
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= lx0 + 12 && mx <= lx0 + lw - 12 && my >= ly0 + 56) {
			int row = (my - (ly0 + 56)) / 38;
			int rel_y = (my - (ly0 + 56)) % 38;
			if (row >= 0 && row < vis_c && rel_y < 34) {
				int nsel = server->launcher_scroll + row;
				if (nsel != server->launcher_sel) {
					server->launcher_sel = nsel;
					update_launcher_ui(server);
				}
			}
		}
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		return;
	}
	if (server->cursor_mode == CURSOR_MOVE) {
		process_cursor_move(server);
		return;
	} else if (server->cursor_mode == CURSOR_RESIZE) {
		process_cursor_resize(server);
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct wm_toplevel *toplevel = desktop_toplevel_at(
		server,
		server->cursor->x,
		server->cursor->y,
		&surface,
		&sx,
		&sy
	);

	if (server->tiling_mode && !server->overview_mode && !server->switcher_active &&
	    toplevel != NULL && !toplevel->active && !toplevel->minimized) {
		focus_toplevel_ex(toplevel, false);
	}

	if (!toplevel || !surface) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
	}
	if (surface) {
		wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
		wlr_seat_pointer_notify_motion(server->seat, time, sx, sy);
	} else {
		wlr_seat_pointer_clear_focus(server->seat);
	}
}

static void server_cursor_motion(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, cursor_motion);
	struct wlr_pointer_motion_event *event = data;
	wlr_cursor_move(server->cursor, &event->pointer->base, event->delta_x, event->delta_y);
	process_cursor_motion(server, event->time_msec);
}

static void server_cursor_motion_absolute(
	struct wl_listener *listener,
	void *data
) {
	struct wm_server *server = wl_container_of(listener, server, cursor_motion_absolute);
	struct wlr_pointer_motion_absolute_event *event = data;
	wlr_cursor_warp_absolute(server->cursor, &event->pointer->base, event->x, event->y);
	process_cursor_motion(server, event->time_msec);
}

static bool handle_decoration_click(
	struct wm_toplevel *toplevel,
	uint32_t button
) {
	if (button != BTN_LEFT || toplevel->server->tiling_mode || toplevel->server->overview_mode) return false;
	struct wm_server *server = toplevel->server;
	int bpx, tbh;
	effective_deco_insets(server, NULL, &bpx, &tbh);
	int lx = (int)server->cursor->x - toplevel->scene_tree->node.x;
	int ly = (int)server->cursor->y - toplevel->scene_tree->node.y;

	if (tbh >= SSD_BTN_SIZE && ly >= 0 && ly < tbh) {
		int by = (tbh - SSD_BTN_SIZE) / 2;
		int close_x = toplevel->frame_w - bpx - SSD_BTN_MARGIN - SSD_BTN_SIZE - 4;
		int max_x = close_x - SSD_BTN_GAP - SSD_BTN_SIZE;
		int min_x = max_x - SSD_BTN_GAP - SSD_BTN_SIZE;

		if (ly >= by && ly < by + SSD_BTN_SIZE) {
			if (lx >= close_x && lx < close_x + SSD_BTN_SIZE) {
				close_toplevel_animated(toplevel);
				return true;
			}
			if (lx >= max_x && lx < max_x + SSD_BTN_SIZE) {
				toggle_maximize_toplevel(toplevel);
				return true;
			}
			if (lx >= min_x && lx < min_x + SSD_BTN_SIZE) {
				minimize_toplevel(toplevel);
				return true;
			}
		}

		begin_interactive(toplevel, CURSOR_MOVE, 0);
		return true;
	}

	uint32_t edges = 0;
	if (lx < bpx + 6) edges |= WLR_EDGE_LEFT;
	else if (lx >= toplevel->frame_w - bpx - 6) edges |= WLR_EDGE_RIGHT;
	if (ly >= toplevel->frame_h - bpx - 6) edges |= WLR_EDGE_BOTTOM;
	if (edges != 0) {
		begin_interactive(toplevel, CURSOR_RESIZE, edges);
		return true;
	}
	return false;
}

static void server_cursor_button(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, cursor_button);
	struct wlr_pointer_button_event *event = data;
	if (server->screenshot_mode) {
		if (event->button == BTN_LEFT) {
			if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
				server->ss_dragging = true;
				server->ss_start_x = (int)llround(server->cursor->x);
				server->ss_start_y = (int)llround(server->cursor->y);
				server->ss_sel_x = server->ss_start_x;
				server->ss_sel_y = server->ss_start_y;
				server->ss_sel_w = 0;
				server->ss_sel_h = 0;
				update_screenshot_ui(server);
			} else {
				server->ss_dragging = false;
			}
		}
		return;
	}

	if (server->launcher_active && server->launcher_tree && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		if (event->button == BTN_LEFT) {
			int lx0 = server->launcher_tree->node.x;
			int ly0 = server->launcher_tree->node.y;
			int lw = 480;
			int lh = 68 + LAUNCHER_MAX_VISIBLE * 38;
			int mx = (int)llround(server->cursor->x);
			int my = (int)llround(server->cursor->y);
			if (mx >= lx0 && mx <= lx0 + lw && my >= ly0 && my <= ly0 + lh) {
				int all_m[MAX_LAUNCHER_APPS];
				int total_c = filter_launcher_apps(server, all_m, MAX_LAUNCHER_APPS);
				int vis_c = total_c - server->launcher_scroll;
				if (vis_c > LAUNCHER_MAX_VISIBLE) vis_c = LAUNCHER_MAX_VISIBLE;
				if (mx >= lx0 + 12 && mx <= lx0 + lw - 12 && my >= ly0 + 56) {
					int row = (my - (ly0 + 56)) / 38;
					int rel_y = (my - (ly0 + 56)) % 38;
					if (row >= 0 && row < vis_c && rel_y < 34) {
						int idx = server->launcher_scroll + row;
						spawn_command_async(server, server->apps[all_m[idx]].exec);
						hide_launcher(server);
					}
				}
			} else {
				hide_launcher(server);
			}
		}
		return;
	}
	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		if (server->cursor_mode != CURSOR_PASSTHROUGH) {
			reset_cursor_mode(server);
			return;
		}
		wlr_seat_pointer_notify_button(server->seat, event->time_msec, event->button, event->state);
		return;
	}

	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct wm_toplevel *toplevel = desktop_toplevel_at(
		server,
		server->cursor->x,
		server->cursor->y,
		&surface,
		&sx,
		&sy
	);

	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(server->seat);
	uint32_t modifiers = keyboard ? wlr_keyboard_get_modifiers(keyboard) : 0;

	if ((modifiers & server->mod_mask) && toplevel != NULL) {
		focus_toplevel(toplevel);
		if (event->button == BTN_LEFT) {
			begin_interactive(toplevel, CURSOR_MOVE, 0);
			return;
		}
		if (event->button == BTN_RIGHT) {
			double cx = toplevel->scene_tree->node.x + toplevel->frame_w / 2.0;
			double cy = toplevel->scene_tree->node.y + toplevel->frame_h / 2.0;
			uint32_t edges =
				(server->cursor->x < cx ? WLR_EDGE_LEFT : WLR_EDGE_RIGHT) |
				(server->cursor->y < cy ? WLR_EDGE_TOP : WLR_EDGE_BOTTOM);
			begin_interactive(toplevel, CURSOR_RESIZE, edges);
			return;
		}
	}

	if (toplevel != NULL) {
		focus_toplevel(toplevel);
		if (surface == NULL && handle_decoration_click(toplevel, event->button)) return;
	}

	wlr_seat_pointer_notify_button(server->seat, event->time_msec, event->button, event->state);
}

static void server_cursor_axis(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, cursor_axis);
	struct wlr_pointer_axis_event *event = data;
	if (server->launcher_active && event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL) {
		int matches[MAX_LAUNCHER_APPS];
		int count = filter_launcher_apps(server, matches, MAX_LAUNCHER_APPS);
		if (count > 0) {
			int dir = (event->delta > 0) ? 1 : -1;
			server->launcher_sel += dir;
			if (server->launcher_sel < 0) server->launcher_sel = 0;
			if (server->launcher_sel >= count) server->launcher_sel = count - 1;
			update_launcher_ui(server);
		}
		return;
	}
	wlr_seat_pointer_notify_axis(
		server->seat,
		event->time_msec,
		event->orientation,
		event->delta,
		event->delta_discrete,
		event->source,
		event->relative_direction
	);
}

static void server_cursor_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_server *server = wl_container_of(listener, server, cursor_frame);
	wlr_seat_pointer_notify_frame(server->seat);
}

static void adjust_tile_width(struct wm_server *server, int delta_pct) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t || !server->tiling_mode) return;
	struct wm_output *out = output_for_toplevel(t);
	if (!out) return;
	struct wlr_box out_box;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &out_box);
	int cur_w = t->xdg_toplevel->base->geometry.width;
	if (cur_w <= 0) cur_w = out_box.width / 2;
	int step = (out_box.width * delta_pct) / 100;
	if (step == 0) step = (delta_pct > 0) ? 40 : -40;
	int nw = cur_w + step;
	int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
	if (nw < 120) nw = 120;
	if (nw > max_w) nw = max_w;
	t->tile_width = nw;
	layout_tiling(server, t);
}


static struct wm_output *find_adjacent_output(struct wm_server *server, struct wm_output *cur, int dir) {
	if (!cur) return NULL;
	struct wlr_box cur_box;
	wlr_output_layout_get_box(server->output_layout, cur->wlr_output, &cur_box);
	struct wm_output *best = NULL;
	int best_dx = 0;
	struct wm_output *o;
	wl_list_for_each(o, &server->outputs, link) {
		if (o == cur) continue;
		struct wlr_box ob;
		wlr_output_layout_get_box(server->output_layout, o->wlr_output, &ob);
		int dx = ob.x - cur_box.x;
		if ((dir < 0 && dx < 0) || (dir > 0 && dx > 0)) {
			int adx = abs(dx);
			if (!best || adx < best_dx) {
				best = o;
				best_dx = adx;
			}
		}
	}
	return best;
}

static struct wm_output *current_cursor_output(struct wm_server *server) {
	struct wlr_output *wo = wlr_output_layout_output_at(server->output_layout, server->cursor->x, server->cursor->y);
	struct wm_output *o;
	wl_list_for_each(o, &server->outputs, link) {
		if (o->wlr_output == wo) return o;
	}
	if (!wl_list_empty(&server->outputs)) {
		return wl_container_of(server->outputs.next, o, link);
	}
	return NULL;
}

static void focus_monitor_direction(struct wm_server *server, int dir) {
	struct wm_output *cur = current_cursor_output(server);
	struct wm_output *target = find_adjacent_output(server, cur, dir);
	if (!target) return;
	struct wlr_box tb;
	wlr_output_layout_get_box(server->output_layout, target->wlr_output, &tb);
	wlr_cursor_warp(server->cursor, NULL, tb.x + tb.width / 2.0, tb.y + tb.height / 2.0);
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (!t->minimized && output_for_toplevel(t) == target && t->workspace == target->active_ws) {
			focus_toplevel(t);
			return;
		}
	}
	wlr_seat_keyboard_notify_clear_focus(server->seat);
}

static void move_focused_to_monitor(struct wm_server *server, int dir) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t) return;
	struct wm_output *cur = output_for_toplevel(t);
	struct wm_output *target = find_adjacent_output(server, cur, dir);
	if (!target) return;
	struct wlr_box tb;
	wlr_output_layout_get_box(server->output_layout, target->wlr_output, &tb);
	t->output = target;
	t->workspace = target->active_ws;
	int nx = tb.x + TILING_GAP;
	int ny = tb.y + TILING_GAP;
	if (!server->tiling_mode) {
		nx = tb.x + (tb.width - t->frame_w) / 2;
		ny = tb.y + (tb.height - t->frame_h) / 2;
	}
	wlr_scene_node_set_position(&t->scene_tree->node, nx, ny);
	t->anim_x = nx;
	t->anim_y = ny;
	t->target_x = nx;
	t->target_y = ny;
	t->pre_tile_geo.x = nx;
	t->pre_tile_geo.y = ny;
	wlr_cursor_warp(server->cursor, NULL, tb.x + tb.width / 2.0, tb.y + tb.height / 2.0);
	focus_toplevel(t);
	if (server->tiling_mode) layout_tiling(server, t);
	if (server->overview_mode) layout_overview(server);
}

static void toggle_col_width_full(struct wm_server *server) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t || !server->tiling_mode) return;
	struct wm_output *out = output_for_toplevel(t);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	int full_w = ob.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
	if (full_w < 120) full_w = 120;
	int def_w = (int)llround((ob.width - 2 * TILING_GAP) * 0.6) - 2 * TILING_ACTIVE_BORDER_PX;
	if (def_w < 120) def_w = 120;
	int cur_w = t->tile_width > 0 ? t->tile_width : def_w;
	if (abs(cur_w - full_w) <= 8) {
		t->tile_width = def_w;
	} else {
		t->tile_width = full_w;
	}
	layout_tiling(server, t);
}

static void center_focused_window(struct wm_server *server) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t) return;
	struct wm_output *out = output_for_toplevel(t);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;
	if (server->tiling_mode && !server->overview_mode) {
		int def_w = (int)llround((ob.width - 2 * TILING_GAP) * 0.6) - 2 * TILING_ACTIVE_BORDER_PX;
		if (def_w < 120) def_w = 120;
		int max_w = ob.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
		double cur_x = 0.0;
		double item_x = 0.0;
		int item_fw = 0;
		struct wm_toplevel *it;
		wl_list_for_each(it, &server->tile_order, tile_link) {
			if (it->minimized || it->force_floating || output_for_toplevel(it) != out || it->workspace != out->active_ws) continue;
			int w = (it->tile_width > 0) ? it->tile_width : def_w;
			if (w < 120) w = 120;
			if (w > max_w) w = max_w;
			int fw = w + 2 * TILING_ACTIVE_BORDER_PX;
			if (it == t) {
				item_x = cur_x;
				item_fw = fw;
			}
			cur_x += fw + TILING_GAP;
		}
		double view_w = ob.width - 2 * TILING_GAP;
		double target_scroll = item_x - (view_w - item_fw) / 2.0;
		out->target_scroll_x = target_scroll;
		out->scroll_animating = true;
		start_anim_loop(server);
	} else if (!server->overview_mode) {
		int nx = ob.x + (ob.width - t->frame_w) / 2;
		int ny = ob.y + (ob.height - t->frame_h) / 2;
		t->anim_x = t->scene_tree->node.x;
		t->anim_y = t->scene_tree->node.y;
		t->vel_x = 0.0;
		t->vel_y = 0.0;
		t->target_x = nx;
		t->target_y = ny;
		t->pos_anim_spec = server->cfg.anims.window_movement;
		t->animating_pos = true;
		t->pre_tile_geo.x = nx;
		t->pre_tile_geo.y = ny;
		t->has_pre_tile_geo = true;
		start_anim_loop(server);
	}
}

static bool execute_wm_action(struct wm_server *server, enum bind_action action, const char *arg) {
	switch (action) {
	case ACT_SPAWN:
		if (arg && arg[0]) spawn_command_async(server, arg);
		return true;
	case ACT_EXIT:
		wl_display_terminate(server->wl_display);
		return true;
	case ACT_CLOSE: {
		struct wm_toplevel *t = focused_wm_toplevel(server);
		if (t) close_toplevel_animated(t);
		return true;
	}
	case ACT_MAXIMIZE: {
		struct wm_toplevel *t = focused_wm_toplevel(server);
		if (t) toggle_maximize_toplevel(t);
		return true;
	}
	case ACT_MINIMIZE: {
		struct wm_toplevel *t = focused_wm_toplevel(server);
		if (t) minimize_toplevel(t);
		return true;
	}
	case ACT_TOGGLE_TILING:
		toggle_tiling_mode(server);
		return true;
	case ACT_TOGGLE_LAUNCHER:
		toggle_launcher(server);
		return true;
	case ACT_TOGGLE_OVERVIEW:
		toggle_overview(server);
		return true;
	case ACT_SCREENSHOT:
		start_screenshot_mode(server);
		return true;
	case ACT_WS_UP: {
		struct wm_output *o = current_cursor_output(server);
		if (o) switch_workspace(server, o, o->active_ws - 1);
		return true;
	}
	case ACT_WS_DOWN: {
		struct wm_output *o = current_cursor_output(server);
		if (o) switch_workspace(server, o, o->active_ws + 1);
		return true;
	}
	case ACT_MOVE_WS_UP:
		move_focused_to_workspace(server, -1);
		return true;
	case ACT_MOVE_WS_DOWN:
		move_focused_to_workspace(server, 1);
		return true;
	case ACT_FOCUS_COL_LEFT:
		focus_tile_direction(server, -1);
		return true;
	case ACT_FOCUS_COL_RIGHT:
		focus_tile_direction(server, 1);
		return true;
	case ACT_MOVE_COL_LEFT:
		move_tile_direction(server, -1);
		return true;
	case ACT_MOVE_COL_RIGHT:
		move_tile_direction(server, 1);
		return true;
	case ACT_COL_WIDTH_DEC:
		adjust_tile_width(server, -10);
		return true;
	case ACT_COL_WIDTH_INC:
		adjust_tile_width(server, 10);
		return true;
	case ACT_COL_WIDTH_FULL:
		toggle_col_width_full(server);
		return true;
	case ACT_CENTER_WINDOW:
		center_focused_window(server);
		return true;
	case ACT_FOCUS_MONITOR_LEFT:
		focus_monitor_direction(server, -1);
		return true;
	case ACT_FOCUS_MONITOR_RIGHT:
		focus_monitor_direction(server, 1);
		return true;
	case ACT_MOVE_MONITOR_LEFT:
		move_focused_to_monitor(server, -1);
		return true;
	case ACT_MOVE_MONITOR_RIGHT:
		move_focused_to_monitor(server, 1);
		return true;
	case ACT_NEXT_WINDOW:
		if (!wl_list_empty(&server->toplevels)) {
			int total = wl_list_length(&server->toplevels);
			if (!server->switcher_active) server->switcher_index = (total > 1) ? 1 : 0;
			else server->switcher_index = (server->switcher_index + 1) % total;
			show_switcher(server);
		}
		return true;
	case ACT_RELOAD:
		reload_runtime_config(server);
		return true;
	default:
		return false;
	}
}

static bool parse_ipc_command(const char *raw, enum bind_action *out_act, char *out_arg, size_t arg_sz) {
	char buf[512];
	snprintf(buf, sizeof(buf), "%s", raw);
	char *s = trim_str(buf);
	out_arg[0] = '\0';
	if (strncasecmp(s, "spawn:", 6) == 0) {
		*out_act = ACT_SPAWN;
		snprintf(out_arg, arg_sz, "%s", trim_str(s + 6));
		return true;
	}
	if (strncasecmp(s, "spawn ", 6) == 0) {
		*out_act = ACT_SPAWN;
		snprintf(out_arg, arg_sz, "%s", trim_str(s + 6));
		return true;
	}
	if (strcasecmp(s, "close") == 0 || strcasecmp(s, "close window") == 0) { *out_act = ACT_CLOSE; return true; }
	if (strcasecmp(s, "maximize") == 0) { *out_act = ACT_MAXIMIZE; return true; }
	if (strcasecmp(s, "minimize") == 0) { *out_act = ACT_MINIMIZE; return true; }
	if (strcasecmp(s, "next_window") == 0 || strcasecmp(s, "next window") == 0) { *out_act = ACT_NEXT_WINDOW; return true; }
	if (strcasecmp(s, "toggle_tiling") == 0 || strcasecmp(s, "toggle tiling") == 0) { *out_act = ACT_TOGGLE_TILING; return true; }
	if (strcasecmp(s, "toggle_overview") == 0 || strcasecmp(s, "toggle overview") == 0) { *out_act = ACT_TOGGLE_OVERVIEW; return true; }
	if (strcasecmp(s, "toggle_launcher") == 0 || strcasecmp(s, "toggle launcher") == 0) { *out_act = ACT_TOGGLE_LAUNCHER; return true; }
	if (strcasecmp(s, "screenshot") == 0) { *out_act = ACT_SCREENSHOT; return true; }
	if (strcasecmp(s, "reload") == 0) { *out_act = ACT_RELOAD; return true; }
	if (strcasecmp(s, "exit") == 0 || strcasecmp(s, "quit") == 0) { *out_act = ACT_EXIT; return true; }
	if (strcasecmp(s, "center") == 0 || strcasecmp(s, "center_window") == 0 || strcasecmp(s, "center window") == 0) { *out_act = ACT_CENTER_WINDOW; return true; }
	if (strcasecmp(s, "col_width_full") == 0 || strcasecmp(s, "col width full") == 0 || strcasecmp(s, "full width") == 0) { *out_act = ACT_COL_WIDTH_FULL; return true; }
	if (strcasecmp(s, "col_width_dec") == 0 || strcasecmp(s, "col width dec") == 0) { *out_act = ACT_COL_WIDTH_DEC; return true; }
	if (strcasecmp(s, "col_width_inc") == 0 || strcasecmp(s, "col width inc") == 0) { *out_act = ACT_COL_WIDTH_INC; return true; }
	if (strcasecmp(s, "focus_column_left") == 0 || strcasecmp(s, "focus window left") == 0 || strcasecmp(s, "focus column left") == 0) { *out_act = ACT_FOCUS_COL_LEFT; return true; }
	if (strcasecmp(s, "focus_column_right") == 0 || strcasecmp(s, "focus window right") == 0 || strcasecmp(s, "focus column right") == 0) { *out_act = ACT_FOCUS_COL_RIGHT; return true; }
	if (strcasecmp(s, "move_column_left") == 0 || strcasecmp(s, "move window left") == 0 || strcasecmp(s, "move column left") == 0) { *out_act = ACT_MOVE_COL_LEFT; return true; }
	if (strcasecmp(s, "move_column_right") == 0 || strcasecmp(s, "move window right") == 0 || strcasecmp(s, "move column right") == 0) { *out_act = ACT_MOVE_COL_RIGHT; return true; }
	if (strcasecmp(s, "focus_workspace_up") == 0 || strcasecmp(s, "focus workspace up") == 0) { *out_act = ACT_WS_UP; return true; }
	if (strcasecmp(s, "focus_workspace_down") == 0 || strcasecmp(s, "focus workspace down") == 0) { *out_act = ACT_WS_DOWN; return true; }
	if (strcasecmp(s, "move_window_workspace_up") == 0 || strcasecmp(s, "move workspace up") == 0 || strcasecmp(s, "move window workspace up") == 0) { *out_act = ACT_MOVE_WS_UP; return true; }
	if (strcasecmp(s, "move_window_workspace_down") == 0 || strcasecmp(s, "move workspace down") == 0 || strcasecmp(s, "move window workspace down") == 0) { *out_act = ACT_MOVE_WS_DOWN; return true; }
	if (strcasecmp(s, "focus_monitor_left") == 0 || strcasecmp(s, "focus monitor left") == 0) { *out_act = ACT_FOCUS_MONITOR_LEFT; return true; }
	if (strcasecmp(s, "focus_monitor_right") == 0 || strcasecmp(s, "focus monitor right") == 0) { *out_act = ACT_FOCUS_MONITOR_RIGHT; return true; }
	if (strcasecmp(s, "move_monitor_left") == 0 || strcasecmp(s, "move monitor left") == 0 || strcasecmp(s, "move window monitor left") == 0) { *out_act = ACT_MOVE_MONITOR_LEFT; return true; }
	if (strcasecmp(s, "move_monitor_right") == 0 || strcasecmp(s, "move monitor right") == 0 || strcasecmp(s, "move window monitor right") == 0) { *out_act = ACT_MOVE_MONITOR_RIGHT; return true; }
	return false;
}

static int handle_ipc_accept(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct wm_server *server = data;
	int cfd = accept(fd, NULL, NULL);
	if (cfd < 0) return 0;
	char buf[512];
	ssize_t n = read(cfd, buf, sizeof(buf) - 1);
	if (n > 0) {
		buf[n] = '\0';
		enum bind_action act = ACT_NONE;
		char arg[256];
		if (parse_ipc_command(buf, &act, arg, sizeof(arg)) && execute_wm_action(server, act, arg)) {
			ssize_t w = write(cfd, "ok\n", 3);
			(void)w;
		} else {
			ssize_t w = write(cfd, "unknown command\n", 16);
			(void)w;
		}
	}
	close(cfd);
	return 0;
}

static void get_ipc_socket_path(char *out, size_t sz) {
	const char *rt = getenv("XDG_RUNTIME_DIR");
	if (rt && rt[0]) snprintf(out, sz, "%s/win-ipc.sock", rt);
	else snprintf(out, sz, "/tmp/win-ipc.sock");
}

static void init_ipc_server(struct wm_server *server) {
	get_ipc_socket_path(server->ipc_path, sizeof(server->ipc_path));
	unlink(server->ipc_path);
	server->ipc_fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (server->ipc_fd < 0) return;
	fcntl(server->ipc_fd, F_SETFL, O_NONBLOCK);
	fcntl(server->ipc_fd, F_SETFD, FD_CLOEXEC);
	struct sockaddr_un addr;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", server->ipc_path);
	if (bind(server->ipc_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 ||
	    listen(server->ipc_fd, 8) < 0) {
		close(server->ipc_fd);
		server->ipc_fd = -1;
		return;
	}
	server->ipc_source = wl_event_loop_add_fd(
		wl_display_get_event_loop(server->wl_display),
		server->ipc_fd,
		WL_EVENT_READABLE,
		handle_ipc_accept,
		server
	);
}

static bool handle_keybinding(
	struct wm_server *server,
	uint32_t modifiers,
	xkb_keysym_t sym
) {
	uint32_t relevant = modifiers & (WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO | WLR_MODIFIER_CTRL | WLR_MODIFIER_SHIFT);
	xkb_keysym_t lower = xkb_keysym_to_lower(sym);

	for (int i = 0; i < server->cfg.bind_count; i++) {
		struct wm_bind *b = &server->cfg.binds[i];
		uint32_t expected = b->mods | (b->uses_mod ? server->mod_mask : 0);
		if (relevant != expected) continue;
		if (b->sym != sym && b->sym != lower) continue;
		return execute_wm_action(server, b->action, b->arg);
	}
	return false;
}

static void keyboard_handle_modifiers(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_keyboard *keyboard = wl_container_of(listener, keyboard, modifiers);
	struct wm_server *server = keyboard->server;

	uint32_t mods = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
	if (server->switcher_active && !(mods & server->mod_mask)) {
		int idx = 0;
		struct wm_toplevel *t, *target = NULL;
		wl_list_for_each(t, &server->toplevels, link) {
			if (idx == server->switcher_index) { target = t; break; }
			idx++;
		}
		hide_switcher(server);
		if (target) {
			struct wm_output *out = output_for_toplevel(target);
			if (out && target->workspace != out->active_ws) {
				switch_workspace(server, out, target->workspace);
			}
			focus_toplevel(target);
		}
	}

	wlr_seat_set_keyboard(server->seat, keyboard->wlr_keyboard);
	wlr_seat_keyboard_notify_modifiers(server->seat, &keyboard->wlr_keyboard->modifiers);
}

static bool process_launcher_key(struct wm_server *server, struct wm_keyboard *keyboard, uint32_t keycode) {
	const xkb_keysym_t *syms;
	int nsyms = xkb_state_key_get_syms(keyboard->wlr_keyboard->xkb_state, keycode, &syms);
	uint32_t mods = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
	for (int i = 0; i < nsyms; i++) {
		xkb_keysym_t s = syms[i];
		if ((mods & WLR_MODIFIER_CTRL) && (s == XKB_KEY_BackSpace || s == XKB_KEY_w || s == XKB_KEY_W || keycode == KEY_W + 8)) {
			size_t qlen = strlen(server->launcher_query);
			while (qlen > 0 && isspace((unsigned char)server->launcher_query[qlen - 1])) qlen--;
			while (qlen > 0 && !isspace((unsigned char)server->launcher_query[qlen - 1])) qlen--;
			server->launcher_query[qlen] = '\0';
			server->launcher_sel = 0;
			update_launcher_ui(server);
			return true;
		}
		if (s == XKB_KEY_Escape) {
			hide_launcher(server);
			return false;
		} else if (s == XKB_KEY_Up || s == XKB_KEY_ISO_Left_Tab) {
			if (server->launcher_sel > 0) server->launcher_sel--;
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_Down || s == XKB_KEY_Tab) {
			server->launcher_sel++;
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_BackSpace) {
			size_t qlen = strlen(server->launcher_query);
			if (qlen > 0) server->launcher_query[qlen - 1] = '\0';
			server->launcher_sel = 0;
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_Return) {
			int matches[MAX_LAUNCHER_APPS];
			int count = filter_launcher_apps(server, matches, MAX_LAUNCHER_APPS);
			if (count > 0 && server->launcher_sel < count) {
				spawn_command_async(server, server->apps[matches[server->launcher_sel]].exec);
			}
			hide_launcher(server);
			return false;
		}
	}
	char utf8[16];
	int n = xkb_state_key_get_utf8(keyboard->wlr_keyboard->xkb_state, keycode, utf8, sizeof(utf8));
	if (n > 0 && (unsigned char)utf8[0] >= 0x20) {
		size_t qlen = strlen(server->launcher_query);
		if (qlen + (size_t)n < sizeof(server->launcher_query)) {
			strcat(server->launcher_query, utf8);
			server->launcher_sel = 0;
			update_launcher_ui(server);
			return true;
		}
	}
	return false;
}

static int ln_repeat_timer_cb(void *data) {
	struct wm_server *server = data;
	if (!server->launcher_active || !server->ln_repeat_kb) return 0;
	if (process_launcher_key(server, server->ln_repeat_kb, server->ln_repeat_keycode)) {
		int interval = (server->cfg.repeat_rate > 0) ? (1000 / server->cfg.repeat_rate) : 40;
		if (interval < 5) interval = 5;
		wl_event_source_timer_update(server->ln_repeat_timer, interval);
	}
	return 0;
}

static void keyboard_handle_key(struct wl_listener *listener, void *data) {
	struct wm_keyboard *keyboard = wl_container_of(listener, keyboard, key);
	struct wm_server *server = keyboard->server;
	struct wlr_keyboard_key_event *event = data;
	struct wlr_seat *seat = server->seat;

	uint32_t keycode = event->keycode + 8;
	const xkb_keysym_t *syms;
	int nsyms = xkb_state_key_get_syms(keyboard->wlr_keyboard->xkb_state, keycode, &syms);

	bool handled = false;
	uint32_t modifiers = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);

	if (event->state == WL_KEYBOARD_KEY_STATE_RELEASED) {
		if (server->ln_repeat_kb == keyboard && server->ln_repeat_keycode == keycode) {
			server->ln_repeat_kb = NULL;
			if (server->ln_repeat_timer) wl_event_source_timer_update(server->ln_repeat_timer, 0);
		}
	}

	if (server->screenshot_mode && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		uint32_t mods = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
		if (sym == XKB_KEY_Escape) {
			hide_screenshot_ui(server);
			return;
		}
		if (sym == XKB_KEY_space) {
			execute_screenshot(server, false);
			return;
		}
		if ((mods & WLR_MODIFIER_CTRL) && (event->keycode == KEY_C || sym == XKB_KEY_c || sym == XKB_KEY_C)) {
			execute_screenshot(server, true);
			return;
		}
		return;
	}
	if (server->launcher_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		if (process_launcher_key(server, keyboard, keycode) && server->ln_repeat_timer) {
			server->ln_repeat_kb = keyboard;
			server->ln_repeat_keycode = keycode;
			wl_event_source_timer_update(server->ln_repeat_timer, server->cfg.repeat_delay);
		}
		return;
	}

	if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		for (int i = 0; i < nsyms; i++) {
			handled = handle_keybinding(server, modifiers, syms[i]);
			if (handled) break;
		}
	}

	if (!handled) {
		wlr_seat_set_keyboard(seat, keyboard->wlr_keyboard);
		wlr_seat_keyboard_notify_key(seat, event->time_msec, event->keycode, event->state);
	}
}

static void keyboard_handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_keyboard *keyboard = wl_container_of(listener, keyboard, destroy);
	if (keyboard->server->ln_repeat_kb == keyboard) {
		keyboard->server->ln_repeat_kb = NULL;
		if (keyboard->server->ln_repeat_timer) wl_event_source_timer_update(keyboard->server->ln_repeat_timer, 0);
	}
	wl_list_remove(&keyboard->modifiers.link);
	wl_list_remove(&keyboard->key.link);
	wl_list_remove(&keyboard->destroy.link);
	wl_list_remove(&keyboard->link);
	free(keyboard);
}

static void server_new_keyboard(
	struct wm_server *server,
	struct wlr_input_device *device
) {
	struct wlr_keyboard *wlr_keyboard = wlr_keyboard_from_input_device(device);
	struct wm_keyboard *keyboard = calloc(1, sizeof(*keyboard));
	keyboard->server = server;
	keyboard->wlr_keyboard = wlr_keyboard;

	struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_keymap *keymap =
		xkb_keymap_new_from_names(context, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
	wlr_keyboard_set_keymap(wlr_keyboard, keymap);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
	wlr_keyboard_set_repeat_info(wlr_keyboard, server->cfg.repeat_rate, server->cfg.repeat_delay);

	keyboard->modifiers.notify = keyboard_handle_modifiers;
	wl_signal_add(&wlr_keyboard->events.modifiers, &keyboard->modifiers);
	keyboard->key.notify = keyboard_handle_key;
	wl_signal_add(&wlr_keyboard->events.key, &keyboard->key);
	keyboard->destroy.notify = keyboard_handle_destroy;
	wl_signal_add(&device->events.destroy, &keyboard->destroy);

	wlr_seat_set_keyboard(server->seat, keyboard->wlr_keyboard);
	wl_list_insert(&server->keyboards, &keyboard->link);
}

static void server_new_pointer(
	struct wm_server *server,
	struct wlr_input_device *device
) {
	wlr_cursor_attach_input_device(server->cursor, device);
}

static void server_new_input(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, new_input);
	struct wlr_input_device *device = data;

	switch (device->type) {
	case WLR_INPUT_DEVICE_KEYBOARD: server_new_keyboard(server, device); break;
	case WLR_INPUT_DEVICE_POINTER: server_new_pointer(server, device); break;
	default: break;
	}

	uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
	if (!wl_list_empty(&server->keyboards)) caps |= WL_SEAT_CAPABILITY_KEYBOARD;
	wlr_seat_set_capabilities(server->seat, caps);
}

static void seat_request_cursor(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, request_cursor);
	struct wlr_seat_pointer_request_set_cursor_event *event = data;
	struct wlr_seat_client *focused_client = server->seat->pointer_state.focused_client;

	if (focused_client == event->seat_client && server->cursor_mode == CURSOR_PASSTHROUGH) {
		wlr_cursor_set_surface(server->cursor, event->surface, event->hotspot_x, event->hotspot_y);
	}
}

static void seat_request_set_selection(
	struct wl_listener *listener,
	void *data
) {
	struct wm_server *server = wl_container_of(listener, server, request_set_selection);
	struct wlr_seat_request_set_selection_event *event = data;
	wlr_seat_set_selection(server->seat, event->source, event->serial);
}

static void output_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_output *output = wl_container_of(listener, output, frame);
	struct wm_server *server = output->server;
	struct wlr_scene_output *scene_output =
		wlr_scene_get_scene_output(server->scene, output->wlr_output);

	if (server->overview_mode && server->ov_scale > 0.05) {
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (!t->minimized && (!server->ov_output || output_for_toplevel(t) == server->ov_output)) {
				apply_overview_scale(t, server->ov_scale);
			}
		}
	}

	if (output->warmth_rect && output->warmth_rect->node.enabled) {
		wlr_scene_node_raise_to_top(&output->warmth_rect->node);
	}

	wlr_scene_output_commit(scene_output, NULL);

	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_scene_output_send_frame_done(scene_output, &now);
}


static void apply_output_warmth(struct wm_server *server, struct wm_output *out) {
	int ct = server->cfg.color_temp > 0 ? server->cfg.color_temp : 6500;
	if (ct >= 6500) {
		if (out->warmth_rect) {
			wlr_scene_node_set_enabled(&out->warmth_rect->node, false);
		}
		return;
	}
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;
	float strength = (float)(6500 - ct) / 4500.0f;
	if (strength < 0.0f) strength = 0.0f;
	if (strength > 1.0f) strength = 1.0f;
	float col[4] = {1.0f, 0.58f, 0.16f, strength * 0.22f};
	float premul[4] = {col[0] * col[3], col[1] * col[3], col[2] * col[3], col[3]};
	if (!out->warmth_rect) {
		out->warmth_rect = wlr_scene_rect_create(&server->scene->tree, ob.width, ob.height, premul);
	} else {
		wlr_scene_rect_set_size(out->warmth_rect, ob.width, ob.height);
		wlr_scene_rect_set_color(out->warmth_rect, premul);
	}
	wlr_scene_node_set_position(&out->warmth_rect->node, ob.x, ob.y);
	wlr_scene_node_set_enabled(&out->warmth_rect->node, true);
	wlr_scene_node_raise_to_top(&out->warmth_rect->node);
}

static void update_output_manager_config(struct wm_server *server) {
	if (!server->output_mgr) return;
	struct wlr_output_configuration_v1 *config = wlr_output_configuration_v1_create();
	if (!config) return;
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		struct wlr_output_configuration_head_v1 *head =
			wlr_output_configuration_head_v1_create(config, out->wlr_output);
		if (!head) continue;
		struct wlr_box ob;
		wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
		head->state.enabled = out->wlr_output->enabled;
		head->state.x = ob.x;
		head->state.y = ob.y;
		head->state.scale = out->wlr_output->scale;
		head->state.transform = out->wlr_output->transform;
		head->state.mode = out->wlr_output->current_mode;
	}
	wlr_output_manager_v1_set_configuration(server->output_mgr, config);
}

static void handle_output_mgr_apply_or_test(struct wm_server *server, struct wlr_output_configuration_v1 *config, bool test_only) {
	bool ok = true;
	struct wlr_output_configuration_head_v1 *head;
	wl_list_for_each(head, &config->heads, link) {
		struct wlr_output *wo = head->state.output;
		struct wlr_output_state st;
		wlr_output_state_init(&st);
		wlr_output_state_set_enabled(&st, head->state.enabled);
		if (head->state.enabled) {
			if (head->state.mode) {
				wlr_output_state_set_mode(&st, head->state.mode);
			} else if (head->state.custom_mode.width > 0 && head->state.custom_mode.height > 0) {
				wlr_output_state_set_custom_mode(&st, head->state.custom_mode.width, head->state.custom_mode.height, head->state.custom_mode.refresh);
			}
			wlr_output_state_set_scale(&st, head->state.scale);
			wlr_output_state_set_transform(&st, head->state.transform);
		}
		if (test_only) {
			if (!wlr_output_test_state(wo, &st)) ok = false;
		} else {
			if (!wlr_output_commit_state(wo, &st)) {
				ok = false;
			} else if (head->state.enabled) {
				wlr_output_layout_add(server->output_layout, wo, head->state.x, head->state.y);
			}
		}
		wlr_output_state_finish(&st);
	}
	if (ok) wlr_output_configuration_v1_send_succeeded(config);
	else wlr_output_configuration_v1_send_failed(config);
	wlr_output_configuration_v1_destroy(config);

	if (!test_only) {
		struct wm_output *out;
		wl_list_for_each(out, &server->outputs, link) {
			apply_output_wallpaper(out);
			update_output_bar(server, out);
			apply_output_warmth(server, out);
		}
		if (server->tiling_mode) layout_tiling(server, focused_wm_toplevel(server));
		update_output_manager_config(server);
	}
}

static void output_mgr_apply_cb(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, output_mgr_apply);
	handle_output_mgr_apply_or_test(server, data, false);
}

static void output_mgr_test_cb(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, output_mgr_test);
	handle_output_mgr_apply_or_test(server, data, true);
}

static void output_request_state(struct wl_listener *listener, void *data) {
	struct wm_output *output = wl_container_of(listener, output, request_state);
	const struct wlr_output_event_request_state *event = data;
	wlr_output_commit_state(output->wlr_output, event->state);
	apply_output_wallpaper(output);
	update_output_bar(output->server, output);
	apply_output_warmth(output->server, output);
	update_output_manager_config(output->server);
	if (output->server->tiling_mode) {
		layout_tiling(output->server, focused_wm_toplevel(output->server));
	}
}

static void output_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_output *output = wl_container_of(listener, output, destroy);
	struct wm_server *server = output->server;
	wl_list_remove(&output->frame.link);
	wl_list_remove(&output->request_state.link);
	wl_list_remove(&output->destroy.link);
	if (output->warmth_rect) wlr_scene_node_destroy(&output->warmth_rect->node);
	if (output->bar_node) wlr_scene_node_destroy(&output->bar_node->node);
	if (output->ws_canvas_tree) wlr_scene_node_destroy(&output->ws_canvas_tree->node);
	if (output->wp_buf) wlr_buffer_drop(output->wp_buf);
	wl_list_remove(&output->link);
	if (server->ov_output == output) server->ov_output = NULL;
	struct wm_output *fallback = !wl_list_empty(&server->outputs) ? wl_container_of(server->outputs.next, fallback, link) : NULL;
	struct wm_toplevel *tl;
	wl_list_for_each(tl, &server->toplevels, link) {
		if (tl->output == output) tl->output = fallback;
	}
	free(output);
	update_output_manager_config(server);
	if (server->tiling_mode) layout_tiling(server, focused_wm_toplevel(server));
	dump_windows_state(server);
}

static void server_new_output(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, new_output);
	struct wlr_output *wlr_output = data;

	wlr_output_init_render(wlr_output, server->allocator, server->renderer);

	int target_w = server->cfg.output_w;
	int target_h = server->cfg.output_h;
	int target_hz = server->cfg.output_refresh_mhz;
	float scale = server->cfg.output_scale;
	enum wl_output_transform tr = server->cfg.output_transform;

	for (int i = 0; i < server->cfg.output_cfg_count; i++) {
		if (strcmp(server->cfg.output_cfgs[i].name, wlr_output->name) == 0) {
			target_w = server->cfg.output_cfgs[i].w;
			target_h = server->cfg.output_cfgs[i].h;
			target_hz = server->cfg.output_cfgs[i].refresh_mhz;
			scale = server->cfg.output_cfgs[i].scale;
			tr = server->cfg.output_cfgs[i].transform;
			break;
		}
	}

	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	wlr_output_state_set_scale(&state, scale);
	wlr_output_state_set_transform(&state, tr);

	if (target_w > 0 && target_h > 0) {
		wlr_output_state_set_custom_mode(&state, target_w, target_h, target_hz);
	} else {
		struct wlr_output_mode *mode = wlr_output_preferred_mode(wlr_output);
		if (mode != NULL) wlr_output_state_set_mode(&state, mode);
	}
	wlr_output_commit_state(wlr_output, &state);
	wlr_output_state_finish(&state);

	struct wm_output *output = calloc(1, sizeof(*output));
	output->wlr_output = wlr_output;
	output->server = server;
	output->bar_enabled = server->cfg.output_bar;
	for (int i = 0; i < server->cfg.output_cfg_count; i++) {
		if (strcmp(server->cfg.output_cfgs[i].name, wlr_output->name) == 0 && server->cfg.output_cfgs[i].bar) {
			output->bar_enabled = true;
			break;
		}
	}

	output->frame.notify = output_frame;
	wl_signal_add(&wlr_output->events.frame, &output->frame);
	output->request_state.notify = output_request_state;
	wl_signal_add(&wlr_output->events.request_state, &output->request_state);
	output->destroy.notify = output_destroy;
	wl_signal_add(&wlr_output->events.destroy, &output->destroy);

	wl_list_insert(&server->outputs, &output->link);

	struct wlr_output_layout_output *l_output =
		wlr_output_layout_add_auto(server->output_layout, wlr_output);
	struct wlr_scene_output *scene_output =
		wlr_scene_output_create(server->scene, wlr_output);
	wlr_scene_output_layout_add_output(server->scene_layout, l_output, scene_output);

	ensure_output_in_config(wlr_output->name);
	apply_output_wallpaper(output);
	update_output_bar(server, output);
	apply_output_warmth(server, output);
	update_output_manager_config(server);

	if (server->tiling_mode) layout_tiling(server, focused_wm_toplevel(server));
}

static void xdg_toplevel_map(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, map);
	struct wm_server *server = toplevel->server;

	wl_list_remove(&toplevel->link);
	wl_list_insert(&server->toplevels, &toplevel->link);
	wl_list_remove(&toplevel->tile_link);
	wl_list_insert(server->tile_order.prev, &toplevel->tile_link);

	struct wlr_output *cur_out = wlr_output_layout_output_at(
		server->output_layout,
		server->cursor->x,
		server->cursor->y
	);
	struct wlr_box out_box;
	wlr_output_layout_get_box(server->output_layout, cur_out, &out_box);
	struct wm_output *o;
	wl_list_for_each(o, &server->outputs, link) {
		if (o->wlr_output == cur_out) { toplevel->output = o; toplevel->workspace = o->active_ws; break; }
	}

	toplevel->rule_opacity = -1.0f;
	apply_window_rules(toplevel);
	struct wlr_box init_geo = toplevel->xdg_toplevel->base->geometry;
	int init_w = init_geo.width > 0 ? init_geo.width : 640;
	int init_h = init_geo.height > 0 ? init_geo.height : 400;
	if (!server->tiling_mode && !toplevel->maximized && !toplevel->xdg_toplevel->current.fullscreen) {
		int target_w = (int)llround(init_w * 1.5);
		int target_h = (int)llround(init_h * 1.5);
		int max_w = out_box.width - 24;
		int max_h = out_box.height - 24;
		if (max_w > 120 && target_w > max_w) target_w = max_w;
		if (max_h > 120 && target_h > max_h) target_h = max_h;
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, target_w, target_h);
		init_w = target_w;
		init_h = target_h;
	}
	int start_x = (int)llround(server->cursor->x) - init_w / 2;
	int start_y = (int)llround(server->cursor->y) - init_h / 2;
	if (start_x + init_w > out_box.x + out_box.width - 12) start_x = out_box.x + out_box.width - init_w - 12;
	if (start_y + init_h > out_box.y + out_box.height - 12) start_y = out_box.y + out_box.height - init_h - 12;
	if (start_x < out_box.x + 12) start_x = out_box.x + 12;
	if (start_y < out_box.y + 12) start_y = out_box.y + 12;
	toplevel->pre_tile_geo.x = start_x;
	toplevel->pre_tile_geo.y = start_y;
	toplevel->pre_tile_geo.width = init_w;
	toplevel->pre_tile_geo.height = init_h;
	toplevel->has_pre_tile_geo = true;
	wlr_scene_node_set_position(&toplevel->scene_tree->node, start_x, start_y - 14);
	toplevel->anim_x = start_x;
	toplevel->anim_y = start_y - 14;
	toplevel->target_x = start_x;
	toplevel->target_y = start_y;
	toplevel->pos_anim_spec = server->cfg.anims.window_open;
	toplevel->animating_pos = true;
	toplevel->anim_alpha = 0.0;
	toplevel->target_alpha = 1.0;
	toplevel->vel_alpha = 0.0;
	toplevel->animating_alpha = true;

	if (server->overview_mode) {
		if (server->tiling_mode) {
			int count = 0;
			struct wm_toplevel *it;
			wl_list_for_each(it, &server->tile_order, tile_link) {
				if (!it->minimized && !it->force_floating && it->workspace == toplevel->workspace) count++;
			}
			(void)count;
			int cw_t = (int)llround((out_box.width - 2 * TILING_GAP) * 0.6) - 2 * TILING_ACTIVE_BORDER_PX;
			int ch_t = out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			if (cw_t < 120) cw_t = 120;
			if (ch_t < 120) ch_t = 120;
			wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, cw_t, ch_t);
			wl_display_flush_clients(server->wl_display);
		}
		toplevel->animating_pos = false;
		layout_overview(server);
		toplevel->anim_x = toplevel->target_x;
		toplevel->anim_y = toplevel->target_y - 14;
		wlr_scene_node_set_position(&toplevel->scene_tree->node, (int)toplevel->anim_x, (int)toplevel->anim_y);
		toplevel->animating_pos = true;
	} else {
		if (server->tiling_mode && !toplevel->force_floating && out_box.width > 0 && out_box.height > 0) {
			int cw_t = (int)llround((out_box.width - 2 * TILING_GAP) * 0.6) - 2 * TILING_ACTIVE_BORDER_PX;
			int ch_t = out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			if (cw_t < 120) cw_t = 120;
			if (ch_t < 120) ch_t = 120;
			wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, cw_t, ch_t);
		}
		update_toplevel_decorations(toplevel);
	}
	apply_toplevel_opacity(toplevel);
	focus_toplevel(toplevel);
	start_anim_loop(server);
	dump_windows_state(server);
}

static void xdg_toplevel_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, unmap);
	struct wm_server *server = toplevel->server;

	if (toplevel == server->grabbed_toplevel) reset_cursor_mode(server);

	wl_list_remove(&toplevel->link);
	wl_list_init(&toplevel->link);
	wl_list_remove(&toplevel->tile_link);
	wl_list_init(&toplevel->tile_link);

	if (server->seat->keyboard_state.focused_surface ==
	    toplevel->xdg_toplevel->base->surface) {
		wlr_seat_keyboard_notify_clear_focus(server->seat);
		struct wm_toplevel *next;
		wl_list_for_each(next, &server->toplevels, link) {
			if (!next->minimized) {
				focus_toplevel(next);
				break;
			}
		}
	}
	if (server->tiling_mode) layout_tiling(server, focused_wm_toplevel(server));
}

static void xdg_toplevel_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, commit);
	struct wm_server *server = toplevel->server;

	if (toplevel->xdg_toplevel->base->initial_commit) {
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, 0, 0);
		return;
	}
	if (server->overview_mode) {
		double sc = (server->ov_scale > 0.05) ? server->ov_scale : 0.44;
		struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
		int prev_fw = toplevel->frame_w;
		int prev_fh = toplevel->frame_h;
		int sw = (int)llround((geo.width > 0 ? geo.width : 640) * sc);
		int sh = (int)llround((geo.height > 0 ? geo.height : 400) * sc);
		toplevel->frame_w = sw;
		toplevel->frame_h = sh;
		int child_x = 0, child_y = 0;
		if (!wl_list_empty(&toplevel->content_tree->children)) {
			struct wlr_scene_node *ch = wl_container_of(toplevel->content_tree->children.next, ch, link);
			child_x = ch->x;
			child_y = ch->y;
		}
		wlr_scene_node_set_position(&toplevel->content_tree->node, -child_x - (int)llround(geo.x * sc), -child_y - (int)llround(geo.y * sc));
		wlr_scene_rect_set_size(toplevel->border_top, sw > 0 ? sw : 1, 1);
		wlr_scene_node_set_position(&toplevel->border_bottom->node, 0, sh > 1 ? sh - 1 : 0);
		wlr_scene_rect_set_size(toplevel->border_bottom, sw > 0 ? sw : 1, 1);
		wlr_scene_rect_set_size(toplevel->border_left, 1, sh > 0 ? sh : 1);
		wlr_scene_node_set_position(&toplevel->border_right->node, sw > 1 ? sw - 1 : 0, 0);
		wlr_scene_rect_set_size(toplevel->border_right, 1, sh > 0 ? sh : 1);
		if (toplevel == server->grabbed_toplevel && server->cursor_mode == CURSOR_RESIZE) {
			int new_x = toplevel->scene_tree->node.x;
			int new_y = toplevel->scene_tree->node.y;
			if (server->resize_edges & WLR_EDGE_LEFT) new_x = server->resize_anchor_right - sw;
			if (server->resize_edges & WLR_EDGE_TOP) new_y = server->resize_anchor_bottom - sh;
			wlr_scene_node_set_position(&toplevel->scene_tree->node, new_x, new_y);
		}
		bool size_changed = (abs(prev_fw - sw) > 2 || abs(prev_fh - sh) > 2);
		apply_overview_scale(toplevel, sc);
		apply_toplevel_opacity(toplevel);
		if (size_changed) layout_overview(server);
		return;
	}

	if (toplevel == server->grabbed_toplevel &&
	    server->cursor_mode == CURSOR_RESIZE) {
		struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
		int bpx, tbh;
		effective_deco_insets(server, NULL, &bpx, &tbh);
		int new_x = toplevel->scene_tree->node.x;
		int new_y = toplevel->scene_tree->node.y;

		if (server->resize_edges & WLR_EDGE_LEFT) {
			new_x = server->resize_anchor_right - geo.width - bpx;
		}
		if (!server->tiling_mode && (server->resize_edges & WLR_EDGE_TOP)) {
			new_y = server->resize_anchor_bottom - geo.height - tbh;
		}
		wlr_scene_node_set_position(&toplevel->scene_tree->node, new_x, new_y);
	}

	struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
	int bpx, tbh;
	effective_deco_insets(server, NULL, &bpx, &tbh);
	int expected_fw = (geo.width > 0 ? geo.width : 640) + 2 * bpx;
	int expected_fh = (geo.height > 0 ? geo.height : 400) + tbh + bpx;
	if (toplevel->frame_w != expected_fw || toplevel->frame_h != expected_fh) {
		update_toplevel_decorations(toplevel);
		apply_toplevel_opacity(toplevel);
	} else if (toplevel->rule_opacity >= 0.05f ||
	           server->cfg.window_opacity < 0.999f ||
	           server->cfg.inactive_opacity < 0.999f) {
		apply_toplevel_content_opacity(toplevel);
	}
}

static void xdg_toplevel_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, destroy);
	struct wm_server *server = toplevel->server;

	if (toplevel == server->grabbed_toplevel) reset_cursor_mode(server);

	wl_list_remove(&toplevel->link);
	wl_list_remove(&toplevel->tile_link);
	wl_list_remove(&toplevel->map.link);
	wl_list_remove(&toplevel->unmap.link);
	wl_list_remove(&toplevel->commit.link);
	wl_list_remove(&toplevel->destroy.link);
	wl_list_remove(&toplevel->request_move.link);
	wl_list_remove(&toplevel->request_resize.link);
	wl_list_remove(&toplevel->request_maximize.link);
	wl_list_remove(&toplevel->request_fullscreen.link);

	if (toplevel->icon_buf) {
		wlr_buffer_drop(toplevel->icon_buf);
		toplevel->icon_buf = NULL;
	}
	if (toplevel->scene_tree != NULL) {
		toplevel->scene_tree->node.data = NULL;
		wlr_scene_node_destroy(&toplevel->scene_tree->node);
		toplevel->scene_tree = NULL;
	}

	free(toplevel);
}

static void xdg_toplevel_request_move(
	struct wl_listener *listener,
	void *data
) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, request_move);
	struct wlr_surface *focused = toplevel->server->seat->pointer_state.focused_surface;
	if (toplevel->xdg_toplevel->base->surface != focused) return;
	begin_interactive(toplevel, CURSOR_MOVE, 0);
}

static void xdg_toplevel_request_resize(
	struct wl_listener *listener,
	void *data
) {
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, request_resize);
	struct wlr_xdg_toplevel_resize_event *event = data;
	struct wlr_surface *focused = toplevel->server->seat->pointer_state.focused_surface;
	if (toplevel->xdg_toplevel->base->surface != focused) return;
	begin_interactive(toplevel, CURSOR_RESIZE, event->edges);
}

static void xdg_toplevel_request_maximize(
	struct wl_listener *listener,
	void *data
) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, request_maximize);
	toggle_maximize_toplevel(toplevel);
}

static void xdg_toplevel_request_fullscreen(
	struct wl_listener *listener,
	void *data
) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, request_fullscreen);
	toggle_maximize_toplevel(toplevel);
}

static void server_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *xdg_toplevel = data;

	struct wm_toplevel *toplevel = calloc(1, sizeof(*toplevel));
	wl_list_init(&toplevel->link);
	wl_list_init(&toplevel->tile_link);
	toplevel->server = server;
	toplevel->xdg_toplevel = xdg_toplevel;
	toplevel->anim_alpha = 1.0;

	toplevel->scene_tree = wlr_scene_tree_create(&server->scene->tree);
	toplevel->scene_tree->node.data = toplevel;

	toplevel->content_tree = wlr_scene_xdg_surface_create(
		toplevel->scene_tree,
		xdg_toplevel->base
	);
	xdg_toplevel->base->data = toplevel->content_tree;

	create_toplevel_decorations(toplevel);
	set_toplevel_deco_active(toplevel, true);

	toplevel->map.notify = xdg_toplevel_map;
	wl_signal_add(&xdg_toplevel->base->surface->events.map, &toplevel->map);
	toplevel->unmap.notify = xdg_toplevel_unmap;
	wl_signal_add(&xdg_toplevel->base->surface->events.unmap, &toplevel->unmap);
	toplevel->commit.notify = xdg_toplevel_commit;
	wl_signal_add(&xdg_toplevel->base->surface->events.commit, &toplevel->commit);
	toplevel->destroy.notify = xdg_toplevel_destroy;
	wl_signal_add(&xdg_toplevel->events.destroy, &toplevel->destroy);
	toplevel->request_move.notify = xdg_toplevel_request_move;
	wl_signal_add(&xdg_toplevel->events.request_move, &toplevel->request_move);
	toplevel->request_resize.notify = xdg_toplevel_request_resize;
	wl_signal_add(&xdg_toplevel->events.request_resize, &toplevel->request_resize);
	toplevel->request_maximize.notify = xdg_toplevel_request_maximize;
	wl_signal_add(&xdg_toplevel->events.request_maximize, &toplevel->request_maximize);
	toplevel->request_fullscreen.notify = xdg_toplevel_request_fullscreen;
	wl_signal_add(&xdg_toplevel->events.request_fullscreen, &toplevel->request_fullscreen);
}

static void xdg_decoration_request_mode(
	struct wl_listener *listener,
	void *data
) {
	(void)data;
	struct wm_decoration *d = wl_container_of(listener, d, request_mode);
	if (d->deco->toplevel->base->initialized) {
		wlr_xdg_toplevel_decoration_v1_set_mode(
			d->deco,
			WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE
		);
	}
}

static void xdg_decoration_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_decoration *d = wl_container_of(listener, d, destroy);
	wl_list_remove(&d->request_mode.link);
	wl_list_remove(&d->destroy.link);
	free(d);
}

static void server_new_xdg_decoration(
	struct wl_listener *listener,
	void *data
) {
	(void)listener;
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;
	struct wm_decoration *d = calloc(1, sizeof(*d));
	d->deco = deco;

	d->request_mode.notify = xdg_decoration_request_mode;
	wl_signal_add(&deco->events.request_mode, &d->request_mode);
	d->destroy.notify = xdg_decoration_destroy;
	wl_signal_add(&deco->events.destroy, &d->destroy);

	if (deco->toplevel->base->initialized) {
		wlr_xdg_toplevel_decoration_v1_set_mode(
			deco,
			WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE
		);
	}
}

static void xdg_popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_popup *popup = wl_container_of(listener, popup, commit);
	if (popup->xdg_popup->base->initial_commit) {
		wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
	}
}

static void xdg_popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_popup *popup = wl_container_of(listener, popup, destroy);
	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->destroy.link);
	free(popup);
}

static void server_new_xdg_popup(struct wl_listener *listener, void *data) {
	(void)listener;
	struct wlr_xdg_popup *xdg_popup = data;
	struct wlr_xdg_surface *parent =
		wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent);
	if (parent == NULL) return;

	struct wm_popup *popup = calloc(1, sizeof(*popup));
	popup->xdg_popup = xdg_popup;

	struct wlr_scene_tree *parent_tree = parent->data;
	xdg_popup->base->data =
		wlr_scene_xdg_surface_create(parent_tree, xdg_popup->base);

	popup->commit.notify = xdg_popup_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);
	popup->destroy.notify = xdg_popup_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}

int main(int argc, char *argv[]) {
	bool test_mode = false;
	if (argc == 2 && strcmp(argv[1], "windows") == 0) {
		const char *rt = getenv("XDG_RUNTIME_DIR");
		char path[512];
		if (rt && rt[0]) snprintf(path, sizeof(path), "%s/win-windows.txt", rt);
		else snprintf(path, sizeof(path), "/tmp/win-windows.txt");
		FILE *f = fopen(path, "r");
		if (!f) {
			printf("No running win session or no open windows.\n");
			return 0;
		}
		char line[1024];
		while (fgets(line, sizeof(line), f)) fputs(line, stdout);
		fclose(f);
		return 0;
	} else if (argc == 2 && strcmp(argv[1], "test") == 0) {
		test_mode = true;
	} else if (argc > 1) {
		char cmd[512] = "";
		size_t pos = 0;
		for (int i = 1; i < argc && pos + 2 < sizeof(cmd); i++) {
			int w = snprintf(cmd + pos, sizeof(cmd) - pos, "%s%s", (i > 1 ? " " : ""), argv[i]);
			if (w > 0) pos += (size_t)w;
		}
		struct sockaddr_un addr;
		char spath[sizeof(addr.sun_path)];
		get_ipc_socket_path(spath, sizeof(spath));
		int fd = socket(AF_UNIX, SOCK_STREAM, 0);
		if (fd < 0) return 1;
		memset(&addr, 0, sizeof(addr));
		addr.sun_family = AF_UNIX;
		snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", spath);
		if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
			fprintf(stderr, "Failed to connect to win IPC socket %s\n", spath);
			close(fd);
			return 1;
		}
		ssize_t ignored = write(fd, cmd, strlen(cmd));
		(void)ignored;
		char resp[256];
		ssize_t rn = read(fd, resp, sizeof(resp) - 1);
		close(fd);
		if (rn > 0) {
			resp[rn] = '\0';
			if (strncmp(resp, "ok", 2) != 0) {
				fprintf(stderr, "%s", resp);
				return 1;
			}
		}
		return 0;
	}

	wlr_log_init(WLR_INFO, NULL);

	struct sigaction sa = {0};
	sa.sa_handler = SIG_IGN;
	sa.sa_flags = SA_NOCLDWAIT;
	sigaction(SIGCHLD, &sa, NULL);

	struct wm_server server = {0};
	server.notify_fd = -1;
	server.bar_vol = -1;
	server.test_mode = test_mode;

	load_config(&server);
	if (server.cfg.renderer[0] && strcasecmp(server.cfg.renderer, "auto") != 0) {
		setenv("WLR_RENDERER", server.cfg.renderer, 0);
	}

	if (test_mode) {
		const char *host_wayland = getenv("WAYLAND_DISPLAY");
		const char *host_x11 = getenv("DISPLAY");
		if (host_wayland != NULL && host_wayland[0] != '\0') {
			setenv("WLR_BACKENDS", "wayland", 1);
		} else if (host_x11 != NULL && host_x11[0] != '\0') {
			setenv("WLR_BACKENDS", "x11", 1);
		} else {
			fprintf(
				stderr,
				"Error: 'test' mode requires a running Wayland or X11 session "
				"(WAYLAND_DISPLAY or DISPLAY is not set).\n"
			);
			return 1;
		}
	}

	server.wl_display = wl_display_create();
	if (!server.wl_display) {
		wlr_log(WLR_ERROR, "Failed to create wl_display");
		return 1;
	}

	init_worker_pool(&server);
	server.inotify_fd = -1;
	init_config_watcher(&server);
	server.ipc_fd = -1;
	init_ipc_server(&server);

	server.backend = wlr_backend_autocreate(
		wl_display_get_event_loop(server.wl_display),
		NULL
	);
	if (!server.backend) {
		wlr_log(WLR_ERROR, "Failed to create wlr_backend");
		destroy_worker_pool(&server);
		wl_display_destroy(server.wl_display);
		return 1;
	}

	server.renderer = wlr_renderer_autocreate(server.backend);
	if (!server.renderer) {
		wlr_log(WLR_ERROR, "Failed to create wlr_renderer");
		wlr_backend_destroy(server.backend);
		destroy_worker_pool(&server);
		wl_display_destroy(server.wl_display);
		return 1;
	}
	wlr_renderer_init_wl_display(server.renderer, server.wl_display);

	server.allocator = wlr_allocator_autocreate(server.backend, server.renderer);
	if (!server.allocator) {
		wlr_log(WLR_ERROR, "Failed to create wlr_allocator");
		wlr_renderer_destroy(server.renderer);
		wlr_backend_destroy(server.backend);
		destroy_worker_pool(&server);
		wl_display_destroy(server.wl_display);
		return 1;
	}

	wlr_compositor_create(server.wl_display, 5, server.renderer);
	if (wlr_renderer_get_texture_formats(server.renderer, WLR_BUFFER_CAP_DMABUF) != NULL) {
		wlr_linux_dmabuf_v1_create_with_renderer(server.wl_display, 4, server.renderer);
	}
	wlr_subcompositor_create(server.wl_display);
	wlr_data_device_manager_create(server.wl_display);
	wlr_data_control_manager_v1_create(server.wl_display);
	wlr_viewporter_create(server.wl_display);

	server.output_layout = wlr_output_layout_create(server.wl_display);
	wlr_xdg_output_manager_v1_create(server.wl_display, server.output_layout);
	server.output_mgr = wlr_output_manager_v1_create(server.wl_display);
	server.output_mgr_apply.notify = output_mgr_apply_cb;
	wl_signal_add(&server.output_mgr->events.apply, &server.output_mgr_apply);
	server.output_mgr_test.notify = output_mgr_test_cb;
	wl_signal_add(&server.output_mgr->events.test, &server.output_mgr_test);
	wl_list_init(&server.outputs);
	server.new_output.notify = server_new_output;
	wl_signal_add(&server.backend->events.new_output, &server.new_output);

	server.scene = wlr_scene_create();
	server.scene_layout =
		wlr_scene_attach_output_layout(server.scene, server.output_layout);
	server.bg_tree = wlr_scene_tree_create(&server.scene->tree);
	wlr_scene_node_lower_to_bottom(&server.bg_tree->node);

	server.resize_outline = wlr_scene_tree_create(&server.scene->tree);
	for (int i = 0; i < 4; i++) {
		server.resize_borders[i] = wlr_scene_rect_create(
			server.resize_outline,
			1,
			1,
			server.cfg.accent_color
		);
	}
	wlr_scene_node_set_enabled(&server.resize_outline->node, false);

	server.resize_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server.wl_display),
		resize_timer_cb,
		&server
	);
	server.anim_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server.wl_display),
		anim_timer_cb,
		&server
	);
	server.ln_repeat_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server.wl_display),
		ln_repeat_timer_cb,
		&server
	);
	server.bar_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server.wl_display),
		bar_timer_cb,
		&server
	);
	wl_event_source_timer_update(server.bar_timer, 1000);

	wl_list_init(&server.toplevels);
	wl_list_init(&server.tile_order);
	server.xdg_shell = wlr_xdg_shell_create(server.wl_display, 3);
	server.new_xdg_toplevel.notify = server_new_xdg_toplevel;
	wl_signal_add(&server.xdg_shell->events.new_toplevel, &server.new_xdg_toplevel);
	server.new_xdg_popup.notify = server_new_xdg_popup;
	wl_signal_add(&server.xdg_shell->events.new_popup, &server.new_xdg_popup);

	server.xdg_deco_mgr = wlr_xdg_decoration_manager_v1_create(server.wl_display);
	wlr_screencopy_manager_v1_create(server.wl_display);
	server.new_xdg_decoration.notify = server_new_xdg_decoration;
	wl_signal_add(
		&server.xdg_deco_mgr->events.new_toplevel_decoration,
		&server.new_xdg_decoration
	);

	server.cursor = wlr_cursor_create();
	wlr_cursor_attach_output_layout(server.cursor, server.output_layout);
	server.cursor_mgr = wlr_xcursor_manager_create(NULL, 24);

	server.cursor_mode = CURSOR_PASSTHROUGH;
	server.cursor_motion.notify = server_cursor_motion;
	wl_signal_add(&server.cursor->events.motion, &server.cursor_motion);
	server.cursor_motion_absolute.notify = server_cursor_motion_absolute;
	wl_signal_add(&server.cursor->events.motion_absolute, &server.cursor_motion_absolute);
	server.cursor_button.notify = server_cursor_button;
	wl_signal_add(&server.cursor->events.button, &server.cursor_button);
	server.cursor_axis.notify = server_cursor_axis;
	wl_signal_add(&server.cursor->events.axis, &server.cursor_axis);
	server.cursor_frame.notify = server_cursor_frame;
	wl_signal_add(&server.cursor->events.frame, &server.cursor_frame);

	wl_list_init(&server.keyboards);
	server.new_input.notify = server_new_input;
	wl_signal_add(&server.backend->events.new_input, &server.new_input);

	server.seat = wlr_seat_create(server.wl_display, "seat0");
	server.request_cursor.notify = seat_request_cursor;
	wl_signal_add(&server.seat->events.request_set_cursor, &server.request_cursor);
	server.request_set_selection.notify = seat_request_set_selection;
	wl_signal_add(&server.seat->events.request_set_selection, &server.request_set_selection);

	const char *socket = wl_display_add_socket_auto(server.wl_display);
	if (!socket) {
		wlr_log(WLR_ERROR, "Failed to add Wayland socket");
		wlr_backend_destroy(server.backend);
		destroy_worker_pool(&server);
		wl_display_destroy(server.wl_display);
		return 1;
	}

	if (!wlr_backend_start(server.backend)) {
		wlr_log(WLR_ERROR, "Failed to start backend");
		wlr_backend_destroy(server.backend);
		destroy_worker_pool(&server);
		wl_display_destroy(server.wl_display);
		return 1;
	}

	setenv("WAYLAND_DISPLAY", socket, 1);
	for (int i = 0; i < server.cfg.autostart_count; i++) {
		spawn_command_async(&server, server.cfg.autostart[i]);
	}

#ifdef HAVE_GDK_PIXBUF
	wlr_log(WLR_INFO, "Icon loader: gdk-pixbuf");
#elif defined(HAVE_LIBPNG)
	wlr_log(WLR_INFO, "Icon loader: libpng + rsvg-convert (PNG + SVG)");
#else
	wlr_log(WLR_INFO, "Icon loader: NONE (install gdk-pixbuf2 + librsvg)");
#endif
	wlr_log(
		WLR_INFO,
		"Running Wayland compositor on WAYLAND_DISPLAY=%s (mode=%s, mod=%s)",
		socket,
		test_mode ? "test" : "native",
		(server.mod_mask == WLR_MODIFIER_ALT) ? "Alt" : "Super"
	);

	wl_display_run(server.wl_display);

	hide_switcher(&server);
	if (server.corner_arc_active) wlr_buffer_drop(server.corner_arc_active);
	if (server.corner_arc_inactive) wlr_buffer_drop(server.corner_arc_inactive);
	for (int i = 0; i < server.app_count; i++) {
		if (server.apps[i].icon_buf) wlr_buffer_drop(server.apps[i].icon_buf);
	}
	if (server.ipc_source) wl_event_source_remove(server.ipc_source);
	if (server.ipc_fd >= 0) { close(server.ipc_fd); unlink(server.ipc_path); }
	if (server.inotify_source) wl_event_source_remove(server.inotify_source);
	if (server.inotify_fd >= 0) close(server.inotify_fd);
	if (server.bar_timer) wl_event_source_remove(server.bar_timer);
	if (server.ln_repeat_timer) wl_event_source_remove(server.ln_repeat_timer);
	if (server.anim_timer) wl_event_source_remove(server.anim_timer);
	if (server.resize_timer) wl_event_source_remove(server.resize_timer);
	wl_display_destroy_clients(server.wl_display);
	wlr_scene_node_destroy(&server.scene->tree.node);
	wlr_xcursor_manager_destroy(server.cursor_mgr);
	wlr_cursor_destroy(server.cursor);
	wlr_allocator_destroy(server.allocator);
	wlr_renderer_destroy(server.renderer);
	wlr_backend_destroy(server.backend);
	destroy_worker_pool(&server);
	wl_display_destroy(server.wl_display);

	return 0;
}

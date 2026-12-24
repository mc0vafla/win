#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <drm_fourcc.h>
#include <errno.h>
#include <linux/input-event-codes.h>
#include <malloc.h>
#include <math.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/resource.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/session.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <pixman.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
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

#define WM_MAX_WORKERS 8
#define RESIZE_THROTTLE_MS 16
#define ANIM_TICK_MS 7
#define MAX_BINDS 64
#define MAX_WINDOW_RULES 32
#define MAX_AUTOSTART 32
#define MAX_OUTPUT_CFGS 16
#define MAX_SWITCHER_ITEMS 16
#define MAX_WORKSPACES 4
#define WS_DIVIDER_PX 24
#define MAX_LAUNCHER_APPS 512
#define LAUNCHER_MAX_VISIBLE 8
#define TILING_GAP 8
#define TILING_ACTIVE_BORDER_PX 2
#define BAR_H 22
#define BAR_CENTER_OFFSET 16
#define MAX_TRAY_ITEMS 16
#define MAX_NOTIFS 32
#define MAX_WIFI_NETS 32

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
	TASK_POLL_MIXER,
	TASK_POLL_SYS,
	TASK_POLL_CC,
	TASK_POLKIT_AUTH,
	TASK_LOCK_AUTH,
	TASK_LOAD_WALLPAPER,
	TASK_LOAD_APP_ICON,
	TASK_COLOR_PICK,
	TASK_SCREENSHOT_FULL,
	TASK_SCREENSHOT_AREA,
	TASK_MALLOC_TRIM,
	TASK_DESKTOP_CMD,
};

enum bind_action {
	ACT_NONE = 0,
	ACT_SPAWN,
	ACT_CLOSE,
	ACT_MAXIMIZE,
	ACT_TOGGLE_WINDOW_FLOATING,
	ACT_MINIMIZE,
	ACT_NEXT_WINDOW,
	ACT_PREV_WINDOW,
	ACT_TOGGLE_TILING,
	ACT_TOGGLE_MINIMIZED_MENU,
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
	ACT_TOGGLE_DESKTOP_ICONS,
	ACT_DESKTOP_ICON_SIZE_INC,
	ACT_DESKTOP_ICON_SIZE_DEC,
	ACT_DESKTOP_COPY,
	ACT_DESKTOP_CUT,
	ACT_DESKTOP_PASTE,
	ACT_DESKTOP_DELETE,
	ACT_DESKTOP_RENAME,
	ACT_DESKTOP_NEW_FOLDER,
	ACT_SHOW_DESKTOP,
	ACT_DESKTOP_NEW_FILE,
	ACT_SCREENSHOT,
	ACT_SCREENSHOT_FULL,
	ACT_COLOR_PICKER,
	ACT_WS_UP,
	ACT_WS_DOWN,
	ACT_MOVE_WS_UP,
	ACT_MOVE_WS_DOWN,
	ACT_SWITCH_LAYOUT,
	ACT_TOGGLE_CC,
	ACT_RELOAD,
	ACT_EXIT,
	ACT_POWER_MENU,
	ACT_LOCK_SCREEN,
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
	char monitor[64];
	int width;
	int height;
	float proportion;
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
	float default_proportion;
	int titlebar_h;
	int corner_radius;
	float accent_color[4];
	float border_color[4];
	bool has_border_color;
	float inactive_border_color[4];
	float canvas_color[4];
	bool blur_wallpaper;
	int color_temp;
	int repeat_rate;
	int repeat_delay;
	char wallpaper[512];
	char lock_wallpaper[512];
	char desktop_folder[512];
	int desktop_icon_size;
	bool desktop_icons_enabled;
	bool desktop_grid;
	bool desktop_trash;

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

	int cc_w;
	int cc_h;
	int cc_warm_temp;
	bool cc_dnd;
	int cc_notif_timeout;

	struct wm_animations_cfg anims;
};

struct wm_raw_pixels {
	uint8_t *data;
	int width;
	int height;
	size_t stride;
};

struct wm_wp_result {
	char path[512];
	bool blur;
	int target_kind;
	struct wm_raw_pixels pixels;
	struct wm_wp_result *next;
};

struct wm_icon_result {
	int app_idx;
	char icon_name[256];
	struct wm_raw_pixels pixels;
	struct wm_icon_result *next;
};

struct wm_task {
	enum wm_task_type type;
	char cmd[512];
	char *payload;
	int arg_int;
	int arg_h;
	bool arg_bool;
	struct wm_task *next;
};

struct wm_app_entry {
	char name[128];
	char exec[256];
	char icon[256];
	struct wlr_buffer *icon_buf;
	bool icon_searched;
	bool icon_loading;
};

struct wm_shared_pixels {
	int refcount;
	uint8_t *data;
};

struct wm_pixel_buffer {
	struct wlr_buffer base;
	uint8_t *data;
	struct wm_shared_pixels *shared;
	int width;
	int height;
	size_t stride;
};

struct wm_server {
	struct wl_display *wl_display;
	struct wlr_backend *backend;
	struct wlr_session *session;
	struct wl_listener session_active;
	struct wm_toplevel *vt_saved_focus;
	double vt_saved_cursor_x;
	double vt_saved_cursor_y;
	bool vt_has_saved_cursor;
	struct {
		char name[64];
		int active_ws;
		bool tiling_mode;
		double scroll_x;
		double target_scroll_x;
		double ws_scroll_x[MAX_WORKSPACES];
		bool valid;
	} saved_outputs[8];
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_scene *scene;
	struct wlr_scene_output_layout *scene_layout;
	struct wlr_scene_tree *bg_tree;
	struct wlr_scene_tree *desktop_tree;
	struct wlr_scene_tree *warmth_tree;

	struct wlr_xdg_shell *xdg_shell;
	struct wlr_xdg_decoration_manager_v1 *xdg_deco_mgr;
	struct wl_listener new_xdg_toplevel;
	struct wl_listener new_xdg_popup;
	struct wl_listener new_xdg_decoration;
	struct wl_list toplevels;
	struct wl_list tile_order;

	struct wlr_cursor *cursor;
	struct wlr_xcursor_manager *cursor_mgr;
	struct wlr_cursor_shape_manager_v1 *cursor_shape_mgr;
	struct wl_listener request_set_cursor_shape;
	struct wlr_relative_pointer_manager_v1 *relative_pointer_mgr;
	struct wlr_pointer_constraints_v1 *pointer_constraints;
	struct wl_listener new_pointer_constraint;
	struct wlr_pointer_constraint_v1 *active_constraint;
	double lock_saved_x, lock_saved_y;
	bool has_lock_saved;
	struct wl_listener constraint_commit;
	struct wl_listener constraint_destroy;
	struct wl_listener cursor_motion;
	struct wl_listener cursor_motion_absolute;
	struct wl_listener cursor_button;
	struct wl_listener cursor_axis;
	struct wl_listener cursor_frame;

	struct wlr_seat *seat;
	struct wl_listener new_input;
	struct wl_listener request_cursor;
	struct wl_listener request_set_selection;
	struct wl_listener request_start_drag;
	struct wl_listener start_drag;
	struct wlr_scene_tree *drag_icon_tree;
	struct wl_list keyboards;

	enum cursor_mode cursor_mode;
	struct wm_toplevel *grabbed_toplevel;
	struct wm_toplevel *last_hover_toplevel;
	double grab_x, grab_y;
	struct wlr_box grab_geobox;
	uint32_t resize_edges;

	struct wlr_scene_tree *resize_outline;
	struct wlr_scene_rect *resize_borders[4];
	struct wl_event_source *resize_timer;
	bool resize_timer_armed;
	struct wl_event_source *post_resize_timer;
	struct wm_toplevel *post_resize_toplevel;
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
	uint32_t switcher_mod_mask;
	double sw_anim_y, sw_target_y, sw_vel_y;
	bool sw_animating;
	bool overview_mode;
	struct wm_output *ov_preview_out;
	int ov_preview_ws;
	int ov_preview_idx;
	bool ov_closing;
	bool screenshot_mode;
	bool ss_freeze_idle_pending;
	bool ss_cursor_hidden;
	bool client_cursor_hidden;
	struct wm_toplevel *ss_prev_focus;
	double ss_saved_cursor_x, ss_saved_cursor_y;
	bool ss_has_saved_cursor;
	bool user_pointer_active;
	bool color_picker_mode;
	bool cp_capturing;
	int cp_pick_x, cp_pick_y;
	struct wl_event_source *cp_timer;
	bool cp_done;
	int cp_r, cp_g, cp_b;
	bool ss_full_done;
	char ss_full_path[640];
	bool ss_area_done;
	bool ss_area_clip;
	char ss_area_path[640];
	bool ss_dragging;
	int ss_start_x, ss_start_y;
	int ss_sel_x, ss_sel_y, ss_sel_w, ss_sel_h;
	struct wlr_scene_tree *ss_tree;
	struct wl_event_source *ss_cursor_timer;
	struct wl_event_source *ss_freeze_timer;
	struct {
		char name[256];
		char full_path[768];
		bool is_dir;
		bool is_trash;
		bool selected;
		int x, y;
		int cell_w, cell_h;
		int ws;
		struct wm_output *output;
		struct wlr_scene_tree *tree;
		struct wlr_scene_rect *sel_bg;
		struct wlr_scene_rect *sel_bdr[4];
		struct wlr_scene_buffer *buf;
	} desktop_items[256];
	int desktop_item_count;
	bool desktop_icons_hidden;
	int desktop_ws;
	struct wm_output *desktop_output;
	bool desktop_thumb_pending;
	int desktop_drop_hover_idx;
	int desktop_drag_orig_x[256];
	int desktop_drag_orig_y[256];
	int desktop_drag_start_ws;
	struct wlr_scene_buffer *desktop_drag_previews[256];
	bool show_desktop_active;
	struct wlr_scene_tree *show_desktop_star_tree;
	struct wlr_buffer *show_desktop_star_buf;
	bool desktop_dragging;
	bool desktop_rubber_banding;
	double desktop_drag_last_x, desktop_drag_last_y;
	double desktop_drag_acc_x, desktop_drag_acc_y;
	int desktop_rb_x1, desktop_rb_y1, desktop_rb_x2, desktop_rb_y2;
	struct wlr_scene_rect *desktop_rb_fill;
	struct wlr_scene_rect *desktop_rb_bdr[4];
	int desktop_last_click_idx;
	int64_t desktop_last_click_ms;
	struct wl_event_source *desktop_poll_timer;
	time_t desktop_dir_mtime;
	char (*desktop_clip_paths)[768];
	int desktop_clip_cap;
	int desktop_clip_count;
	bool desktop_clip_cut;
	bool desktop_menu_active;
	bool desktop_menu_on_item;
	int desktop_menu_x, desktop_menu_y, desktop_menu_w, desktop_menu_h;
	int desktop_menu_sel;
	int desktop_menu_count;
	char desktop_menu_labels[8][32];
	bool desktop_menu_enabled[8];
	int desktop_menu_actions[8];
	struct wlr_scene_tree *desktop_menu_tree;
	bool desktop_rename_active;
	bool desktop_rename_sel_all;
	int desktop_rename_idx;
	char desktop_rename_buf[256];
	int desktop_rename_pos;
	int desktop_rename_x, desktop_rename_y, desktop_rename_w, desktop_rename_h;
	struct wlr_scene_tree *desktop_rename_tree;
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
	struct wlr_scene_rect *sw_min_dots[MAX_SWITCHER_ITEMS];
	int sw_min_dot_count;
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
	struct wlr_scene_buffer *launcher_icon_nodes[LAUNCHER_MAX_VISIBLE];
	int launcher_icon_app_idx[LAUNCHER_MAX_VISIBLE];
	bool launcher_active;
	double ln_anim_y, ln_target_y, ln_vel_y;
	bool ln_animating;
	char launcher_query[128];
	int launcher_cursor_pos;
	int launcher_sel;
	int launcher_scroll;
	struct wm_app_entry apps[MAX_LAUNCHER_APPS];
	int app_count;
	bool apps_scanned;
	bool apps_loaded;
	time_t apps_dir_mtime[3];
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

	pthread_t workers[WM_MAX_WORKERS];
	int worker_count;
	bool trim_pending;
	bool desktop_dirty;
	pthread_mutex_t queue_mutex;
	pthread_cond_t queue_cond;
	struct wm_task *task_head;
	struct wm_task *task_tail;
	struct wm_wp_result *wp_done_head;
	struct wm_wp_result *wp_done_tail;
	struct wm_icon_result *icon_done_head;
	struct wm_icon_result *icon_done_tail;
	bool workers_stop;
	int notify_fd;
	struct wl_event_source *notify_source;
	int inotify_fd;
	struct wl_event_source *inotify_source;
	int ipc_fd;
	struct wl_event_source *ipc_source;
	char ipc_path[108];
	struct wl_event_source *bar_timer;
	struct wl_event_source *autostart_timer;
	int autostart_next_idx;
	int bar_vol;
	int bar_tick;
	double cached_ram_gib;
	int64_t cached_ram_ms;
	xkb_layout_index_t kb_layout;
	pid_t xwayland_pid;
	pid_t child_pids[128];
	int child_pid_count;
	pthread_mutex_t child_pid_mutex;

	void *sdbus_dl;
	void *tray_bus;
	struct wl_event_source *tray_source;
	struct {
		char service[128];
		char unique_name[128];
		char path[128];
		char menu_path[128];
		char icon_name[128];
		char icon_theme_path[256];
		struct wlr_buffer *icon_buf;
	} tray_items[MAX_TRAY_ITEMS];
	int tray_count;

	struct wlr_scene_tree *tray_menu_tree;
	bool tray_menu_active;
	int tray_menu_x, tray_menu_y, tray_menu_w, tray_menu_h;
	int tray_menu_sel;
	bool tray_menu_is_min;
	struct wm_toplevel *tray_menu_toplevel;
	char tray_menu_svc[128];
	char tray_menu_path[128];
	struct {
		int32_t id;
		char label[128];
		bool enabled;
		bool separator;
	} tray_menu_items[24];
	int tray_menu_count;

	struct {
		uint32_t id;
		char app[64];
		char desktop_entry[128];
		char summary[256];
		char body[512];
		struct {
			char key[64];
			char label[64];
		} actions[4];
		int action_count;
		bool toast_visible;
		int64_t expire_ms;
	} notifs[MAX_NOTIFS];
	int notif_count;
	uint32_t next_notif_id;
	struct wlr_scene_tree *notif_tree;
	struct wl_event_source *notif_timer;
	bool dnd;
	double notif_anim_x, notif_target_x, notif_vel_x;
	bool notif_animating;
	double notif_alpha, notif_vel_alpha;
	bool notif_animating_alpha, notif_closing;
	int notif_base_x;
	struct {
		uint32_t id;
		int x, y, w, h;
		int btn_count;
		struct {
			int x, y, w, h;
			char key[64];
		} btns[4];
	} notif_hits[4];
	int notif_hit_count;
	struct wm_output *notif_output;
	struct {
		uint32_t id;
		struct wlr_scene_buffer *sb;
		int w, h;
		int btn_count;
		struct {
			int rx, ry, w, h;
			char key[64];
		} btns[4];
		double x, target_x, vx;
		double y, target_y, vy;
		double alpha, target_alpha, va;
		bool anim_x, anim_y, anim_a;
		bool closing;
	} notif_slots[8];
	int notif_slot_count;

	struct wlr_scene_tree *cc_tree;
	struct wlr_scene_buffer *cc_buf;
	bool cc_active, cc_closing;
	int cc_x, cc_y, cc_w, cc_h;
	double cc_anim_y, cc_target_y, cc_vel_y;
	bool cc_animating;
	double cc_alpha, cc_vel_alpha;
	bool cc_animating_alpha;
	int cc_hover_btn;
	double cc_btn_anim[4], cc_btn_vel[4];
	double cc_btn_press[4], cc_btn_pvel[4];
	pthread_mutex_t cc_mutex;
	bool wifi_enabled;
	char power_mode[32];
	struct {
		char ssid[64];
		int signal;
		bool active;
		bool saved;
	} wifi_nets[MAX_WIFI_NETS];
	int wifi_count;
	int wifi_scroll;
	int notif_scroll;
	int cc_scroll_drag;
	int cc_scroll_drag_off;
	int cc_hover_sb;
	bool cc_dirty;
	struct wm_output *cc_output;
	int64_t wifi_lock_ms;
	int64_t power_lock_ms;

	struct wlr_scene_tree *wifi_pw_tree;
	bool wifi_pw_active, wifi_pw_closing;
	char wifi_pw_ssid[64];
	char wifi_pw_buf[128];
	bool wifi_pw_show;
	int wifi_pw_x, wifi_pw_y, wifi_pw_w, wifi_pw_h;
	struct wm_output *wifi_pw_output;
	double wifi_pw_anim_y, wifi_pw_target_y, wifi_pw_vel_y;
	bool wifi_pw_animating;
	double wifi_pw_alpha, wifi_pw_vel_alpha;
	bool wifi_pw_animating_alpha;

	struct wlr_scene_tree *pm_tree;
	bool pm_active, pm_closing;
	int pm_x, pm_y, pm_w, pm_h;
	int pm_sel;
	struct wm_output *pm_output;
	double pm_anim_y, pm_target_y, pm_vel_y;
	bool pm_animating;
	double pm_alpha, pm_vel_alpha;
	bool pm_animating_alpha;

	struct wlr_scene_tree *vol_tree;
	bool vol_active, vol_closing;
	int vol_x, vol_y, vol_w, vol_h;
	double vol_anim_y, vol_target_y, vol_vel_y;
	bool vol_animating;
	double vol_alpha, vol_vel_alpha;
	bool vol_animating_alpha;
	bool vol_sink_muted;
	int vol_mic;
	bool vol_mic_muted;
	struct { int id; int vol; bool muted; char name[64]; } vol_streams[4];
	int vol_stream_count;
	struct { char sink[96]; char port[64]; char label[64]; bool active; int vol; bool muted; } vol_outs[4];
	int vol_out_count;
	int vol_drag_row;
	int vol_hover_btn;
	struct wm_output *vol_output;
	bool vol_dirty;
	struct wlr_scene_buffer *vol_buf;
	struct wl_event_source *vol_cmd_timer;
	struct wl_event_source *vol_ui_timer;
	uint32_t vol_pending_mask;
	bool vol_cmd_pending;
	bool vol_ui_pending;
	bool vol_bar_pending;
	int64_t vol_last_cmd_ms;
	int64_t vol_last_ui_ms;

	struct wlr_scene_tree *cal_tree;
	bool cal_active, cal_closing;
	int cal_x, cal_y, cal_w, cal_h;
	double cal_anim_y, cal_target_y, cal_vel_y;
	bool cal_animating;
	double cal_alpha, cal_vel_alpha;
	bool cal_animating_alpha;
	int cal_year, cal_month;
	int cal_hover_btn;
	struct wm_output *cal_output;

	struct wlr_scene_tree *sys_tree;
	bool sys_active, sys_closing;
	int sys_x, sys_y, sys_w, sys_h;
	double sys_anim_y, sys_target_y, sys_vel_y;
	bool sys_animating;
	double sys_alpha, sys_vel_alpha;
	bool sys_animating_alpha;
	bool sys_dirty;
	struct wm_output *sys_output;
	uint64_t prev_cpu_total, prev_cpu_idle;
	int sys_cpu_pct;
	double sys_ram_used, sys_ram_total, sys_swap_used, sys_swap_total;
	int sys_gpu_pct;
	bool sys_gpu_avail;
	long sys_uptime_s;
	struct { char name[32]; char cpu[12]; char mem[12]; } sys_procs[4];
	int sys_proc_count;

	struct wlr_scene_tree *min_tree;
	bool min_active, min_closing;
	int min_x, min_y, min_w, min_h, min_sel;
	struct wm_output *min_output;
	double min_anim_y, min_target_y, min_vel_y;
	bool min_animating;
	double min_alpha, min_vel_alpha;
	bool min_animating_alpha;

	void *sys_bus;
	struct wl_event_source *sys_bus_source;
	void *pk_msg;
	struct wlr_scene_tree *pk_tree;
	bool pk_active, pk_closing, pk_verifying;
	int pk_x, pk_y, pk_w, pk_h;
	struct wm_output *pk_output;
	double pk_anim_y, pk_target_y, pk_vel_y;
	bool pk_animating;
	double pk_alpha, pk_vel_alpha;
	bool pk_animating_alpha;
	char pk_action_id[128];
	char pk_message[256];
	char pk_cookie[256];
	char pk_user[64];
	char pk_pw_buf[128];
	bool pk_pw_show;
	char pk_err[128];
	bool pk_auth_done;
	bool pk_auth_ok;

	struct wlr_scene_tree *lock_tree;
	bool lock_active, lock_closing, lock_verifying;
	double lock_alpha, lock_vel_alpha;
	bool lock_animating_alpha;
	char lock_pw_buf[128];
	int lock_pw_pos;
	struct wm_output *lock_output;
	bool lock_pw_show;
	char lock_err[128];
	bool lock_auth_done;
	bool lock_auth_ok;
	struct wlr_buffer *lock_wp_buf;
	struct wm_toplevel *lock_prev_focus;
	char cur_lock_wp_path[512];
	bool lock_wp_loading;
	char loading_lock_wp_path[512];

	void *pw_dl;
	void *pw_loop;
	int sc_notify_fd;
	struct wl_event_source *sc_notify_source;
	uint32_t sc_next_id;
	struct {
		bool active;
		bool started;
		bool stream_added_emitted;
		uint32_t id;
		char session_path[96];
		char stream_path[96];
		char connector[64];
		struct wm_output *output;
		void *pw_stream;
		uint32_t pw_node_id;
		int w, h;
	} sc_sessions[8];
};

struct wm_output {
	struct wl_list link;
	struct wm_server *server;
	struct wlr_output *wlr_output;
	struct wl_listener frame;
	struct wl_listener commit;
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
	struct wlr_scene_tree *desktop_tree;
	struct wlr_scene_tree *desktop_ws_trees[MAX_WORKSPACES];
	int desktop_ws_stride;
	struct wlr_buffer *wp_buf;
	char cur_wp_path[512];
	bool cur_wp_blur;
	bool wp_loading;
	char loading_wp_path[512];
	bool loading_wp_blur;
	struct wlr_scene_buffer *bg_node;
	bool tiling_mode;
	bool bar_enabled;
	struct wlr_scene_buffer *bar_node;
	struct wlr_scene_rect *warmth_rect;
	struct timespec last_fs_off_frame;
	double ov_scale;
	int ov_start_x, ov_start_y, ov_ws_w, ov_ws_h, ov_ws_gap, ov_ws_count;
	struct wlr_scene_rect *ov_bg_rect;
	struct wlr_scene_rect *ov_ws_bdr_rect;
	struct wlr_scene_rect *ov_ws_bg_rects[MAX_WORKSPACES];
	bool ss_freeze_pending;
	bool cp_pick_pending;
	struct wlr_scene_buffer *ss_freeze_node;
	uint8_t *ss_freeze_raw;
	struct wlr_buffer *ss_freeze_buf;
	int ss_freeze_w;
	int ss_freeze_h;
};

struct wm_toplevel {
	struct wl_list link;
	struct wl_list tile_link;
	struct wm_server *server;
	struct wm_output *output;
	char vt_saved_output_name[64];
	struct wlr_xdg_toplevel *xdg_toplevel;
	struct wlr_scene_tree *scene_tree;
	struct wlr_scene_tree *content_tree;

	struct wlr_scene_rect *border_top;
	struct wlr_scene_rect *border_bottom;
	struct wlr_scene_rect *border_left;
	struct wlr_scene_rect *border_right;
	struct wlr_scene_buffer *border_corners[4];
	struct wlr_scene_rect *titlebar_bg;

	struct wlr_scene_rect *btn_min_bar;
	struct wlr_scene_rect *btn_max_edges[4];
	struct wlr_scene_rect *btn_close_dots[10];

	struct wlr_buffer *icon_buf;
	char cached_app_id[128];
	bool icon_searched;

	double anim_x, anim_y;
	double target_x, target_y;
	double vel_x, vel_y;
	bool animating_pos;
	bool ws_y_anim;
	bool hiding_after_anim;
	struct wm_anim_spec pos_anim_spec;
	double anim_alpha, target_alpha, vel_alpha;
	bool animating_alpha;
	double anim_tile_w, target_tile_w, vel_tile_w;
	bool animating_tile_w;
	bool cross_output_anim;

	int frame_w;
	int frame_h;
	int tile_width;
	int pre_full_tile_width;
	struct {
		struct wm_output *out;
		int ws;
		int idx;
	} tile_slots[16];
	int tile_slot_count;
	double ov_win_scale;
	int workspace;
	bool active;
	bool minimized;
	bool hidden_by_show_desktop;
	bool maximized;
	bool is_fullscreen;
	pid_t fs_pid;
	int fs_orig_nice;
	bool fs_prio_boosted;
	int last_cfg_w;
	int last_cfg_h;
	bool closing;
	bool force_floating;
	bool rule_set_floating;
	bool user_toggled_floating;
	bool auto_floated;
	bool center_locked;
	bool pending_fullscreen;
	bool pending_maximize;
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
	struct wm_server *server;
	struct wlr_xdg_popup *xdg_popup;
	struct wl_listener commit;
	struct wl_listener reposition;
	struct wl_listener destroy;
};

struct wm_keyboard {
	struct wl_list link;
	struct wm_server *server;
	struct wlr_keyboard *wlr_keyboard;
	struct wl_listener modifiers;
	struct wl_listener key;
	struct wl_listener destroy;
	uint32_t swallowed_keys[32];
	int swallowed_count;
	uint32_t pending_swallow_key;
	bool has_pending_swallow;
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
static const float COL_SW_MIN_DOT[4]      = {0.90f, 0.42f, 0.50f, 1.00f};

static void pixel_buffer_destroy(struct wlr_buffer *wlr_buf) {
	struct wm_pixel_buffer *buf = wl_container_of(wlr_buf, buf, base);
	if (buf->shared) {
		if (__atomic_sub_fetch(&buf->shared->refcount, 1, __ATOMIC_ACQ_REL) == 0) {
			free(buf->shared->data);
			free(buf->shared);
		}
	} else {
		free(buf->data);
	}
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


static inline uint8_t wm_div255(uint32_t x) {
	return (uint8_t)((x + (x >> 8) + 1u) >> 8);
}

static inline void wm_premul_bgra_write(uint8_t *dst, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
	if (a == 255) {
		dst[0] = b;
		dst[1] = g;
		dst[2] = r;
		dst[3] = 255;
	} else if (a == 0) {
		dst[0] = 0;
		dst[1] = 0;
		dst[2] = 0;
		dst[3] = 0;
	} else {
		dst[0] = wm_div255((uint32_t)b * a);
		dst[1] = wm_div255((uint32_t)g * a);
		dst[2] = wm_div255((uint32_t)r * a);
		dst[3] = a;
	}
}

static void draw_placeholder_app_icon(uint32_t *dst, int dst_w, int dst_h, int x0, int y0, int sz) {
	if (!dst || sz < 8) return;
	float r_bg = (float)sz * 0.22f;
	float half = (float)sz * 0.5f;
	float inset = (float)sz * 0.04f;
	float b_half = half - inset;
	float wx1 = (float)sz * 0.20f, wx2 = (float)sz * 0.80f;
	float wy1 = (float)sz * 0.24f, wy2 = (float)sz * 0.76f;
	float header_y = wy1 + (wy2 - wy1) * 0.28f;
	float stroke = (float)sz * 0.055f;
	if (stroke < 1.0f) stroke = 1.0f;

	for (int y = 0; y < sz; y++) {
		int dy = y0 + y;
		if (dy < 0 || dy >= dst_h) continue;
		float py = (float)y + 0.5f;
		float fy = py / (float)sz;
		for (int x = 0; x < sz; x++) {
			int dx = x0 + x;
			if (dx < 0 || dx >= dst_w) continue;
			float px = (float)x + 0.5f;

			float qx = fabsf(px - half) - (b_half - r_bg);
			float qy = fabsf(py - half) - (b_half - r_bg);
			float ox = qx > 0.0f ? qx : 0.0f;
			float oy = qy > 0.0f ? qy : 0.0f;
			float dist = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0.0f) - r_bg;
			float bg_a = 0.5f - dist;
			if (bg_a <= 0.0f) continue;
			if (bg_a > 1.0f) bg_a = 1.0f;

			float cr = 0.24f + (0.14f - 0.24f) * fy;
			float cg = 0.28f + (0.17f - 0.28f) * fy;
			float cb = 0.36f + (0.22f - 0.36f) * fy;

			float bdr_a = 1.0f - fabsf(dist + 0.8f) * 0.9f;
			if (bdr_a > 0.0f) {
				float m = bdr_a * 0.28f;
				cr = cr * (1.0f - m) + 0.62f * m;
				cg = cg * (1.0f - m) + 0.70f * m;
				cb = cb * (1.0f - m) + 0.86f * m;
			}

			float gm = 0.0f;
			if (px >= wx1 - stroke * 0.5f && px <= wx2 + stroke * 0.5f &&
			    py >= wy1 - stroke * 0.5f && py <= wy2 + stroke * 0.5f) {
				float d_left = fabsf(px - wx1);
				float d_right = fabsf(px - wx2);
				float d_top = fabsf(py - wy1);
				float d_bot = fabsf(py - wy2);
				float d_hdr = (px >= wx1 && px <= wx2) ? fabsf(py - header_y) : 999.0f;
				float d_min = fminf(fminf(d_left, d_right), fminf(d_top, fminf(d_bot, d_hdr)));
				float edge = stroke * 0.5f + 0.5f - d_min;
				if (edge > 0.0f) {
					if (edge > 1.0f) edge = 1.0f;
					gm = edge * 0.92f;
				}
				if (py >= wy1 && py < header_y && px > wx1 && px < wx2) {
					float fm = 0.16f;
					if (fm > gm) gm = fm;
				}
			}

			float dr_x = wx1 + (wx2 - wx1) * 0.18f;
			float dr_y = wy1 + (header_y - wy1) * 0.5f;
			float dot_r = fmaxf(0.8f, (float)sz * 0.038f);
			float d0 = hypotf(px - dr_x, py - dr_y);
			float d1 = hypotf(px - (dr_x + dot_r * 2.8f), py - dr_y);
			float d_dot = fminf(d0, d1);
			if (d_dot < dot_r + 0.5f) {
				float da = dot_r + 0.5f - d_dot;
				if (da > 1.0f) da = 1.0f;
				if (da > gm) gm = da;
			}

			if (gm > 0.0f) {
				cr = cr * (1.0f - gm) + 0.88f * gm;
				cg = cg * (1.0f - gm) + 0.92f * gm;
				cb = cb * (1.0f - gm) + 0.98f * gm;
			}

			uint8_t sa = (uint8_t)llroundf(bg_a * 255.0f);
			uint8_t sr = (uint8_t)llroundf(cr * bg_a * 255.0f);
			uint8_t sg = (uint8_t)llroundf(cg * bg_a * 255.0f);
			uint8_t sb = (uint8_t)llroundf(cb * bg_a * 255.0f);
			if (sa == 255) {
				dst[dy * dst_w + dx] = ((uint32_t)sa << 24) | ((uint32_t)sr << 16) | ((uint32_t)sg << 8) | sb;
			} else {
				uint32_t dp = dst[dy * dst_w + dx];
				uint8_t inv = (uint8_t)(255 - sa);
				uint8_t oa = (uint8_t)(sa + wm_div255(((dp >> 24) & 0xFFu) * inv));
				uint8_t or_ = (uint8_t)(sr + wm_div255(((dp >> 16) & 0xFFu) * inv));
				uint8_t og = (uint8_t)(sg + wm_div255(((dp >> 8) & 0xFFu) * inv));
				uint8_t ob = (uint8_t)(sb + wm_div255((dp & 0xFFu) * inv));
				dst[dy * dst_w + dx] = ((uint32_t)oa << 24) | ((uint32_t)or_ << 16) | ((uint32_t)og << 8) | ob;
			}
		}
	}
}

static void win_shared_pixels_unref(struct wm_shared_pixels *sp) {
	if (!sp) return;
	if (__atomic_sub_fetch(&sp->refcount, 1, __ATOMIC_ACQ_REL) == 0) {
		free(sp->data);
		free(sp);
	}
}

static struct wlr_buffer *win_wrap_shared_pixels(struct wm_shared_pixels *sp, int w, int h, size_t stride) {
	if (!sp || !sp->data || w <= 0 || h <= 0) return NULL;
	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	if (!buf) return NULL;
	__atomic_add_fetch(&sp->refcount, 1, __ATOMIC_RELAXED);
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = sp->data;
	buf->shared = sp;
	buf->width = w;
	buf->height = h;
	buf->stride = stride;
	return &buf->base;
}

typedef struct {
	int sz;
	struct wm_shared_pixels *sp;
	size_t stride;
} WinPlaceholderCacheEntry;

static WinPlaceholderCacheEntry win_ph_cache[8];
static pthread_mutex_t win_ph_cache_mu = PTHREAD_MUTEX_INITIALIZER;

static struct wlr_buffer *create_placeholder_app_icon_buffer(int sz) {
	if (sz < 8) sz = 8;
	pthread_mutex_lock(&win_ph_cache_mu);
	for (int i = 0; i < 8; i++) {
		if (win_ph_cache[i].sz == sz && win_ph_cache[i].sp) {
			struct wlr_buffer *cb = win_wrap_shared_pixels(win_ph_cache[i].sp, sz, sz, win_ph_cache[i].stride);
			pthread_mutex_unlock(&win_ph_cache_mu);
			return cb;
		}
	}
	pthread_mutex_unlock(&win_ph_cache_mu);
	size_t stride = (size_t)sz * 4;
	uint8_t *raw = calloc((size_t)sz, stride);
	if (!raw) return NULL;
	draw_placeholder_app_icon((uint32_t *)raw, sz, sz, 0, 0, sz);
	struct wm_shared_pixels *sp = calloc(1, sizeof(*sp));
	if (!sp) { free(raw); return NULL; }
	sp->refcount = 1;
	sp->data = raw;
	struct wlr_buffer *ret = win_wrap_shared_pixels(sp, sz, sz, stride);
	if (!ret) {
		win_shared_pixels_unref(sp);
		return NULL;
	}
	pthread_mutex_lock(&win_ph_cache_mu);
	bool stored = false;
	for (int i = 0; i < 8; i++) {
		if (!win_ph_cache[i].sp) {
			win_ph_cache[i].sz = sz;
			win_ph_cache[i].sp = sp;
			win_ph_cache[i].stride = stride;
			stored = true;
			break;
		}
	}
	pthread_mutex_unlock(&win_ph_cache_mu);
	if (!stored) win_shared_pixels_unref(sp);
	return ret;
}

static struct wlr_buffer *wrap_raw_pixels(struct wm_raw_pixels *rp) {
	if (!rp || !rp->data || rp->width <= 0 || rp->height <= 0) return NULL;
	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	if (!buf) {
		free(rp->data);
		rp->data = NULL;
		return NULL;
	}
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, rp->width, rp->height);
	buf->data = rp->data;
	buf->width = rp->width;
	buf->height = rp->height;
	buf->stride = rp->stride;
	rp->data = NULL;
	return &buf->base;
}

#ifdef HAVE_PANGO
static PangoFontDescription *wm_pango_font_px(double px, bool bold) {
	PangoFontDescription *desc = pango_font_description_new();
	pango_font_description_set_family(desc, "Departure Mono, DepartureMono Nerd Font, Noto Color Emoji, emoji, Monospace");
	if (bold) pango_font_description_set_weight(desc, PANGO_WEIGHT_BOLD);
	pango_font_description_set_absolute_size(desc, px * PANGO_SCALE);
	return desc;
}
#endif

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
		const guchar *row = pixels + (size_t)y * (size_t)rowstride;
		uint8_t *drow = argb + (size_t)y * stride;
		for (int x = 0; x < w; x++) {
			const guchar *sp = row + (size_t)x * 4;
			wm_premul_bgra_write(drow + (size_t)x * 4, sp[0], sp[1], sp[2], sp[3]);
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
static struct wlr_buffer *load_png_from_fp_max(FILE *fp, int max_w, int max_h) {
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
	if (width <= 0 || height <= 0) {
		png_destroy_read_struct(&png, &info, NULL);
		return NULL;
	}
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

	int interlace = png_get_interlace_type(png, info);
	png_read_update_info(png, info);

	int out_w = width, out_h = height;
	if (max_w > 0 && max_h > 0 && (width > max_w || height > max_h)) {
		double sx = (double)max_w / (double)width;
		double sy = (double)max_h / (double)height;
		double sc = sx < sy ? sx : sy;
		out_w = (int)llround((double)width * sc);
		out_h = (int)llround((double)height * sc);
		if (out_w < 1) out_w = 1;
		if (out_h < 1) out_h = 1;
	}

	size_t out_stride = (size_t)out_w * 4;
	uint8_t *out_rgba = malloc(out_stride * (size_t)out_h);
	if (!out_rgba) {
		png_destroy_read_struct(&png, &info, NULL);
		return NULL;
	}

	if (interlace == PNG_INTERLACE_NONE && (out_w != width || out_h != height)) {
		uint8_t *row_buf = malloc((size_t)width * 4);
		int *sx_lut = malloc((size_t)out_w * sizeof(*sx_lut));
		if (!row_buf || !sx_lut) {
			free(sx_lut);
			free(row_buf);
			free(out_rgba);
			png_destroy_read_struct(&png, &info, NULL);
			return NULL;
		}
		for (int x = 0; x < out_w; x++) {
			int sx_i = (int)((long long)x * width / out_w);
			if (sx_i >= width) sx_i = width - 1;
			sx_lut[x] = sx_i * 4;
		}
		int next_dy = 0;
		int next_sy = 0;
		for (int y = 0; y < height; y++) {
			png_read_row(png, row_buf, NULL);
			while (next_dy < out_h && y == next_sy) {
				uint8_t *drow = out_rgba + (size_t)next_dy * out_stride;
				for (int x = 0; x < out_w; x++) {
					const uint8_t *sp = row_buf + sx_lut[x];
					wm_premul_bgra_write(drow + (size_t)x * 4, sp[0], sp[1], sp[2], sp[3]);
				}
				next_dy++;
				next_sy = (next_dy < out_h) ? (int)((long long)next_dy * height / out_h) : height;
				if (next_sy >= height) next_sy = height - 1;
			}
		}
		free(sx_lut);
		free(row_buf);
		png_destroy_read_struct(&png, &info, NULL);
	} else if (out_w == width && out_h == height) {
		png_bytep *rows = malloc(sizeof(png_bytep) * (size_t)height);
		if (!rows) {
			free(out_rgba);
			png_destroy_read_struct(&png, &info, NULL);
			return NULL;
		}
		for (int y = 0; y < height; y++) rows[y] = out_rgba + (size_t)y * out_stride;
		png_read_image(png, rows);
		free(rows);
		png_destroy_read_struct(&png, &info, NULL);
		size_t total_px = (size_t)out_w * (size_t)out_h;
		for (size_t i = 0; i < total_px; i++) {
			uint8_t *p = out_rgba + i * 4;
			wm_premul_bgra_write(p, p[0], p[1], p[2], p[3]);
		}
	} else {
		size_t full_stride = (size_t)width * 4;
		uint8_t *full_rgba = malloc(full_stride * (size_t)height);
		png_bytep *rows = malloc(sizeof(png_bytep) * (size_t)height);
		if (!full_rgba || !rows) {
			free(full_rgba);
			free(rows);
			free(out_rgba);
			png_destroy_read_struct(&png, &info, NULL);
			return NULL;
		}
		for (int y = 0; y < height; y++) rows[y] = full_rgba + (size_t)y * full_stride;
		png_read_image(png, rows);
		free(rows);
		png_destroy_read_struct(&png, &info, NULL);
		int *sx_lut = malloc((size_t)out_w * sizeof(*sx_lut));
		if (sx_lut) {
			for (int x = 0; x < out_w; x++) {
				int sx_i = (int)((long long)x * width / out_w);
				if (sx_i >= width) sx_i = width - 1;
				sx_lut[x] = sx_i * 4;
			}
		}
		for (int y = 0; y < out_h; y++) {
			int sy_i = (int)((long long)y * height / out_h);
			if (sy_i >= height) sy_i = height - 1;
			const uint8_t *srow = full_rgba + (size_t)sy_i * full_stride;
			uint8_t *drow = out_rgba + (size_t)y * out_stride;
			for (int x = 0; x < out_w; x++) {
				int off = sx_lut ? sx_lut[x] : ((int)((long long)x * width / out_w < width ? (long long)x * width / out_w : width - 1) * 4);
				const uint8_t *sp = srow + off;
				wm_premul_bgra_write(drow + (size_t)x * 4, sp[0], sp[1], sp[2], sp[3]);
			}
		}
		free(sx_lut);
		free(full_rgba);
	}

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	if (!buf) {
		free(out_rgba);
		return NULL;
	}
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, out_w, out_h);
	buf->data = out_rgba;
	buf->width = out_w;
	buf->height = out_h;
	buf->stride = out_stride;
	return &buf->base;
}

static struct wlr_buffer *load_png_from_fp(FILE *fp) {
	return load_png_from_fp_max(fp, 0, 0);
}

static struct wlr_buffer *load_png_as_wlr_buffer_max(const char *path, int max_w, int max_h) {
	FILE *fp = fopen(path, "rb");
	if (!fp) return NULL;
	struct wlr_buffer *b = load_png_from_fp_max(fp, max_w, max_h);
	fclose(fp);
	return b;
}

static struct wlr_buffer *load_png_as_wlr_buffer(const char *path) {
	return load_png_as_wlr_buffer_max(path, 1920, 1080);
}

static struct wlr_buffer *load_svg_via_rsvg_sized(const char *path, int sz) {
	if (sz < 16) sz = 16;
	if (sz > 256) sz = 256;
	char sz_str[16];
	snprintf(sz_str, sizeof(sz_str), "%d", sz);
	int pipefd[2];
	if (pipe(pipefd) != 0) return NULL;

	pid_t pid = fork();
	if (pid == 0) {
		setpriority(PRIO_PROCESS, 0, 10);
		close(pipefd[0]);
		dup2(pipefd[1], STDOUT_FILENO);
		close(pipefd[1]);
		execlp("rsvg-convert", "rsvg-convert", "-w", sz_str, "-h", sz_str, path, (char *)NULL);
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

static struct wlr_buffer *load_svg_via_rsvg(const char *path) {
	int pipefd[2];
	if (pipe(pipefd) != 0) return NULL;

	pid_t pid = fork();
	if (pid == 0) {
		setpriority(PRIO_PROCESS, 0, 10);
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
	return load_png_as_wlr_buffer_max(path, 64, 64);
#else
	(void)path;
	return NULL;
#endif
}

static struct wlr_buffer *try_load_icon_file_sized(const char *path, int sz) {
	if (access(path, R_OK) != 0) return NULL;
#ifdef HAVE_GDK_PIXBUF
	(void)sz;
	return load_image_via_pixbuf(path);
#elif defined(HAVE_LIBPNG)
	size_t len = strlen(path);
	if (len > 4 && strcasecmp(path + len - 4, ".svg") == 0) {
		return load_svg_via_rsvg_sized(path, sz);
	}
	return load_png_as_wlr_buffer_max(path, sz, sz);
#else
	(void)path;
	(void)sz;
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

typedef struct {
	bool used;
	char key[128];
	struct wm_shared_pixels *sp;
	int width;
	int height;
	size_t stride;
	uint64_t stamp;
} WinAppIconCacheEntry;

#define WIN_APP_ICON_CACHE_MAX_BYTES (8u * 1024u * 1024u)
static WinAppIconCacheEntry win_app_icon_cache[128];
static size_t win_app_icon_cache_bytes = 0;
static uint64_t win_app_icon_stamp = 1;
static pthread_mutex_t win_app_icon_cache_mu = PTHREAD_MUTEX_INITIALIZER;

static struct wm_shared_pixels *win_pixel_buf_promote_shared(struct wlr_buffer *b, int *out_w, int *out_h, size_t *out_stride) {
	if (!b || b->impl != &pixel_buffer_impl) return NULL;
	struct wm_pixel_buffer *pb = wl_container_of(b, pb, base);
	if (!pb->shared) {
		struct wm_shared_pixels *sp = calloc(1, sizeof(*sp));
		if (!sp) return NULL;
		sp->refcount = 1;
		sp->data = pb->data;
		pb->shared = sp;
	}
	__atomic_add_fetch(&pb->shared->refcount, 1, __ATOMIC_RELAXED);
	*out_w = pb->width;
	*out_h = pb->height;
	*out_stride = pb->stride;
	return pb->shared;
}

static struct wlr_buffer *win_app_icon_cache_store(const char *key, struct wlr_buffer *b) {
	if (!key || !key[0]) return b;
	int w = 0, h = 0;
	size_t stride = 0;
	struct wm_shared_pixels *sp = NULL;
	if (b) {
		sp = win_pixel_buf_promote_shared(b, &w, &h, &stride);
		if (!sp) return b;
	}
	pthread_mutex_lock(&win_app_icon_cache_mu);
	int slot = -1;
	uint64_t oldest = UINT64_MAX;
	int oldest_idx = 0;
	size_t new_bytes = (sp && h > 0) ? (stride * (size_t)h) : 0;
	if (new_bytes > WIN_APP_ICON_CACHE_MAX_BYTES) {
		win_shared_pixels_unref(sp);
		pthread_mutex_unlock(&win_app_icon_cache_mu);
		return b;
	}
	for (int i = 0; i < 128; i++) {
		if (win_app_icon_cache[i].used && strcmp(win_app_icon_cache[i].key, key) == 0) {
			size_t old_bytes = (win_app_icon_cache[i].sp && win_app_icon_cache[i].height > 0)
				? (win_app_icon_cache[i].stride * (size_t)win_app_icon_cache[i].height) : 0;
			if (win_app_icon_cache_bytes >= old_bytes) win_app_icon_cache_bytes -= old_bytes;
			else win_app_icon_cache_bytes = 0;
			if (win_app_icon_cache[i].sp) win_shared_pixels_unref(win_app_icon_cache[i].sp);
			win_app_icon_cache[i].sp = sp;
			win_app_icon_cache[i].width = w;
			win_app_icon_cache[i].height = h;
			win_app_icon_cache[i].stride = stride;
			win_app_icon_cache[i].stamp = ++win_app_icon_stamp;
			win_app_icon_cache_bytes += new_bytes;
			while (win_app_icon_cache_bytes > WIN_APP_ICON_CACHE_MAX_BYTES) {
				int ev = -1;
				uint64_t ev_stamp = UINT64_MAX;
				for (int j = 0; j < 128; j++) {
					if (j != i && win_app_icon_cache[j].used && win_app_icon_cache[j].sp && win_app_icon_cache[j].stamp < ev_stamp) {
						ev_stamp = win_app_icon_cache[j].stamp;
						ev = j;
					}
				}
				if (ev < 0) break;
				size_t eb = (win_app_icon_cache[ev].height > 0)
					? (win_app_icon_cache[ev].stride * (size_t)win_app_icon_cache[ev].height) : 0;
				if (win_app_icon_cache_bytes >= eb) win_app_icon_cache_bytes -= eb;
				else win_app_icon_cache_bytes = 0;
				win_shared_pixels_unref(win_app_icon_cache[ev].sp);
				memset(&win_app_icon_cache[ev], 0, sizeof(win_app_icon_cache[ev]));
			}
			pthread_mutex_unlock(&win_app_icon_cache_mu);
			return b;
		}
		if (!win_app_icon_cache[i].used && slot < 0) slot = i;
		if (win_app_icon_cache[i].used && win_app_icon_cache[i].stamp < oldest) {
			oldest = win_app_icon_cache[i].stamp;
			oldest_idx = i;
		}
	}
	if (slot < 0) {
		slot = oldest_idx;
		size_t old_bytes = (win_app_icon_cache[slot].sp && win_app_icon_cache[slot].height > 0)
			? (win_app_icon_cache[slot].stride * (size_t)win_app_icon_cache[slot].height) : 0;
		if (win_app_icon_cache_bytes >= old_bytes) win_app_icon_cache_bytes -= old_bytes;
		else win_app_icon_cache_bytes = 0;
		if (win_app_icon_cache[slot].sp) win_shared_pixels_unref(win_app_icon_cache[slot].sp);
	}
	while (win_app_icon_cache_bytes + new_bytes > WIN_APP_ICON_CACHE_MAX_BYTES) {
		int ev = -1;
		uint64_t ev_stamp = UINT64_MAX;
		for (int j = 0; j < 128; j++) {
			if (j != slot && win_app_icon_cache[j].used && win_app_icon_cache[j].sp && win_app_icon_cache[j].stamp < ev_stamp) {
				ev_stamp = win_app_icon_cache[j].stamp;
				ev = j;
			}
		}
		if (ev < 0) break;
		size_t eb = (win_app_icon_cache[ev].height > 0)
			? (win_app_icon_cache[ev].stride * (size_t)win_app_icon_cache[ev].height) : 0;
		if (win_app_icon_cache_bytes >= eb) win_app_icon_cache_bytes -= eb;
		else win_app_icon_cache_bytes = 0;
		win_shared_pixels_unref(win_app_icon_cache[ev].sp);
		memset(&win_app_icon_cache[ev], 0, sizeof(win_app_icon_cache[ev]));
	}
	win_app_icon_cache[slot].used = true;
	snprintf(win_app_icon_cache[slot].key, sizeof(win_app_icon_cache[slot].key), "%s", key);
	win_app_icon_cache[slot].sp = sp;
	win_app_icon_cache[slot].width = w;
	win_app_icon_cache[slot].height = h;
	win_app_icon_cache[slot].stride = stride;
	win_app_icon_cache[slot].stamp = ++win_app_icon_stamp;
	win_app_icon_cache_bytes += new_bytes;
	pthread_mutex_unlock(&win_app_icon_cache_mu);
	return b;
}

static struct wlr_buffer *load_app_icon_buffer_uncached(const char *app_id);

static struct wlr_buffer *load_app_icon_buffer(const char *app_id) {
	if (!app_id || !app_id[0]) return NULL;
	pthread_mutex_lock(&win_app_icon_cache_mu);
	for (int i = 0; i < 128; i++) {
		if (win_app_icon_cache[i].used && strcmp(win_app_icon_cache[i].key, app_id) == 0) {
			win_app_icon_cache[i].stamp = ++win_app_icon_stamp;
			struct wlr_buffer *cb = win_app_icon_cache[i].sp
				? win_wrap_shared_pixels(win_app_icon_cache[i].sp, win_app_icon_cache[i].width, win_app_icon_cache[i].height, win_app_icon_cache[i].stride)
				: NULL;
			pthread_mutex_unlock(&win_app_icon_cache_mu);
			return cb;
		}
	}
	pthread_mutex_unlock(&win_app_icon_cache_mu);
	struct wlr_buffer *b = load_app_icon_buffer_uncached(app_id);
	return win_app_icon_cache_store(app_id, b);
}

static struct wlr_buffer *load_app_icon_buffer_uncached(const char *app_id) {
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

static struct wlr_buffer *load_papirus_icon_by_names(
	const char *category,
	const char * const *names,
	size_t name_count,
	int icon_sz
) {
	const char *home = getenv("HOME");
	char user_papirus[512] = "";
	char user_papirus_dark[512] = "";
	if (home && home[0]) {
		snprintf(user_papirus, sizeof(user_papirus), "%s/.local/share/icons/Papirus", home);
		snprintf(user_papirus_dark, sizeof(user_papirus_dark), "%s/.local/share/icons/Papirus-Dark", home);
	}
	const char *themes[5] = {
		user_papirus,
		user_papirus_dark,
		"/usr/share/icons/Papirus",
		"/usr/share/icons/Papirus-Dark",
		"/usr/share/icons/Papirus-Light",
	};
	const char *sizes[5] = {"64x64", "48x48", "scalable", "32x32", "128x128"};
	if (icon_sz <= 36) {
		sizes[0] = "32x32"; sizes[1] = "48x48"; sizes[2] = "64x64"; sizes[3] = "scalable"; sizes[4] = "128x128";
	} else if (icon_sz <= 52) {
		sizes[0] = "48x48"; sizes[1] = "64x64"; sizes[2] = "scalable"; sizes[3] = "32x32"; sizes[4] = "128x128";
	}
	const char *exts[2] = {".svg", ".png"};
	char candidate[1024];

	for (size_t n = 0; n < name_count; n++) {
		if (!names[n] || !names[n][0]) continue;
		for (size_t t = 0; t < 5; t++) {
			if (!themes[t][0]) continue;
			for (size_t s = 0; s < 5; s++) {
				for (size_t e = 0; e < 2; e++) {
					snprintf(candidate, sizeof(candidate), "%s/%s/%s/%s%s",
						themes[t], sizes[s], category, names[n], exts[e]);
					struct wlr_buffer *b = try_load_icon_file_sized(candidate, icon_sz);
					if (b) return b;
				}
			}
		}
	}
	return NULL;
}

static void desktop_md5_hex(const char *msg, char out_hex[33]) {
	static const uint32_t k[64] = {
		0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
		0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
		0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
		0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
		0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
		0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
		0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
		0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391
	};
	static const uint32_t r[64] = {
		7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
		5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
		4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
		6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21
	};
	size_t mlen = strlen(msg);
	size_t new_len = (((mlen + 8) / 64) + 1) * 64;
	uint8_t *buf = calloc(1, new_len);
	if (!buf) { out_hex[0] = '\0'; return; }
	memcpy(buf, msg, mlen);
	buf[mlen] = 0x80;
	uint64_t bits = (uint64_t)mlen * 8;
	memcpy(buf + new_len - 8, &bits, 8);
	uint32_t h0 = 0x67452301, h1 = 0xefcdab89, h2 = 0x98badcfe, h3 = 0x10325476;
	for (size_t off = 0; off < new_len; off += 64) {
		uint32_t w[16];
		memcpy(w, buf + off, 64);
		uint32_t a = h0, b = h1, c = h2, d = h3;
		for (int i = 0; i < 64; i++) {
			uint32_t f, g;
			if (i < 16) { f = (b & c) | ((~b) & d); g = (uint32_t)i; }
			else if (i < 32) { f = (d & b) | ((~d) & c); g = (uint32_t)((5 * i + 1) % 16); }
			else if (i < 48) { f = b ^ c ^ d; g = (uint32_t)((3 * i + 5) % 16); }
			else { f = c ^ (b | (~d)); g = (uint32_t)((7 * i) % 16); }
			uint32_t tmp = d;
			d = c; c = b;
			uint32_t x = a + f + k[i] + w[g];
			b = b + ((x << r[i]) | (x >> (32 - r[i])));
			a = tmp;
		}
		h0 += a; h1 += b; h2 += c; h3 += d;
	}
	free(buf);
	uint8_t digest[16];
	memcpy(digest, &h0, 4); memcpy(digest + 4, &h1, 4);
	memcpy(digest + 8, &h2, 4); memcpy(digest + 12, &h3, 4);
	static const char hx[] = "0123456789abcdef";
	for (int i = 0; i < 16; i++) {
		out_hex[i * 2] = hx[(digest[i] >> 4) & 0xf];
		out_hex[i * 2 + 1] = hx[digest[i] & 0xf];
	}
	out_hex[32] = '\0';
}

static void desktop_build_file_uri(const char *path, char *out, size_t out_sz) {
	static const char hx[] = "0123456789ABCDEF";
	size_t j = (size_t)snprintf(out, out_sz, "file://");
	for (size_t i = 0; path[i] && j + 4 < out_sz; i++) {
		unsigned char c = (unsigned char)path[i];
		if (isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
			out[j++] = (char)c;
		} else {
			out[j++] = '%';
			out[j++] = hx[(c >> 4) & 0xf];
			out[j++] = hx[c & 0xf];
		}
	}
	out[j] = '\0';
}

static const char *desktop_guess_mime(const char *name) {
	const char *dot = name ? strrchr(name, '.') : NULL;
	if (!dot || !dot[1]) return NULL;
	const char *ext = dot + 1;
	if (strcasecmp(ext, "png") == 0) return "image/png";
	if (strcasecmp(ext, "jpg") == 0 || strcasecmp(ext, "jpeg") == 0) return "image/jpeg";
	if (strcasecmp(ext, "webp") == 0) return "image/webp";
	if (strcasecmp(ext, "gif") == 0) return "image/gif";
	if (strcasecmp(ext, "bmp") == 0) return "image/bmp";
	if (strcasecmp(ext, "svg") == 0) return "image/svg+xml";
	if (strcasecmp(ext, "mp4") == 0) return "video/mp4";
	if (strcasecmp(ext, "mkv") == 0) return "video/x-matroska";
	if (strcasecmp(ext, "webm") == 0) return "video/webm";
	if (strcasecmp(ext, "avi") == 0) return "video/x-msvideo";
	if (strcasecmp(ext, "mov") == 0) return "video/quicktime";
	if (strcasecmp(ext, "pdf") == 0) return "application/pdf";
	return NULL;
}

static void desktop_request_tumbler(const char *uri, const char *mime) {
	if (!uri || !mime) return;
	pid_t pid = fork();
	if (pid == 0) {
		setpriority(PRIO_PROCESS, 0, 0);
		if (fork() != 0) _exit(0);
		int devnull = open("/dev/null", O_RDWR);
		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDOUT_FILENO);
			dup2(devnull, STDERR_FILENO);
			close(devnull);
		}
		char arg_uri[1200], arg_mime[128];
		snprintf(arg_uri, sizeof(arg_uri), "array:string:%s", uri);
		snprintf(arg_mime, sizeof(arg_mime), "array:string:%s", mime);
		execlp("dbus-send", "dbus-send", "--session", "--type=method_call",
		       "--dest=org.freedesktop.thumbnails.Thumbnailer1",
		       "/org/freedesktop/thumbnails/Thumbnailer1",
		       "org.freedesktop.thumbnails.Thumbnailer1.Queue",
		       arg_uri, arg_mime, "string:large", "string:default", "uint32:0",
		       (char *)NULL);
		_exit(127);
	} else if (pid > 0) {
		waitpid(pid, NULL, 0);
	}
}

static struct wlr_buffer *desktop_try_tumbler_thumb(
	struct wm_server *server,
	const char *name,
	const char *full_path,
	int icon_sz
) {
	if (!full_path || full_path[0] != '/') return NULL;
	const char *mime = desktop_guess_mime(name);
	if (!mime) return NULL;
	char uri[1100];
	desktop_build_file_uri(full_path, uri, sizeof(uri));
	char md5[33];
	desktop_md5_hex(uri, md5);
	if (!md5[0]) return NULL;
	const char *home = getenv("HOME");
	if (home && home[0]) {
		const char *sub[4] = {
			".cache/thumbnails/large",
			".cache/thumbnails/normal",
			".thumbnails/large",
			".thumbnails/normal"
		};
		char tpath[1024];
		for (int i = 0; i < 4; i++) {
			snprintf(tpath, sizeof(tpath), "%s/%s/%s.png", home, sub[i], md5);
			struct wlr_buffer *b = try_load_icon_file_sized(tpath, icon_sz);
			if (b) return b;
		}
	}
	desktop_request_tumbler(uri, mime);
	if (server) server->desktop_thumb_pending = true;
	const char *dot = name ? strrchr(name, '.') : NULL;
	if (dot && strcasecmp(dot + 1, "png") == 0) {
		return try_load_icon_file_sized(full_path, icon_sz);
	}
	return NULL;
}

static struct wlr_buffer *load_papirus_desktop_icon(
	const char *name,
	const char *full_path,
	bool is_dir,
	int icon_sz
) {
	if (full_path && strncmp(full_path, "__TRASH__", 9) == 0) {
		if (strcmp(full_path, "__TRASH__FULL") == 0) {
			const char *t_names[] = {"user-trash-full", "user-trash"};
			return load_papirus_icon_by_names("places", t_names, 2, icon_sz);
		}
		const char *t_names[] = {"user-trash"};
		return load_papirus_icon_by_names("places", t_names, 1, icon_sz);
	}
	if (is_dir) {
		const char *dir_names[] = {"folder", "inode-directory"};
		return load_papirus_icon_by_names("places", dir_names, 2, icon_sz);
	}

	const char *dot = name ? strrchr(name, '.') : NULL;
	if (dot && strcasecmp(dot, ".desktop") == 0 && full_path && full_path[0]) {
		char dicon[256] = "";
		if (extract_icon_from_desktop(full_path, "", dicon, sizeof(dicon), false)) {
			if (dicon[0] == '/') {
				struct wlr_buffer *b = try_load_icon_file_sized(dicon, icon_sz);
				if (b) return b;
			} else {
				const char *app_names[] = {dicon};
				struct wlr_buffer *b = load_papirus_icon_by_names("apps", app_names, 1, icon_sz);
				if (b) return b;
				b = load_app_icon_buffer(dicon);
				if (b) return b;
			}
		}
	}

	const char *cands[6] = {NULL, NULL, NULL, NULL, NULL, NULL};
	size_t cc = 0;
	if (dot && dot[1]) {
		const char *ext = dot + 1;
		if (strcasecmp(ext, "png") == 0 || strcasecmp(ext, "jpg") == 0 ||
		    strcasecmp(ext, "jpeg") == 0 || strcasecmp(ext, "webp") == 0 ||
		    strcasecmp(ext, "gif") == 0 || strcasecmp(ext, "bmp") == 0 ||
		    strcasecmp(ext, "svg") == 0 || strcasecmp(ext, "ico") == 0) {
			cands[cc++] = "image-x-generic";
		} else if (strcasecmp(ext, "mp4") == 0 || strcasecmp(ext, "mkv") == 0 ||
		           strcasecmp(ext, "webm") == 0 || strcasecmp(ext, "avi") == 0 ||
		           strcasecmp(ext, "mov") == 0) {
			cands[cc++] = "video-x-generic";
		} else if (strcasecmp(ext, "mp3") == 0 || strcasecmp(ext, "wav") == 0 ||
		           strcasecmp(ext, "flac") == 0 || strcasecmp(ext, "ogg") == 0 ||
		           strcasecmp(ext, "opus") == 0 || strcasecmp(ext, "m4a") == 0) {
			cands[cc++] = "audio-x-generic";
		} else if (strcasecmp(ext, "pdf") == 0) {
			cands[cc++] = "application-pdf";
		} else if (strcasecmp(ext, "zip") == 0 || strcasecmp(ext, "tar") == 0 ||
		           strcasecmp(ext, "gz") == 0 || strcasecmp(ext, "xz") == 0 ||
		           strcasecmp(ext, "bz2") == 0 || strcasecmp(ext, "7z") == 0 ||
		           strcasecmp(ext, "rar") == 0 || strcasecmp(ext, "zst") == 0) {
			cands[cc++] = "application-x-archive";
			cands[cc++] = "package-x-generic";
		} else if (strcasecmp(ext, "c") == 0 || strcasecmp(ext, "h") == 0) {
			cands[cc++] = "text-x-csrc";
			cands[cc++] = "text-x-script";
		} else if (strcasecmp(ext, "cpp") == 0 || strcasecmp(ext, "hpp") == 0) {
			cands[cc++] = "text-x-c++src";
			cands[cc++] = "text-x-script";
		} else if (strcasecmp(ext, "py") == 0) {
			cands[cc++] = "text-x-python";
			cands[cc++] = "text-x-script";
		} else if (strcasecmp(ext, "sh") == 0) {
			cands[cc++] = "application-x-shellscript";
			cands[cc++] = "text-x-script";
		} else if (strcasecmp(ext, "js") == 0 || strcasecmp(ext, "ts") == 0) {
			cands[cc++] = "application-javascript";
			cands[cc++] = "text-x-script";
		} else if (strcasecmp(ext, "json") == 0) {
			cands[cc++] = "application-json";
		} else if (strcasecmp(ext, "html") == 0 || strcasecmp(ext, "htm") == 0) {
			cands[cc++] = "text-html";
		} else if (strcasecmp(ext, "md") == 0) {
			cands[cc++] = "text-x-markdown";
			cands[cc++] = "text-plain";
		} else if (strcasecmp(ext, "txt") == 0 || strcasecmp(ext, "log") == 0 ||
		           strcasecmp(ext, "ini") == 0 || strcasecmp(ext, "conf") == 0 ||
		           strcasecmp(ext, "cfg") == 0) {
			cands[cc++] = "text-plain";
		} else if (strcasecmp(ext, "doc") == 0 || strcasecmp(ext, "docx") == 0 ||
		           strcasecmp(ext, "odt") == 0 || strcasecmp(ext, "rtf") == 0) {
			cands[cc++] = "x-office-document";
			cands[cc++] = "application-msword";
		} else if (strcasecmp(ext, "xls") == 0 || strcasecmp(ext, "xlsx") == 0 ||
		           strcasecmp(ext, "ods") == 0 || strcasecmp(ext, "csv") == 0) {
			cands[cc++] = "x-office-spreadsheet";
		} else if (strcasecmp(ext, "ppt") == 0 || strcasecmp(ext, "pptx") == 0 ||
		           strcasecmp(ext, "odp") == 0) {
			cands[cc++] = "x-office-presentation";
		} else if (strcasecmp(ext, "AppImage") == 0 || strcasecmp(ext, "exe") == 0 ||
		           strcasecmp(ext, "bin") == 0) {
			cands[cc++] = "application-x-executable";
		}
	}
	cands[cc++] = "text-x-generic";
	cands[cc++] = "application-octet-stream";
	cands[cc++] = "unknown";
	return load_papirus_icon_by_names("mimetypes", cands, cc, icon_sz);
}

static void init_default_animations(struct wm_animations_cfg *a) {
	a->screenshot_ui_open = (struct wm_anim_spec){
		.kind = ANIM_EASE_OUT_QUAD, .duration_ms = 100
	};
	a->workspace_switch = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 1520, .epsilon = 0.0005
	};
	a->window_open = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 1520, .epsilon = 0.0005
	};
	a->window_close = (struct wm_anim_spec){
		.kind = ANIM_EASE_OUT_QUAD, .duration_ms = 90
	};
	a->horizontal_view_movement = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 1520, .epsilon = 0.0005
	};
	a->window_movement = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 1520, .epsilon = 0.0005
	};
	a->window_resize = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.90, .stiffness = 2800, .epsilon = 0.0005
	};
	a->config_notification_open_close = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 1520, .epsilon = 0.001
	};
	a->overview_open_close = (struct wm_anim_spec){
		.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 1520, .epsilon = 0.0005
	};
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
		{WLR_MODIFIER_SHIFT, true, XKB_KEY_f, ACT_TOGGLE_WINDOW_FLOATING, ""},
		{0, true, XKB_KEY_m, ACT_MINIMIZE, ""},
		{0, true, XKB_KEY_w, ACT_WS_UP, ""},
		{0, true, XKB_KEY_s, ACT_WS_DOWN, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_w, ACT_MOVE_WS_UP, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_s, ACT_MOVE_WS_DOWN, ""},
		{0, true, XKB_KEY_e, ACT_TOGGLE_TILING, ""},
		{WLR_MODIFIER_SHIFT, true, XKB_KEY_e, ACT_TOGGLE_MINIMIZED_MENU, ""},
		{0, true, XKB_KEY_x, ACT_COL_WIDTH_DEC, ""},
		{0, true, XKB_KEY_c, ACT_COL_WIDTH_INC, ""},
		{0, true, XKB_KEY_1, ACT_FOCUS_MONITOR_LEFT, ""},
		{0, true, XKB_KEY_2, ACT_FOCUS_MONITOR_RIGHT, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_1, ACT_MOVE_MONITOR_LEFT, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_2, ACT_MOVE_MONITOR_RIGHT, ""},
		{0, true, XKB_KEY_3, ACT_COL_WIDTH_FULL, ""},
		{0, true, XKB_KEY_z, ACT_CENTER_WINDOW, ""},
		{0, true, XKB_KEY_b, ACT_TOGGLE_CC, ""},
		{0, true, XKB_KEY_a, ACT_FOCUS_COL_LEFT, ""},
		{0, true, XKB_KEY_d, ACT_FOCUS_COL_RIGHT, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_a, ACT_MOVE_COL_LEFT, ""},
		{WLR_MODIFIER_CTRL, true, XKB_KEY_d, ACT_MOVE_COL_RIGHT, ""},
		{0, true, XKB_KEY_v, ACT_TOGGLE_LAUNCHER, ""},
		{0, true, XKB_KEY_Tab, ACT_TOGGLE_OVERVIEW, ""},
		{WLR_MODIFIER_SHIFT, true, XKB_KEY_i, ACT_TOGGLE_DESKTOP_ICONS, ""},
		{0, true, XKB_KEY_equal, ACT_DESKTOP_ICON_SIZE_INC, ""},
		{0, true, XKB_KEY_minus, ACT_DESKTOP_ICON_SIZE_DEC, ""},
		{WLR_MODIFIER_ALT, false, XKB_KEY_1, ACT_SCREENSHOT, ""},
		{0, false, XKB_KEY_Print, ACT_SCREENSHOT_FULL, ""},
		{WLR_MODIFIER_ALT, false, XKB_KEY_4, ACT_COLOR_PICKER, ""},
		{WLR_MODIFIER_ALT, false, XKB_KEY_Tab, ACT_NEXT_WINDOW, ""},
		{WLR_MODIFIER_ALT | WLR_MODIFIER_SHIFT, false, XKB_KEY_Tab, ACT_PREV_WINDOW, ""},
		{0, true, XKB_KEY_space, ACT_SWITCH_LAYOUT, ""},
		{0, true, XKB_KEY_r, ACT_RELOAD, ""},
		{WLR_MODIFIER_ALT, false, XKB_KEY_space, ACT_POWER_MENU, ""},
		{0, true, XKB_KEY_l, ACT_LOCK_SCREEN, ""},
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

static bool next_rule_token(char **cursor, char *out, size_t out_sz) {
	if (!cursor || !*cursor || !out || out_sz == 0) return false;
	char *p = *cursor;
	while (*p == ' ' || *p == '\t') p++;
	if (*p == '\0') {
		*cursor = p;
		return false;
	}
	size_t len = 0;
	char quote = 0;
	while (*p != '\0') {
		if (!quote && (*p == ' ' || *p == '\t')) break;
		if (!quote && (*p == '"' || *p == '\'')) {
			quote = *p++;
			continue;
		}
		if (quote && *p == quote) {
			quote = 0;
			p++;
			continue;
		}
		if (quote && *p == '\\' && (p[1] == quote || p[1] == '\\')) {
			p++;
		}
		if (len + 1 < out_sz) out[len++] = *p;
		p++;
	}
	out[len] = '\0';
	*cursor = p;
	return true;
}

static bool wm_wildcard_match(const char *pattern, const char *str) {
	if (!pattern || !pattern[0]) return true;
	if (!str) str = "";
	if (!strchr(pattern, '*') && !strchr(pattern, '?')) {
		return str[0] != '\0' && strcasestr(str, pattern) != NULL;
	}
	const char *p = pattern;
	const char *s = str;
	const char *star = NULL;
	const char *ss = NULL;
	while (*s) {
		if (*p == '*') {
			star = p++;
			ss = s;
		} else if (*p == '?' || tolower((unsigned char)*p) == tolower((unsigned char)*s)) {
			p++;
			s++;
		} else if (star) {
			p = star + 1;
			s = ++ss;
		} else {
			return false;
		}
	}
	while (*p == '*') p++;
	return *p == '\0';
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
		"default_proportion = 0.6\n"
		"titlebar_h = 0\n"
		"corner_radius = 7\n"
		"accent_color = #db6d6d80\n"
		"border_color = #db6d6d80\n"
		"inactive_border_color = #dbaba2\n"
		"canvas_color = #3c3835\n"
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
		"# lock_wallpaper = ~/Pictures/lock.png\n"
    "# Add 'bar' in the end of output define to enable bar\n"
		"# output.HDMI-A-1 = 1920x1080@60 1.0 normal\n"
		"# wallpaper.HDMI-A-1 = ~/Pictures/wall_hdmi.png\n"
		"\n"
		"[autostart]\n"
		"# exec = l-term\n"
		"\n"
		"[binds]\n"
		"Return = spawn:l-term\n"
		"# p = es: grim -g (slurp) - | wl-copy\n"
		"q = close\n"
		"f = maximize\n"
		"Mod+Shift+f = toggle_window_floating\n"
		"m = minimize\n"
		"w = focus_workspace_up\n"
		"s = focus_workspace_down\n"
		"Mod+Ctrl+w = move_window_workspace_up\n"
		"Mod+Ctrl+s = move_window_workspace_down\n"
		"e = toggle_tiling\n"
		"Mod+Shift+e = toggle_minimized_menu\n"
		"x = col_width_dec\n"
		"c = col_width_inc\n"
		"1 = focus_monitor_left\n"
		"2 = focus_monitor_right\n"
		"Mod+Ctrl+1 = move_monitor_left\n"
		"Mod+Ctrl+2 = move_monitor_right\n"
		"3 = col_width_full\n"
		"z = center_window\n"
		"b = toggle_control_center\n"
		"a = focus_column_left\n"
		"d = focus_column_right\n"
		"Mod+Ctrl+a = move_column_left\n"
		"Mod+Ctrl+d = move_column_right\n"
		"v = toggle_launcher\n"
		"Tab = toggle_overview\n"
		"Shift+i = toggle_desktop_icons\n"
		"equal = desktop_icon_size_inc\n"
		"minus = desktop_icon_size_dec\n"
		"Mod+Shift+c = desktop_copy\n"
		"Mod+Shift+x = desktop_cut\n"
		"Mod+Shift+v = desktop_paste\n"
		"Mod+Delete = desktop_delete\n"
		"Mod+F2 = desktop_rename\n"
		"Mod+Shift+n = desktop_new_folder\n"
		"Mod+Shift+d = show_desktop\n"
		"Mod+Alt+n = desktop_new_file\n"
		"Alt+1 = screenshot\n"
		"Print = screenshot_full\n"
		"Alt+4 = color_picker\n"
		"Alt+Tab = next_window\n"
		"Alt+Shift+Tab = previous_window\n"
		"space = switch_layout\n"
		"Alt+space = power_menu\n"
		"l = lock_screen\n"
		"\n[control_center]\n"
		"width = 360\n"
		"height = 420\n"
		"warm_temp = 4500\n"
		"dnd = false\n"
		"notif_timeout = 5000\n"
		"\n[window_rules]\n"
		"# rule = app_id:l-term proportion=0.5\n"
		"# rule = title:\"*Mozilla Firefox*\" proportion=0.8\n"
		"# rule = app_id:mpv float\n"
		"r = reload\n"
		"\n[desktop]\n"
		"desktop_folder = ~/Desktop\n"
		"desktop_icon_size = 48\n"
		"desktop_icons = true\n"
		"desktop_grid = true\n"
		"desktop_trash = false\n"
		"\n[lock]\n"
		"# wallpaper = ~/Pictures/lock.png\n"
	);
	fclose(f);
}

static bool is_desktop_file_action(enum bind_action act) {
	switch (act) {
	case ACT_DESKTOP_COPY:
	case ACT_DESKTOP_CUT:
	case ACT_DESKTOP_PASTE:
	case ACT_DESKTOP_DELETE:
	case ACT_DESKTOP_RENAME:
	case ACT_DESKTOP_NEW_FOLDER:
	case ACT_DESKTOP_NEW_FILE:
		return true;
	default:
		return false;
	}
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
	bool no_mod = false;

	char *tok = buf;
	while (tok && *tok) {
		char *plus = strchr(tok, '+');
		if (plus) {
			*plus = '\0';
			char *part = trim_str(tok);
			if (strcasecmp(part, "mod") == 0) *out_uses_mod = true;
			else if (strcasecmp(part, "none") == 0) no_mod = true;
			else if (strcasecmp(part, "ctrl") == 0 || strcasecmp(part, "control") == 0)
				*out_mods |= WLR_MODIFIER_CTRL;
			else if (strcasecmp(part, "shift") == 0) *out_mods |= WLR_MODIFIER_SHIFT;
			else if (strcasecmp(part, "alt") == 0) *out_mods |= WLR_MODIFIER_ALT;
			else if (strcasecmp(part, "super") == 0) *out_mods |= WLR_MODIFIER_LOGO;
			tok = plus + 1;
		} else {
			char *part = trim_str(tok);
			if ((strcasecmp(part, "Print") == 0 || strncasecmp(part, "XF86", 4) == 0) && *out_mods == 0 && !*out_uses_mod) {
				no_mod = true;
			}
			if (!no_mod && !*out_uses_mod && (*out_mods & (WLR_MODIFIER_LOGO | WLR_MODIFIER_ALT)) == 0) {
				*out_uses_mod = true;
			}
			*out_sym = xkb_keysym_from_name(part, XKB_KEYSYM_CASE_INSENSITIVE);
			break;
		}
	}
	return *out_sym != XKB_KEY_NoSymbol;
}

static void ensure_config_defaults(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) return;
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	if (sz < 0 || sz > 262144) { fclose(f); return; }
	fseek(f, 0, SEEK_SET);
	char *content = malloc((size_t)sz + 1);
	if (!content) { fclose(f); return; }
	size_t nread = fread(content, 1, (size_t)sz, f);
	content[nread] = '\0';
	fclose(f);

	bool need_ss_full = (strstr(content, "screenshot_full") == NULL);
	bool need_cp = (strstr(content, "color_picker") == NULL);
	bool need_cc = (strstr(content, "[control_center]") == NULL);
	bool need_desk_sec = (strstr(content, "[desktop]") == NULL);
	bool need_desk_folder = (strstr(content, "desktop_folder") == NULL);
	bool need_desk_size = (strstr(content, "desktop_icon_size") == NULL);
	bool need_desk_grid = (strstr(content, "desktop_grid") == NULL);
	bool need_desk_trash = (strstr(content, "desktop_trash") == NULL);
	bool need_desk_toggle = (strstr(content, "toggle_desktop_icons") == NULL);
	bool need_desk_inc = (strstr(content, "desktop_icon_size_inc") == NULL);
	bool need_desk_dec = (strstr(content, "desktop_icon_size_dec") == NULL);
	bool need_desk_copy = (strstr(content, "desktop_copy") == NULL);
	bool need_desk_cut = (strstr(content, "desktop_cut") == NULL);
	bool need_desk_paste = (strstr(content, "desktop_paste") == NULL);
	bool need_desk_del = (strstr(content, "desktop_delete") == NULL);
	bool need_desk_ren = (strstr(content, "desktop_rename") == NULL);
	bool need_desk_newf = (strstr(content, "desktop_new_folder") == NULL);
	bool need_show_desk = (strstr(content, "show_desktop") == NULL);
	bool need_desk_newfile = (strstr(content, "desktop_new_file") == NULL);
	if (!need_ss_full && !need_cp && !need_cc && !need_desk_sec &&
	    !need_desk_folder && !need_desk_size && !need_desk_grid &&
	    !need_desk_toggle && !need_desk_inc && !need_desk_dec &&
	    !need_desk_copy && !need_desk_cut && !need_desk_paste &&
	    !need_desk_del && !need_desk_ren && !need_desk_newf &&
	    !need_show_desk && !need_desk_newfile) {
		free(content);
		return;
	}

	char binds_add[1024] = "";
	if (need_ss_full) strcat(binds_add, "Print = screenshot_full\n");
	if (need_cp) strcat(binds_add, "Alt+4 = color_picker\n");
	if (need_desk_toggle) strcat(binds_add, "Shift+i = toggle_desktop_icons\n");
	if (need_desk_inc) strcat(binds_add, "equal = desktop_icon_size_inc\n");
	if (need_desk_dec) strcat(binds_add, "minus = desktop_icon_size_dec\n");
	if (need_desk_copy) strcat(binds_add, "Mod+Shift+c = desktop_copy\n");
	if (need_desk_cut) strcat(binds_add, "Mod+Shift+x = desktop_cut\n");
	if (need_desk_paste) strcat(binds_add, "Mod+Shift+v = desktop_paste\n");
	if (need_desk_del) strcat(binds_add, "Mod+Delete = desktop_delete\n");
	if (need_desk_ren) strcat(binds_add, "Mod+F2 = desktop_rename\n");
	if (need_desk_newf) strcat(binds_add, "Mod+Shift+n = desktop_new_folder\n");
	if (need_show_desk) strcat(binds_add, "Mod+Shift+d = show_desktop\n");
	if (need_desk_newfile) strcat(binds_add, "Mod+Alt+n = desktop_new_file\n");

	FILE *wf = fopen(path, "w");
	if (!wf) { free(content); return; }
	char *binds_sec = strstr(content, "[binds]");
	if (binds_sec && binds_add[0]) {
		char *next_sec = strstr(binds_sec + 7, "\n[");
		if (next_sec) {
			size_t head_len = (size_t)(next_sec - content) + 1;
			fwrite(content, 1, head_len, wf);
			fputs(binds_add, wf);
			fputs(next_sec + 1, wf);
		} else {
			fwrite(content, 1, nread, wf);
			if (nread > 0 && content[nread - 1] != '\n') fputc('\n', wf);
			fputs(binds_add, wf);
		}
	} else {
		fwrite(content, 1, nread, wf);
		if (nread > 0 && content[nread - 1] != '\n') fputc('\n', wf);
		if (binds_add[0]) {
			fputs("\n[binds]\n", wf);
			fputs(binds_add, wf);
		}
	}
	if (need_cc) {
		fputs("\n[control_center]\nwidth = 360\nheight = 420\nwarm_temp = 4500\ndnd = false\nnotif_timeout = 5000\n", wf);
	}
	if (need_desk_sec) {
		fputs("\n[desktop]\n", wf);
		if (need_desk_folder) fputs("desktop_folder = ~/Desktop\n", wf);
		if (need_desk_size) fputs("desktop_icon_size = 48\n", wf);
		fputs("desktop_icons = true\n", wf);
		if (need_desk_grid) fputs("desktop_grid = true\n", wf);
		if (need_desk_trash) fputs("desktop_trash = false\n", wf);
	} else if (need_desk_folder || need_desk_size || need_desk_grid || need_desk_trash) {
		fputs("\n# desktop defaults\n", wf);
		if (need_desk_folder) fputs("desktop_folder = ~/Desktop\n", wf);
		if (need_desk_size) fputs("desktop_icon_size = 48\n", wf);
		if (need_desk_grid) fputs("desktop_grid = true\n", wf);
		if (need_desk_trash) fputs("desktop_trash = false\n", wf);
	}
	fclose(wf);
	free(content);
}

static void load_config(struct wm_server *server) {
	struct wm_config *cfg = &server->cfg;
	memset(cfg, 0, sizeof(*cfg));
	cfg->mod_mask = WLR_MODIFIER_LOGO;
	cfg->test_mod_mask = WLR_MODIFIER_ALT;
	snprintf(cfg->renderer, sizeof(cfg->renderer), "auto");
	cfg->border_px = DEFAULT_BORDER_PX;
	cfg->default_proportion = 0.6f;
	cfg->titlebar_h = DEFAULT_TITLEBAR_H;
	cfg->corner_radius = 7;
	parse_hex_color("#db6d6d80", cfg->accent_color, 1.0f);
	cfg->has_border_color = true;
	parse_hex_color("#db6d6d80", cfg->border_color, 1.0f);
	parse_hex_color("#dbaba2", cfg->inactive_border_color, 1.0f);
	parse_hex_color("#3C3835", cfg->canvas_color, 1.0f);
	cfg->color_temp = 6500;
	cfg->repeat_rate = 25;
	cfg->repeat_delay = 600;
	cfg->output_scale = 1.0f;
	cfg->output_transform = WL_OUTPUT_TRANSFORM_NORMAL;
	cfg->cc_w = 360;
	cfg->cc_h = 420;
	cfg->cc_warm_temp = 4500;
	cfg->cc_dnd = false;
	cfg->cc_notif_timeout = 5000;
	snprintf(cfg->desktop_folder, sizeof(cfg->desktop_folder), "~/Desktop");
	cfg->desktop_icon_size = 48;
	cfg->desktop_icons_enabled = true;
	cfg->desktop_grid = true;
	cfg->desktop_trash = false;
	init_default_animations(&cfg->anims);
	add_default_binds(cfg);
	bool is_default_bind[MAX_BINDS] = {0};
	for (int bi = 0; bi < cfg->bind_count && bi < MAX_BINDS; bi++) {
		is_default_bind[bi] = true;
	}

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

	if (access(path, F_OK) == 0) {
		ensure_config_defaults(path);
	}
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
	while (fgets(line, sizeof(line), f)) {
		char *p = trim_str(line);
		if (*p == '\0' || *p == '#' || *p == ';') continue;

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
			} else if (strcasecmp(key, "default_proportion") == 0 || strcasecmp(key, "proportion") == 0) {
				float p = strtof(val, NULL);
				if (p >= 0.05f && p <= 1.0f) cfg->default_proportion = p;
			} else if (strcasecmp(key, "titlebar_h") == 0) {
				int v = atoi(val);
				if (v >= 0 && v <= 48) cfg->titlebar_h = v;
			} else if (strcasecmp(key, "corner_radius") == 0) {
				int v = atoi(val);
				if (v >= 0 && v <= 24) cfg->corner_radius = v;
			} else if (strcasecmp(key, "blur_wallpaper") == 0) {
				cfg->blur_wallpaper = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
			} else if (strcasecmp(key, "desktop_folder") == 0) {
				snprintf(cfg->desktop_folder, sizeof(cfg->desktop_folder), "%s", val);
			} else if (strcasecmp(key, "desktop_icon_size") == 0) {
				int sz = atoi(val);
				if (sz >= 24 && sz <= 128) cfg->desktop_icon_size = sz;
			} else if (strcasecmp(key, "desktop_icons") == 0) {
				cfg->desktop_icons_enabled = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
			} else if (strcasecmp(key, "desktop_grid") == 0) {
				cfg->desktop_grid = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
			} else if (strcasecmp(key, "desktop_trash") == 0) {
				cfg->desktop_trash = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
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
				if (rr >= 1 && rr <= 1000) cfg->repeat_rate = rr;
			} else if (strcasecmp(key, "repeat_delay") == 0) {
				int rd = atoi(val);
				if (rd >= 0 && rd <= 5000) cfg->repeat_delay = rd;
			}
		} else if (strcasecmp(section, "display") == 0) {
			if (strcasecmp(key, "wallpaper") == 0) {
				snprintf(cfg->wallpaper, sizeof(cfg->wallpaper), "%s", val);
			} else if (strcasecmp(key, "lock_wallpaper") == 0) {
				snprintf(cfg->lock_wallpaper, sizeof(cfg->lock_wallpaper), "%s", val);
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
			} else if (strncmp(key, "output.", 7) == 0) {
				const char *oname = key + 7;
				struct wm_output_cfg *oc = NULL;
				for (int oi = 0; oi < cfg->output_cfg_count; oi++) {
					if (strcmp(cfg->output_cfgs[oi].name, oname) == 0) {
						oc = &cfg->output_cfgs[oi];
						break;
					}
				}
				if (!oc) {
					if (cfg->output_cfg_count >= MAX_OUTPUT_CFGS) continue;
					oc = &cfg->output_cfgs[cfg->output_cfg_count++];
					snprintf(oc->name, sizeof(oc->name), "%s", oname);
				}
				oc->scale = 1.0f;
				oc->transform = WL_OUTPUT_TRANSFORM_NORMAL;
				char mode_str[64] = "", tr_str[32] = "normal", flag_str[16] = "";
				float sc = 1.0f;
				sscanf(val, "%63s %f %31s %15s", mode_str, &sc, tr_str, flag_str);
				if (strcasecmp(flag_str, "b") == 0 || strcasecmp(flag_str, "bar") == 0) oc->bar = true;
				if (strcasecmp(tr_str, "b") == 0 || strcasecmp(tr_str, "bar") == 0) {
					oc->bar = true;
					snprintf(tr_str, sizeof(tr_str), "normal");
				}
				int w = 0, h = 0, hz = 0;
				if (sscanf(mode_str, "%dx%d@%d", &w, &h, &hz) >= 2) {
					oc->w = w;
					oc->h = h;
					oc->refresh_mhz = hz > 0 ? hz * 1000 : 0;
				}
				if (sc > 0.25f && sc <= 4.0f) oc->scale = sc;
				oc->transform = parse_transform(tr_str);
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
				cfg->output_bar = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0 || strcasecmp(val, "b") == 0 || strcasecmp(val, "bar") == 0);
			}
		} else if (strcasecmp(section, "desktop") == 0) {
			if (strcasecmp(key, "desktop_folder") == 0 || strcasecmp(key, "folder") == 0) {
				snprintf(cfg->desktop_folder, sizeof(cfg->desktop_folder), "%s", val);
			} else if (strcasecmp(key, "desktop_icon_size") == 0 || strcasecmp(key, "icon_size") == 0) {
				int sz = atoi(val);
				if (sz >= 24 && sz <= 128) cfg->desktop_icon_size = sz;
			} else if (strcasecmp(key, "desktop_icons") == 0 || strcasecmp(key, "enabled") == 0) {
				cfg->desktop_icons_enabled = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
			} else if (strcasecmp(key, "desktop_grid") == 0 || strcasecmp(key, "grid") == 0) {
				cfg->desktop_grid = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
			} else if (strcasecmp(key, "desktop_trash") == 0 || strcasecmp(key, "trash") == 0) {
				cfg->desktop_trash = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
			}
		} else if (strcasecmp(section, "lock") == 0) {
			if (strcasecmp(key, "wallpaper") == 0) {
				snprintf(cfg->lock_wallpaper, sizeof(cfg->lock_wallpaper), "%s", val);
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

			enum bind_action parsed_act = ACT_SPAWN;
			char parsed_arg[256] = "";
			bool unbind = false;

			if (strcasecmp(val, "none") == 0 || strcasecmp(val, "unbind") == 0) unbind = true;
			else if (strncasecmp(val, "spawn:", 6) == 0) {
				parsed_act = ACT_SPAWN;
				snprintf(parsed_arg, sizeof(parsed_arg), "%s", trim_str(val + 6));
			} else if (strncasecmp(val, "es:", 3) == 0) {
				parsed_act = ACT_SPAWN;
				snprintf(parsed_arg, sizeof(parsed_arg), "es:%s", trim_str(val + 3));
			} else if (strncasecmp(val, "sh:", 3) == 0) {
				parsed_act = ACT_SPAWN;
				snprintf(parsed_arg, sizeof(parsed_arg), "%s", trim_str(val + 3));
			} else if (strcasecmp(val, "close") == 0) parsed_act = ACT_CLOSE;
			else if (strcasecmp(val, "maximize") == 0) parsed_act = ACT_MAXIMIZE;
			else if (strcasecmp(val, "toggle_window_floating") == 0 || strcasecmp(val, "toggle_floating") == 0) parsed_act = ACT_TOGGLE_WINDOW_FLOATING;
			else if (strcasecmp(val, "minimize") == 0) parsed_act = ACT_MINIMIZE;
			else if (strcasecmp(val, "next_window") == 0) parsed_act = ACT_NEXT_WINDOW;
			else if (strcasecmp(val, "previous_window") == 0 || strcasecmp(val, "prev_window") == 0) parsed_act = ACT_PREV_WINDOW;
			else if (strcasecmp(val, "toggle_launcher") == 0) parsed_act = ACT_TOGGLE_LAUNCHER;
			else if (strcasecmp(val, "toggle_overview") == 0) parsed_act = ACT_TOGGLE_OVERVIEW;
			else if (strcasecmp(val, "toggle_desktop_icons") == 0) parsed_act = ACT_TOGGLE_DESKTOP_ICONS;
			else if (strcasecmp(val, "desktop_icon_size_inc") == 0) parsed_act = ACT_DESKTOP_ICON_SIZE_INC;
			else if (strcasecmp(val, "desktop_icon_size_dec") == 0) parsed_act = ACT_DESKTOP_ICON_SIZE_DEC;
			else if (strcasecmp(val, "desktop_copy") == 0) parsed_act = ACT_DESKTOP_COPY;
			else if (strcasecmp(val, "desktop_cut") == 0) parsed_act = ACT_DESKTOP_CUT;
			else if (strcasecmp(val, "desktop_paste") == 0) parsed_act = ACT_DESKTOP_PASTE;
			else if (strcasecmp(val, "desktop_delete") == 0) parsed_act = ACT_DESKTOP_DELETE;
			else if (strcasecmp(val, "desktop_rename") == 0) parsed_act = ACT_DESKTOP_RENAME;
			else if (strcasecmp(val, "desktop_new_folder") == 0) parsed_act = ACT_DESKTOP_NEW_FOLDER;
			else if (strcasecmp(val, "show_desktop") == 0) parsed_act = ACT_SHOW_DESKTOP;
			else if (strcasecmp(val, "desktop_new_file") == 0) parsed_act = ACT_DESKTOP_NEW_FILE;
			else if (strcasecmp(val, "screenshot") == 0) parsed_act = ACT_SCREENSHOT;
			else if (strcasecmp(val, "screenshot_full") == 0) parsed_act = ACT_SCREENSHOT_FULL;
			else if (strcasecmp(val, "color_picker") == 0) parsed_act = ACT_COLOR_PICKER;
			else if (strcasecmp(val, "focus_workspace_up") == 0) parsed_act = ACT_WS_UP;
			else if (strcasecmp(val, "focus_workspace_down") == 0) parsed_act = ACT_WS_DOWN;
			else if (strcasecmp(val, "move_window_workspace_up") == 0) parsed_act = ACT_MOVE_WS_UP;
			else if (strcasecmp(val, "move_window_workspace_down") == 0) parsed_act = ACT_MOVE_WS_DOWN;
			else if (strcasecmp(val, "toggle_tiling") == 0) parsed_act = ACT_TOGGLE_TILING;
			else if (strcasecmp(val, "toggle_minimized_menu") == 0 || strcasecmp(val, "minimized_menu") == 0) parsed_act = ACT_TOGGLE_MINIMIZED_MENU;
			else if (strcasecmp(val, "col_width_dec") == 0) parsed_act = ACT_COL_WIDTH_DEC;
			else if (strcasecmp(val, "col_width_inc") == 0) parsed_act = ACT_COL_WIDTH_INC;
			else if (strcasecmp(val, "col_width_full") == 0) parsed_act = ACT_COL_WIDTH_FULL;
			else if (strcasecmp(val, "center_window") == 0 || strcasecmp(val, "center") == 0) parsed_act = ACT_CENTER_WINDOW;
			else if (strcasecmp(val, "focus_monitor_left") == 0) parsed_act = ACT_FOCUS_MONITOR_LEFT;
			else if (strcasecmp(val, "focus_monitor_right") == 0) parsed_act = ACT_FOCUS_MONITOR_RIGHT;
			else if (strcasecmp(val, "move_monitor_left") == 0) parsed_act = ACT_MOVE_MONITOR_LEFT;
			else if (strcasecmp(val, "move_monitor_right") == 0) parsed_act = ACT_MOVE_MONITOR_RIGHT;
			else if (strcasecmp(val, "focus_column_left") == 0) parsed_act = ACT_FOCUS_COL_LEFT;
			else if (strcasecmp(val, "focus_column_right") == 0) parsed_act = ACT_FOCUS_COL_RIGHT;
			else if (strcasecmp(val, "move_column_left") == 0) parsed_act = ACT_MOVE_COL_LEFT;
			else if (strcasecmp(val, "move_column_right") == 0) parsed_act = ACT_MOVE_COL_RIGHT;
			else if (strcasecmp(val, "toggle_control_center") == 0 || strcasecmp(val, "control_center") == 0) parsed_act = ACT_TOGGLE_CC;
			else if (strcasecmp(val, "switch_layout") == 0 || strcasecmp(val, "next_layout") == 0 || strcasecmp(val, "toggle_layout") == 0) parsed_act = ACT_SWITCH_LAYOUT;
			else if (strcasecmp(val, "reload") == 0) parsed_act = ACT_RELOAD;
			else if (strcasecmp(val, "power_menu") == 0 || strcasecmp(val, "session_menu") == 0) parsed_act = ACT_POWER_MENU;
			else if (strcasecmp(val, "lock_screen") == 0 || strcasecmp(val, "lock") == 0) parsed_act = ACT_LOCK_SCREEN;
			else if (strcasecmp(val, "exit") == 0) parsed_act = ACT_EXIT;
			else continue;

			if (is_desktop_file_action(parsed_act) && (bmods & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO)) != 0) {
				bool explicit_mod = false;
				char kcpy[128];
				snprintf(kcpy, sizeof(kcpy), "%s", key);
				char *kt = kcpy;
				while (kt && *kt) {
					char *pl = strchr(kt, '+');
					if (pl) *pl = '\0';
					if (strcasecmp(trim_str(kt), "mod") == 0) { explicit_mod = true; break; }
					kt = pl ? pl + 1 : NULL;
				}
				if (!explicit_mod) uses_mod = false;
			}

			if (unbind) {
				for (int bi = 0; bi < cfg->bind_count; ) {
					if (cfg->binds[bi].sym == sym &&
					    cfg->binds[bi].mods == bmods &&
					    cfg->binds[bi].uses_mod == uses_mod) {
						for (int bj = bi; bj < cfg->bind_count - 1; bj++) {
							cfg->binds[bj] = cfg->binds[bj + 1];
							is_default_bind[bj] = is_default_bind[bj + 1];
						}
						cfg->bind_count--;
					} else {
						bi++;
					}
				}
				continue;
			}

			for (int bi = 0; bi < cfg->bind_count; ) {
				if (is_default_bind[bi] && cfg->binds[bi].action == parsed_act &&
				    (parsed_act != ACT_SPAWN || strcmp(cfg->binds[bi].arg, parsed_arg) == 0)) {
					for (int bj = bi; bj < cfg->bind_count - 1; bj++) {
						cfg->binds[bj] = cfg->binds[bj + 1];
						is_default_bind[bj] = is_default_bind[bj + 1];
					}
					cfg->bind_count--;
				} else {
					bi++;
				}
			}

			int bidx = -1;
			for (int bi = 0; bi < cfg->bind_count; bi++) {
				if (cfg->binds[bi].sym == sym &&
				    cfg->binds[bi].mods == bmods &&
				    cfg->binds[bi].uses_mod == uses_mod) {
					bidx = bi;
					break;
				}
			}
			if (bidx < 0) {
				if (cfg->bind_count >= MAX_BINDS) continue;
				bidx = cfg->bind_count++;
			}
			struct wm_bind *b = &cfg->binds[bidx];
			b->mods = bmods;
			b->uses_mod = uses_mod;
			b->sym = sym;
			b->action = parsed_act;
			snprintf(b->arg, sizeof(b->arg), "%s", parsed_arg);
			is_default_bind[bidx] = false;
		} else if (strcasecmp(section, "control_center") == 0) {
			if (strcasecmp(key, "width") == 0) {
				int v = atoi(val);
				if (v >= 300 && v <= 640) cfg->cc_w = v;
			} else if (strcasecmp(key, "height") == 0) {
				int v = atoi(val);
				if (v >= 320 && v <= 760) cfg->cc_h = v;
			} else if (strcasecmp(key, "warm_temp") == 0) {
				int v = atoi(val);
				if (v >= 2000 && v <= 6400) cfg->cc_warm_temp = v;
			} else if (strcasecmp(key, "dnd") == 0) {
				cfg->cc_dnd = (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0);
				server->dnd = cfg->cc_dnd;
			} else if (strcasecmp(key, "notif_timeout") == 0) {
				int v = atoi(val);
				if (v >= 1000 && v <= 30000) cfg->cc_notif_timeout = v;
			}
		} else if (strcasecmp(section, "window_rules") == 0) {
			if (strcasecmp(key, "default_proportion") == 0 || strcasecmp(key, "proportion") == 0) {
				float p = strtof(val, NULL);
				if (p >= 0.05f && p <= 1.0f) cfg->default_proportion = p;
			} else if (strcasecmp(key, "rule") == 0 && cfg->window_rule_count < MAX_WINDOW_RULES) {
				struct wm_window_rule *r = &cfg->window_rules[cfg->window_rule_count];
				memset(r, 0, sizeof(*r));
				r->workspace = -1;
				char *cursor = val;
				char tok[512];
				while (next_rule_token(&cursor, tok, sizeof(tok))) {
					if (strncasecmp(tok, "app_id:", 7) == 0) {
						snprintf(r->app_id, sizeof(r->app_id), "%.*s", (int)(sizeof(r->app_id) - 1), tok + 7);
					} else if (strncasecmp(tok, "title:", 6) == 0) {
						snprintf(r->title, sizeof(r->title), "%.*s", (int)(sizeof(r->title) - 1), tok + 6);
					} else if (strncasecmp(tok, "name:", 5) == 0) {
						snprintf(r->title, sizeof(r->title), "%.*s", (int)(sizeof(r->title) - 1), tok + 5);
					} else if (strcmp(tok, "*") == 0) {
						snprintf(r->app_id, sizeof(r->app_id), "*");
					} else if (strncasecmp(tok, "width=", 6) == 0) {
						r->width = atoi(tok + 6);
					} else if (strncasecmp(tok, "proportion=", 11) == 0) {
						r->proportion = strtof(tok + 11, NULL);
					} else if (strncasecmp(tok, "height=", 7) == 0) {
						r->height = atoi(tok + 7);
					} else if (strncasecmp(tok, "workspace=", 10) == 0) {
						int wv = atoi(tok + 10);
						if (wv >= 1 && wv <= MAX_WORKSPACES) r->workspace = wv - 1;
						else if (wv == 0) r->workspace = 0;
					} else if (strncasecmp(tok, "monitor=", 8) == 0) {
						snprintf(r->monitor, sizeof(r->monitor), "%.*s", (int)(sizeof(r->monitor) - 1), tok + 8);
					} else if (strncasecmp(tok, "output=", 7) == 0) {
						snprintf(r->monitor, sizeof(r->monitor), "%.*s", (int)(sizeof(r->monitor) - 1), tok + 7);
					} else if (strcasecmp(tok, "float") == 0) {
						r->has_floating = true; r->floating = true;
					} else if (strcasecmp(tok, "tile") == 0) {
						r->has_floating = true; r->floating = false;
					} else if (strcasecmp(tok, "fullscreen") == 0) {
						r->fullscreen = true;
					}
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
static struct wm_raw_pixels load_icon_raw_by_name(const char *raw_icon);
static struct wm_raw_pixels load_wallpaper_raw(const char *raw_path, bool blur);
static void apply_output_wallpaper(struct wm_output *output);
static void update_launcher_ui(struct wm_server *server);
static void layout_overview(struct wm_server *server);

static int64_t monotonic_ms(void);

#ifdef HAVE_LIBPNG
static bool write_bgra_png(const char *out_path, const uint8_t *bgra, int cw, int ch) {
	if (!out_path || !out_path[0] || !bgra || cw <= 0 || ch <= 0) return false;
	FILE *pf = fopen(out_path, "wb");
	if (!pf) return false;
	png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	png_infop info = png ? png_create_info_struct(png) : NULL;
	uint8_t * volatile row_rgb = NULL;
	volatile bool ok = false;
	if (png && info && setjmp(png_jmpbuf(png)) == 0) {
		png_init_io(png, pf);
		png_set_IHDR(png, info, (png_uint_32)cw, (png_uint_32)ch, 8,
			PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
			PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
		png_write_info(png, info);
		row_rgb = malloc((size_t)cw * 3);
		if (row_rgb) {
			for (int y = 0; y < ch; y++) {
				const uint8_t *src = bgra + (size_t)y * (size_t)cw * 4;
				uint8_t *dst = row_rgb;
				for (int x = 0; x < cw; x++) {
					dst[x * 3 + 0] = src[x * 4 + 2];
					dst[x * 3 + 1] = src[x * 4 + 1];
					dst[x * 3 + 2] = src[x * 4 + 0];
				}
				png_write_row(png, dst);
			}
			png_write_end(png, NULL);
			ok = true;
		}
	}
	free(row_rgb);
	if (png) png_destroy_write_struct(&png, info ? &info : NULL);
	fclose(pf);
	if (!ok) unlink(out_path);
	return ok;
}
#endif

struct wm_pam_msg {
	int msg_style;
	const char *msg;
};

struct wm_pam_resp {
	char *resp;
	int resp_retcode;
};

struct wm_pam_conv {
	int (*conv)(int, const struct wm_pam_msg **, struct wm_pam_resp **, void *);
	void *appdata_ptr;
};

static int wm_pam_conv_fn(int num_msg, const struct wm_pam_msg **msg, struct wm_pam_resp **resp, void *appdata) {
	if (num_msg <= 0 || !msg || !resp) return 19;
	struct wm_pam_resp *r = calloc((size_t)num_msg, sizeof(*r));
	if (!r) return 12;
	const char *pass = (const char *)appdata;
	for (int i = 0; i < num_msg; i++) {
		if (msg[i]->msg_style == 1 || msg[i]->msg_style == 2) {
			r[i].resp = strdup(pass ? pass : "");
		}
	}
	*resp = r;
	return 0;
}

static void enqueue_worker_task(struct wm_server *server, struct wm_task *task) {
	if (!server || !task) return;
	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = task;
	else server->task_head = task;
	server->task_tail = task;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

static void schedule_malloc_trim(struct wm_server *server) {
	if (!server || server->workers_stop) return;
	if (__atomic_exchange_n(&server->trim_pending, true, __ATOMIC_ACQ_REL)) return;
	struct wm_task *t = calloc(1, sizeof(*t));
	if (!t) {
		__atomic_store_n(&server->trim_pending, false, __ATOMIC_RELEASE);
		return;
	}
	t->type = TASK_MALLOC_TRIM;
	enqueue_worker_task(server, t);
}

static void *worker_thread_main(void *arg) {
	struct wm_server *server = arg;
	setpriority(PRIO_PROCESS, 0, 10);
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
				setpriority(PRIO_PROCESS, 0, 0);
				struct sigaction dfl = {0};
				dfl.sa_handler = SIG_DFL;
				sigaction(SIGCHLD, &dfl, NULL);
				setsid();
				int devnull = open("/dev/null", O_RDONLY);
				if (devnull >= 0) {
					dup2(devnull, STDIN_FILENO);
					if (devnull > 2) close(devnull);
				}
				if (strncmp(task->cmd, "es:", 3) == 0) {
					execlp("es", "es", "-c", task->cmd + 3, (char *)NULL);
				} else {
					execl("/bin/sh", "sh", "-c", task->cmd, (char *)NULL);
				}
				_exit(127);
			} else if (pid > 0) {
				pthread_mutex_lock(&server->child_pid_mutex);
				int write_idx = 0;
				for (int ci = 0; ci < server->child_pid_count; ci++) {
					pid_t cp = server->child_pids[ci];
					if (cp > 1 && kill(cp, 0) == 0) {
						server->child_pids[write_idx++] = cp;
					}
				}
				server->child_pid_count = write_idx;
				if (server->child_pid_count < 128) {
					server->child_pids[server->child_pid_count++] = pid;
				}
				pthread_mutex_unlock(&server->child_pid_mutex);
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
			uint64_t one = 1;
			ssize_t ignored = write(server->notify_fd, &one, sizeof(one));
			(void)ignored;
		} else if (task->type == TASK_MALLOC_TRIM) {
			malloc_trim(0);
			__atomic_store_n(&server->trim_pending, false, __ATOMIC_RELEASE);
		} else if (task->type == TASK_DESKTOP_CMD) {
			if (task->payload && task->payload[0]) {
				(void)!system(task->payload);
			}
			free(task->payload);
			__atomic_store_n(&server->desktop_dirty, true, __ATOMIC_RELEASE);
			uint64_t one = 1;
			ssize_t ignored = write(server->notify_fd, &one, sizeof(one));
			(void)ignored;
		} else if (task->type == TASK_LOAD_WALLPAPER) {
			struct wm_raw_pixels rp = load_wallpaper_raw(task->cmd, task->arg_bool);
			struct wm_wp_result *res = calloc(1, sizeof(*res));
			if (res) {
				snprintf(res->path, sizeof(res->path), "%s", task->cmd);
				res->blur = task->arg_bool;
				res->target_kind = task->arg_int;
				res->pixels = rp;
				pthread_mutex_lock(&server->queue_mutex);
				if (server->wp_done_tail) server->wp_done_tail->next = res;
				else server->wp_done_head = res;
				server->wp_done_tail = res;
				pthread_mutex_unlock(&server->queue_mutex);
				uint64_t one = 1;
				ssize_t ignored = write(server->notify_fd, &one, sizeof(one));
				(void)ignored;
			} else {
				free(rp.data);
			}
		} else if (task->type == TASK_LOAD_APP_ICON) {
			struct wm_raw_pixels rp = load_icon_raw_by_name(task->cmd);
			struct wm_icon_result *res = calloc(1, sizeof(*res));
			if (res) {
				res->app_idx = task->arg_int;
				snprintf(res->icon_name, sizeof(res->icon_name), "%.255s", task->cmd);
				res->pixels = rp;
				pthread_mutex_lock(&server->queue_mutex);
				if (server->icon_done_tail) server->icon_done_tail->next = res;
				else server->icon_done_head = res;
				server->icon_done_tail = res;
				pthread_mutex_unlock(&server->queue_mutex);
				uint64_t one = 1;
				ssize_t ignored = write(server->notify_fd, &one, sizeof(one));
				(void)ignored;
			} else {
				free(rp.data);
			}
		} else if (task->type == TASK_POLL_SYS) {
			int cpu_pct = 0;
			FILE *fp = fopen("/proc/stat", "r");
			if (fp) {
				char line[256];
				if (fgets(line, sizeof(line), fp)) {
					unsigned long long u=0,n=0,s=0,id=0,io=0,irq=0,sirq=0,st=0;
					if (sscanf(line, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &u,&n,&s,&id,&io,&irq,&sirq,&st) >= 4) {
						uint64_t idle = id + io;
						uint64_t total = u + n + s + idle + irq + sirq + st;
						if (server->prev_cpu_total > 0 && total > server->prev_cpu_total) {
							uint64_t dt = total - server->prev_cpu_total;
							uint64_t di = idle - server->prev_cpu_idle;
							cpu_pct = (int)llround((double)(dt - di) * 100.0 / (double)dt);
						}
						server->prev_cpu_total = total;
						server->prev_cpu_idle = idle;
					}
				}
				fclose(fp);
			}
			double ram_tot = 0, ram_used = 0, sw_tot = 0, sw_used = 0;
			fp = fopen("/proc/meminfo", "r");
			if (fp) {
				long mt=0, ma=0, stot=0, sfree=0;
				char line[128];
				while (fgets(line, sizeof(line), fp)) {
					sscanf(line, "MemTotal: %ld kB", &mt);
					sscanf(line, "MemAvailable: %ld kB", &ma);
					sscanf(line, "SwapTotal: %ld kB", &stot);
					sscanf(line, "SwapFree: %ld kB", &sfree);
				}
				fclose(fp);
				if (mt > 0) {
					ram_tot = (double)mt / (1024.0 * 1024.0);
					ram_used = (double)(mt - ma) / (1024.0 * 1024.0);
				}
				if (stot > 0) {
					sw_tot = (double)stot / (1024.0 * 1024.0);
					sw_used = (double)(stot - sfree) / (1024.0 * 1024.0);
				}
			}
			int gpu_pct = 0;
			bool gpu_avail = false;
			for (int ci = 0; ci < 8; ci++) {
				char pbuf[128];
				snprintf(pbuf, sizeof(pbuf), "/sys/class/drm/card%d/device/gpu_busy_percent", ci);
				FILE *gf = fopen(pbuf, "r");
				if (gf) {
					int v = 0;
					if (fscanf(gf, "%d", &v) == 1) {
						if (v < 0) v = 0;
						if (v > 100) v = 100;
						gpu_pct = v;
						gpu_avail = true;
					}
					fclose(gf);
					break;
				}
			}
			if (!gpu_avail) {
				bool has_nv = false;
				for (int ci = 0; ci < 8; ci++) {
					char pbuf[128], vstr[32] = {0};
					snprintf(pbuf, sizeof(pbuf), "/sys/class/drm/card%d/device/vendor", ci);
					FILE *vf = fopen(pbuf, "r");
					if (vf) {
						if (fgets(vstr, sizeof(vstr), vf) && strstr(vstr, "0x10de")) has_nv = true;
						fclose(vf);
						if (has_nv) break;
					}
				}
				if (has_nv) {
					FILE *nf = popen("nvidia-smi --query-gpu=utilization.gpu --format=csv,noheader,nounits 2>/dev/null", "r");
					if (nf) {
						int g = 0;
						if (fscanf(nf, "%d", &g) == 1) {
							if (g < 0) g = 0;
							if (g > 100) g = 100;
							gpu_pct = g;
							gpu_avail = true;
						}
						pclose(nf);
					}
				}
			}
			if (!gpu_avail) {
				for (int ci = 0; ci < 8; ci++) {
					char p1[128], p2[128];
					snprintf(p1, sizeof(p1), "/sys/class/drm/card%d/gt/gt0/rps_act_freq_mhz", ci);
					snprintf(p2, sizeof(p2), "/sys/class/drm/card%d/gt/gt0/rps_max_freq_mhz", ci);
					FILE *f1 = fopen(p1, "r");
					FILE *f2 = fopen(p2, "r");
					if (!f1 || !f2) {
						if (f1) fclose(f1);
						if (f2) fclose(f2);
						snprintf(p1, sizeof(p1), "/sys/class/drm/card%d/gt_act_freq_mhz", ci);
						snprintf(p2, sizeof(p2), "/sys/class/drm/card%d/gt_max_freq_mhz", ci);
						f1 = fopen(p1, "r");
						f2 = fopen(p2, "r");
					}
					if (f1 && f2) {
						double act = 0.0, mx = 0.0;
						if (fscanf(f1, "%lf", &act) == 1 && fscanf(f2, "%lf", &mx) == 1 && mx > 0.0) {
							int g = (int)llround(act * 100.0 / mx);
							if (g < 0) g = 0;
							if (g > 100) g = 100;
							gpu_pct = g;
							gpu_avail = true;
						}
					}
					if (f1) fclose(f1);
					if (f2) fclose(f2);
					if (gpu_avail) break;
				}
			}
			long up_s = 0;
			fp = fopen("/proc/uptime", "r");
			if (fp) {
				double up_d = 0;
				if (fscanf(fp, "%lf", &up_d) == 1) up_s = (long)up_d;
				fclose(fp);
			}

			pthread_mutex_lock(&server->cc_mutex);
			server->sys_cpu_pct = cpu_pct;
			server->sys_ram_used = ram_used;
			server->sys_ram_total = ram_tot;
			server->sys_swap_used = sw_used;
			server->sys_swap_total = sw_tot;
			server->sys_gpu_pct = gpu_pct;
			server->sys_gpu_avail = gpu_avail;
			server->sys_uptime_s = up_s;
			pthread_mutex_unlock(&server->cc_mutex);
			__atomic_store_n(&server->sys_dirty, true, __ATOMIC_RELEASE);
			uint64_t one = 1;
			ssize_t wr = write(server->notify_fd, &one, sizeof(one));
			(void)wr;
		} else if (task->type == TASK_POLL_MIXER) {
			int sink_v = __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE);
			bool sink_m = false;
			FILE *fp = popen("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null", "r");
			if (fp) {
				char vbuf[256];
				if (fgets(vbuf, sizeof(vbuf), fp)) {
					char *vp = strstr(vbuf, "Volume:");
					if (vp) sink_v = (int)llround(atof(vp + 7) * 100.0);
					if (strstr(vbuf, "[MUTED]")) sink_m = true;
				}
				pclose(fp);
			}
			int mic_v = 100;
			bool mic_m = false;
			fp = popen("wpctl get-volume @DEFAULT_AUDIO_SOURCE@ 2>/dev/null", "r");
			if (fp) {
				char vbuf[256];
				if (fgets(vbuf, sizeof(vbuf), fp)) {
					char *vp = strstr(vbuf, "Volume:");
					if (vp) mic_v = (int)llround(atof(vp + 7) * 100.0);
					if (strstr(vbuf, "[MUTED]")) mic_m = true;
				}
				pclose(fp);
			}
			int sc = 0;
			int s_id[4] = {0};
			int s_vol[4] = {100, 100, 100, 100};
			bool s_mute[4] = {false};
			char s_name[4][64];
			memset(s_name, 0, sizeof(s_name));
			fp = popen("pactl list sink-inputs 2>/dev/null", "r");
			if (fp) {
				char line[256];
				int cur = -1;
				while (fgets(line, sizeof(line), fp)) {
					if (strncmp(line, "Sink Input #", 12) == 0) {
						if (sc < 4) {
							cur = sc++;
							s_id[cur] = atoi(line + 12);
							s_vol[cur] = 100;
							s_mute[cur] = false;
							snprintf(s_name[cur], 64, "Stream #%d", s_id[cur]);
						} else {
							cur = -1;
						}
					} else if (cur >= 0) {
						if (strstr(line, "Mute: yes")) {
							s_mute[cur] = true;
						} else if (strstr(line, "Volume:")) {
							char *pct = strchr(line, '%');
							if (pct) {
								while (pct > line && isdigit((unsigned char)pct[-1])) pct--;
								s_vol[cur] = atoi(pct);
								if (s_vol[cur] > 100) s_vol[cur] = 100;
							}
						} else {
							const char *k1 = "application.name = \"";
							const char *k2 = "media.name = \"";
							const char *k3 = "application.process.binary = \"";
							char *an = strstr(line, k1);
							size_t klen = strlen(k1);
							if (!an && strncmp(s_name[cur], "Stream #", 8) == 0) {
								an = strstr(line, k3);
								klen = strlen(k3);
							}
							if (!an && strncmp(s_name[cur], "Stream #", 8) == 0) {
								an = strstr(line, k2);
								klen = strlen(k2);
							}
							if (an) {
								an += klen;
								char *q = strchr(an, '"');
								if (q) *q = '\0';
								if (an[0]) snprintf(s_name[cur], 64, "%.63s", an);
							}
						}
					}
				}
				pclose(fp);
			}
			char def_sink[96] = "";
			fp = popen("pactl get-default-sink 2>/dev/null", "r");
			if (fp) {
				if (fgets(def_sink, sizeof(def_sink), fp)) {
					char *nl = strpbrk(def_sink, "\r\n");
					if (nl) *nl = '\0';
				}
				pclose(fp);
			}
			int oc = 0;
			char o_sink[4][96], o_port[4][64], o_label[4][64];
			bool o_act[4] = {false};
			int o_vol[4] = {-1, -1, -1, -1};
			bool o_mute[4] = {false};
			memset(o_sink, 0, sizeof(o_sink));
			memset(o_port, 0, sizeof(o_port));
			memset(o_label, 0, sizeof(o_label));
			fp = popen("pactl list sinks 2>/dev/null", "r");
			if (fp) {
				char line[256];
				char cur_sname[96] = "", cur_sdesc[64] = "", cur_aport[64] = "";
				bool in_sink = false, in_ports = false;
				int ports_added = 0, sink_start = 0;
				int cur_svol = -1;
				bool cur_smute = false;
				while (fgets(line, sizeof(line), fp)) {
					char *nl = strpbrk(line, "\r\n");
					if (nl) *nl = '\0';
					if (strncmp(line, "Sink #", 6) == 0) {
						if (in_sink) {
							bool is_def = (strcmp(cur_sname, def_sink) == 0 || !def_sink[0]);
							if (ports_added == 0 && cur_sname[0] && oc < 4) {
								snprintf(o_sink[oc], 96, "%.95s", cur_sname);
								o_port[oc][0] = '\0';
								snprintf(o_label[oc], 64, "%.63s", cur_sdesc[0] ? cur_sdesc : cur_sname);
								o_act[oc] = is_def;
								o_vol[oc] = cur_svol;
								o_mute[oc] = cur_smute;
								oc++;
							} else {
								for (int k = sink_start; k < oc; k++) {
									o_act[k] = is_def && (cur_aport[0] ? strcmp(o_port[k], cur_aport) == 0 : k == sink_start);
									o_vol[k] = cur_svol;
									o_mute[k] = cur_smute;
								}
							}
						}
						in_sink = true; in_ports = false; ports_added = 0; sink_start = oc;
						cur_sname[0] = '\0'; cur_sdesc[0] = '\0'; cur_aport[0] = '\0';
						cur_svol = -1; cur_smute = false;
					} else if (in_sink) {
						if (strncmp(line, "\tName: ", 7) == 0) {
							snprintf(cur_sname, sizeof(cur_sname), "%.95s", line + 7);
						} else if (strncmp(line, "\tDescription: ", 14) == 0) {
							snprintf(cur_sdesc, sizeof(cur_sdesc), "%.63s", line + 14);
						} else if (strncmp(line, "\tActive Port: ", 14) == 0) {
							snprintf(cur_aport, sizeof(cur_aport), "%.63s", line + 14);
						} else if (strncmp(line, "\tMute: ", 7) == 0) {
							cur_smute = (strstr(line + 7, "yes") != NULL);
						} else if (strncmp(line, "\tVolume: ", 9) == 0) {
							char *pct = strchr(line + 9, '%');
							if (pct) {
								while (pct > line + 9 && isdigit((unsigned char)pct[-1])) pct--;
								cur_svol = atoi(pct);
								if (cur_svol < 0) cur_svol = 0;
								if (cur_svol > 100) cur_svol = 100;
							}
						} else if (strcmp(line, "\tPorts:") == 0) {
							in_ports = true;
						} else if (in_ports && line[0] == '\t' && line[1] == '\t') {
							if (strstr(line, "not available")) continue;
							char *p = line + 2;
							char *col = strstr(p, ": ");
							if (col && oc < 4) {
								*col = '\0';
								char *pdesc = col + 2;
								char *par = strstr(pdesc, " (");
								if (par) *par = '\0';
								snprintf(o_sink[oc], 96, "%.95s", cur_sname);
								snprintf(o_port[oc], 64, "%.63s", p);
								snprintf(o_label[oc], 64, "%.63s", pdesc);
								o_vol[oc] = cur_svol;
								o_mute[oc] = cur_smute;
								oc++;
								ports_added++;
							}
						} else if (line[0] == '\t' && line[1] != '\t') {
							in_ports = false;
						}
					}
				}
				if (in_sink) {
					bool is_def = (strcmp(cur_sname, def_sink) == 0 || !def_sink[0]);
					if (ports_added == 0 && cur_sname[0] && oc < 4) {
						snprintf(o_sink[oc], 96, "%.95s", cur_sname);
						o_port[oc][0] = '\0';
						snprintf(o_label[oc], 64, "%.63s", cur_sdesc[0] ? cur_sdesc : cur_sname);
						o_act[oc] = is_def;
						o_vol[oc] = cur_svol;
						o_mute[oc] = cur_smute;
						oc++;
					} else {
						for (int k = sink_start; k < oc; k++) {
							o_act[k] = is_def && (cur_aport[0] ? strcmp(o_port[k], cur_aport) == 0 : k == sink_start);
							o_vol[k] = cur_svol;
							o_mute[k] = cur_smute;
						}
					}
				}
				pclose(fp);
			}
			if (sink_v < 0) sink_v = 0;
			if (sink_v > 100) sink_v = 100;
			if (mic_v < 0) mic_v = 0;
			if (mic_v > 100) mic_v = 100;
			if (!server->vol_cmd_pending && (monotonic_ms() - server->vol_last_cmd_ms >= 300)) {
				__atomic_store_n(&server->bar_vol, sink_v, __ATOMIC_RELEASE);
			}
			pthread_mutex_lock(&server->cc_mutex);
			server->vol_sink_muted = sink_m;
			server->vol_mic = mic_v;
			server->vol_mic_muted = mic_m;
			server->vol_stream_count = sc;
			for (int i = 0; i < sc; i++) {
				server->vol_streams[i].id = s_id[i];
				server->vol_streams[i].vol = s_vol[i];
				server->vol_streams[i].muted = s_mute[i];
				memcpy(server->vol_streams[i].name, s_name[i], 64);
				server->vol_streams[i].name[63] = '\0';
			}
			server->vol_out_count = oc;
			for (int i = 0; i < oc; i++) {
				memcpy(server->vol_outs[i].sink, o_sink[i], 96);
				server->vol_outs[i].sink[95] = '\0';
				memcpy(server->vol_outs[i].port, o_port[i], 64);
				server->vol_outs[i].port[63] = '\0';
				memcpy(server->vol_outs[i].label, o_label[i], 64);
				server->vol_outs[i].label[63] = '\0';
				server->vol_outs[i].active = o_act[i];
				server->vol_outs[i].vol = o_vol[i];
				server->vol_outs[i].muted = o_mute[i];
			}
			pthread_mutex_unlock(&server->cc_mutex);
			__atomic_store_n(&server->vol_dirty, true, __ATOMIC_RELEASE);
			uint64_t one = 1;
			ssize_t wr = write(server->notify_fd, &one, sizeof(one));
			(void)wr;
		} else if (task->type == TASK_POLL_VOL) {
			FILE *fp = popen("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null || pactl get-sink-volume @DEFAULT_SINK@ 2>/dev/null", "r");
			if (fp) {
				char vbuf[256];
				if (fgets(vbuf, sizeof(vbuf), fp)) {
					int nv = -1;
					bool nm = (strstr(vbuf, "[MUTED]") != NULL);
					char *vp = strstr(vbuf, "Volume:");
					if (vp) {
						double fv = atof(vp + 7);
						nv = (int)llround(fv * 100.0);
					} else {
						char *pct = strchr(vbuf, '%');
						if (pct) {
							while (pct > vbuf && isdigit((unsigned char)pct[-1])) pct--;
							nv = atoi(pct);
						}
					}
					if (nv >= 0) {
						if (nv > 100) nv = 100;
						int oldv = __atomic_exchange_n(&server->bar_vol, nv, __ATOMIC_ACQ_REL);
						pthread_mutex_lock(&server->cc_mutex);
						bool oldm = server->vol_sink_muted;
						server->vol_sink_muted = nm;
						pthread_mutex_unlock(&server->cc_mutex);
						if (oldv != nv || oldm != nm) {
							__atomic_store_n(&server->vol_dirty, true, __ATOMIC_RELEASE);
							uint64_t one = 1;
							ssize_t wr = write(server->notify_fd, &one, sizeof(one));
							(void)wr;
						}
					}
				}
				pclose(fp);
			}
		} else if (task->type == TASK_POLL_CC) {
			bool wf_on = false;
			FILE *fp1 = popen("nmcli radio wifi 2>/dev/null", "r");
			if (fp1) {
				char b[64] = "";
				if (fgets(b, sizeof(b), fp1)) wf_on = (strncasecmp(trim_str(b), "enabled", 7) == 0);
				pclose(fp1);
			}
			char pm[32] = "balanced";
			FILE *fp2 = popen("powerprofilesctl get 2>/dev/null", "r");
			if (fp2) {
				char b[64] = "";
				if (fgets(b, sizeof(b), fp2)) {
					char *t = trim_str(b);
					if (t[0]) snprintf(pm, sizeof(pm), "%s", t);
				}
				pclose(fp2);
			}
			char w_ssids[MAX_WIFI_NETS][64];
			int w_sigs[MAX_WIFI_NETS];
			bool w_acts[MAX_WIFI_NETS];
			int wc = 0;
			FILE *fp3 = popen("nmcli -t -f ACTIVE,SSID,SIGNAL dev wifi list 2>/dev/null", "r");
			if (fp3) {
				char line[256];
				while (fgets(line, sizeof(line), fp3) && wc < MAX_WIFI_NETS) {
					char *p = trim_str(line);
					char *c1 = strchr(p, ':');
					if (!c1) continue;
					*c1 = '\0';
					char *rest = c1 + 1;
					char *c2 = strrchr(rest, ':');
					if (!c2) continue;
					*c2 = '\0';
					if (!rest[0]) continue;
					bool dup = false;
					for (int k = 0; k < wc; k++) {
						if (strcmp(w_ssids[k], rest) == 0) { dup = true; break; }
					}
					if (dup) continue;
					w_acts[wc] = (strcmp(p, "yes") == 0 || strcmp(p, "да") == 0 || strcmp(p, "*") == 0);
					snprintf(w_ssids[wc], 64, "%s", rest);
					w_sigs[wc] = atoi(c2 + 1);
					wc++;
				}
				pclose(fp3);
			}
			bool w_saved[MAX_WIFI_NETS] = {false};
			FILE *fp4 = popen("nmcli -t -f NAME,TYPE connection show 2>/dev/null", "r");
			if (fp4) {
				char cline[256];
				while (fgets(cline, sizeof(cline), fp4)) {
					char *cp = trim_str(cline);
					char *sep = strrchr(cp, ':');
					if (!sep) continue;
					*sep = '\0';
					if (strstr(sep + 1, "wireless") == NULL) continue;
					for (int k = 0; k < wc; k++) {
						if (strcmp(w_ssids[k], cp) == 0) w_saved[k] = true;
					}
				}
				pclose(fp4);
			}
			int64_t now_ms = monotonic_ms();
			pthread_mutex_lock(&server->cc_mutex);
			if (now_ms >= server->wifi_lock_ms) {
				server->wifi_enabled = wf_on;
				if (!wf_on) wc = 0;
				server->wifi_count = wc;
				for (int k = 0; k < wc; k++) {
					memcpy(server->wifi_nets[k].ssid, w_ssids[k], 64);
					server->wifi_nets[k].signal = w_sigs[k];
					server->wifi_nets[k].active = w_acts[k];
					server->wifi_nets[k].saved = w_saved[k];
				}
			}
			if (now_ms >= server->power_lock_ms) {
				snprintf(server->power_mode, sizeof(server->power_mode), "%s", pm);
			}
			pthread_mutex_unlock(&server->cc_mutex);
			__atomic_store_n(&server->cc_dirty, true, __ATOMIC_RELEASE);
			uint64_t one = 1;
			ssize_t ignored = write(server->notify_fd, &one, sizeof(one));
			(void)ignored;
		} else if (task->type == TASK_SCREENSHOT_FULL) {
			const char *home = getenv("HOME");
			if (home && home[0]) {
				char dir1[512], dir2[512], out_path[640], geom[64];
				snprintf(dir1, sizeof(dir1), "%s/Pictures", home);
				snprintf(dir2, sizeof(dir2), "%s/Pictures/Screenshots", home);
				mkdir(dir1, 0755);
				mkdir(dir2, 0755);
				time_t now_t = time(NULL);
				struct tm tm_now;
				localtime_r(&now_t, &tm_now);
				char ts[64];
				strftime(ts, sizeof(ts), "%Y-%m-%d_%H-%M-%S", &tm_now);
				snprintf(out_path, sizeof(out_path), "%s/sc-%s.png", dir2, ts);
				usleep(50000);
				snprintf(geom, sizeof(geom), "%.63s", task->cmd);
				pid_t gpid = fork();
				if (gpid == 0) {
					struct sigaction dfl = {0};
					dfl.sa_handler = SIG_DFL;
					sigaction(SIGCHLD, &dfl, NULL);
					execlp("grim", "grim", "-g", geom, out_path, (char *)NULL);
					_exit(127);
				}
				if (gpid > 0) {
					int st = 0;
					waitpid(gpid, &st, 0);
					if (WIFEXITED(st) && WEXITSTATUS(st) == 0) {
						pid_t cpid = fork();
						if (cpid == 0) {
							struct sigaction dfl = {0};
							dfl.sa_handler = SIG_DFL;
							sigaction(SIGCHLD, &dfl, NULL);
							setsid();
							int in_fd = open(out_path, O_RDONLY);
							int devnull = open("/dev/null", O_RDWR);
							if (in_fd >= 0) { dup2(in_fd, STDIN_FILENO); if (in_fd > 2) close(in_fd); }
							else if (devnull >= 0) { dup2(devnull, STDIN_FILENO); }
							if (devnull >= 0) {
								dup2(devnull, STDOUT_FILENO);
								dup2(devnull, STDERR_FILENO);
								if (devnull > 2) close(devnull);
							}
							execlp("wl-copy", "wl-copy", "-t", "image/png", (char *)NULL);
							_exit(127);
						}
						pthread_mutex_lock(&server->cc_mutex);
						snprintf(server->ss_full_path, sizeof(server->ss_full_path), "%s", out_path);
						pthread_mutex_unlock(&server->cc_mutex);
						__atomic_store_n(&server->ss_full_done, true, __ATOMIC_RELEASE);
						uint64_t one = 1;
						ssize_t wr = write(server->notify_fd, &one, sizeof(one));
						(void)wr;
					}
				}
			}
		} else if (task->type == TASK_SCREENSHOT_AREA) {
			char out_path[640] = "";
			if (task->arg_bool) {
				snprintf(out_path, sizeof(out_path), "/tmp/win-ss-%d.png", (int)getpid());
			} else {
				const char *home = getenv("HOME");
				if (home && home[0]) {
					char dir1[512], dir2[512];
					snprintf(dir1, sizeof(dir1), "%s/Pictures", home);
					snprintf(dir2, sizeof(dir2), "%s/Pictures/Screenshots", home);
					mkdir(dir1, 0755);
					mkdir(dir2, 0755);
					time_t now_t = time(NULL);
					struct tm tm_now;
					localtime_r(&now_t, &tm_now);
					char ts[64];
					strftime(ts, sizeof(ts), "%Y-%m-%d_%H-%M-%S", &tm_now);
					snprintf(out_path, sizeof(out_path), "%s/sc-%s.png", dir2, ts);
				}
			}
			bool ss_ok = false;
#ifdef HAVE_LIBPNG
			if (task->payload && task->arg_int > 0 && task->arg_h > 0 && out_path[0]) {
				ss_ok = write_bgra_png(out_path, (const uint8_t *)task->payload, task->arg_int, task->arg_h);
			}
#endif
			if (task->payload) {
				free(task->payload);
				task->payload = NULL;
			}
			if (!ss_ok && out_path[0]) {
				usleep(120000);
				char geom[64];
				snprintf(geom, sizeof(geom), "%.63s", task->cmd);
				pid_t gpid = fork();
				if (gpid == 0) {
					struct sigaction dfl = {0};
					dfl.sa_handler = SIG_DFL;
					sigaction(SIGCHLD, &dfl, NULL);
					execlp("grim", "grim", "-g", geom, out_path, (char *)NULL);
					_exit(127);
				}
				if (gpid > 0) {
					int st = 0;
					waitpid(gpid, &st, 0);
					if (WIFEXITED(st) && WEXITSTATUS(st) == 0) ss_ok = true;
				}
			}
			if (ss_ok && out_path[0]) {
				if (task->arg_bool) {
					pid_t cpid = fork();
					if (cpid == 0) {
						struct sigaction dfl = {0};
						dfl.sa_handler = SIG_DFL;
						sigaction(SIGCHLD, &dfl, NULL);
						setsid();
						int in_fd = open(out_path, O_RDONLY);
						unlink(out_path);
						int devnull = open("/dev/null", O_RDWR);
						if (in_fd >= 0) { dup2(in_fd, STDIN_FILENO); if (in_fd > 2) close(in_fd); }
						else if (devnull >= 0) { dup2(devnull, STDIN_FILENO); }
						if (devnull >= 0) {
							dup2(devnull, STDOUT_FILENO);
							dup2(devnull, STDERR_FILENO);
							if (devnull > 2) close(devnull);
						}
						execlp("wl-copy", "wl-copy", "-t", "image/png", (char *)NULL);
						_exit(127);
					}
					if (cpid < 0) unlink(out_path);
				}
				pthread_mutex_lock(&server->cc_mutex);
				server->ss_area_clip = task->arg_bool;
				snprintf(server->ss_area_path, sizeof(server->ss_area_path), "%s", out_path);
				pthread_mutex_unlock(&server->cc_mutex);
				__atomic_store_n(&server->ss_area_done, true, __ATOMIC_RELEASE);
				uint64_t one = 1;
				ssize_t wr = write(server->notify_fd, &one, sizeof(one));
				(void)wr;
			}
		} else if (task->type == TASK_COLOR_PICK) {
			FILE *fp = popen(task->cmd, "r");
			int cr = -1, cg = 0, cb = 0;
			if (fp) {
				char magic[4] = "";
				int pw = 0, ph = 0, pmax = 0;
				if (fscanf(fp, "%3s %d %d %d", magic, &pw, &ph, &pmax) == 4 &&
				    strcmp(magic, "P6") == 0 && pw >= 1 && ph >= 1) {
					fgetc(fp);
					unsigned char rgb[3];
					if (fread(rgb, 1, 3, fp) == 3) {
						cr = rgb[0]; cg = rgb[1]; cb = rgb[2];
					}
				}
				pclose(fp);
			}
			if (cr >= 0) {
				char hex[16];
				snprintf(hex, sizeof(hex), "#%02x%02x%02x", cr, cg, cb);
				pid_t cpid = fork();
				if (cpid == 0) {
					struct sigaction dfl = {0};
					dfl.sa_handler = SIG_DFL;
					sigaction(SIGCHLD, &dfl, NULL);
					setsid();
					int devnull = open("/dev/null", O_RDWR);
					if (devnull >= 0) {
						dup2(devnull, STDIN_FILENO);
						dup2(devnull, STDOUT_FILENO);
						dup2(devnull, STDERR_FILENO);
						if (devnull > 2) close(devnull);
					}
					execlp("wl-copy", "wl-copy", hex, (char *)NULL);
					_exit(127);
				}
				pthread_mutex_lock(&server->cc_mutex);
				server->cp_r = cr; server->cp_g = cg; server->cp_b = cb;
				pthread_mutex_unlock(&server->cc_mutex);
				__atomic_store_n(&server->cp_done, true, __ATOMIC_RELEASE);
				uint64_t one = 1;
				ssize_t wr = write(server->notify_fd, &one, sizeof(one));
				(void)wr;
			}
		} else if (task->type == TASK_POLKIT_AUTH) {
			char user[64], cookie[256], pw[128];
			snprintf(user, sizeof(user), "%.63s", task->cmd);
			snprintf(cookie, sizeof(cookie), "%s", server->pk_cookie);
			snprintf(pw, sizeof(pw), "%s", task->payload ? task->payload : "");
			if (task->payload) {
				memset(task->payload, 0, strlen(task->payload));
				free(task->payload);
			}
			bool auth_ok = false;
			bool used_sock = false;
			int sfd = socket(AF_UNIX, SOCK_STREAM, 0);
			if (sfd >= 0) {
				struct sockaddr_un saddr;
				memset(&saddr, 0, sizeof(saddr));
				saddr.sun_family = AF_UNIX;
				snprintf(saddr.sun_path, sizeof(saddr.sun_path), "/run/polkit/agent-helper.socket");
				if (connect(sfd, (struct sockaddr *)&saddr, sizeof(saddr)) == 0) {
					used_sock = true;
					FILE *wf = fdopen(dup(sfd), "w");
					FILE *rf = fdopen(sfd, "r");
					if (wf && rf) {
						fprintf(wf, "%s\n%s\n", user, cookie);
						fflush(wf);
						char rline[512];
						while (fgets(rline, sizeof(rline), rf)) {
							if (strncmp(rline, "PAM_PROMPT_ECHO_OFF", 19) == 0 ||
							    strncmp(rline, "PAM_PROMPT_ECHO_ON", 18) == 0) {
								fprintf(wf, "%s\n", pw);
								fflush(wf);
							} else if (strncmp(rline, "SUCCESS", 7) == 0) {
								auth_ok = true;
								break;
							} else if (strncmp(rline, "FAILURE", 7) == 0) {
								auth_ok = false;
								break;
							}
						}
					}
					if (wf) fclose(wf);
					if (rf) fclose(rf);
				} else {
					close(sfd);
				}
			}
			if (!used_sock) {
				const char *helper = "/usr/lib/polkit-1/polkit-agent-helper-1";
				if (access(helper, X_OK) != 0) helper = "/usr/libexec/polkit-1/polkit-agent-helper-1";
				int in_p[2], out_p[2];
				if (pipe(in_p) == 0) {
					if (pipe(out_p) == 0) {
						pid_t cpid = fork();
						if (cpid == 0) {
							struct sigaction dfl = {0};
							dfl.sa_handler = SIG_DFL;
							sigaction(SIGCHLD, &dfl, NULL);
							dup2(in_p[0], STDIN_FILENO);
							dup2(out_p[1], STDOUT_FILENO);
							close(in_p[0]); close(in_p[1]);
							close(out_p[0]); close(out_p[1]);
							execl(helper, helper, user, (char *)NULL);
							_exit(127);
						}
						close(in_p[0]);
						close(out_p[1]);
						if (cpid > 0) {
							FILE *wf = fdopen(in_p[1], "w");
							FILE *rf = fdopen(out_p[0], "r");
							if (wf && rf) {
								fprintf(wf, "%s\n", cookie);
								fflush(wf);
								char rline[512];
								while (fgets(rline, sizeof(rline), rf)) {
									if (strncmp(rline, "PAM_PROMPT_ECHO_OFF", 19) == 0 ||
									    strncmp(rline, "PAM_PROMPT_ECHO_ON", 18) == 0) {
										fprintf(wf, "%s\n", pw);
										fflush(wf);
									} else if (strncmp(rline, "SUCCESS", 7) == 0) {
										auth_ok = true;
										break;
									} else if (strncmp(rline, "FAILURE", 7) == 0) {
										auth_ok = false;
										break;
									}
								}
							}
							if (wf) fclose(wf);
							if (rf) fclose(rf);
							waitpid(cpid, NULL, 0);
						} else {
							close(in_p[1]);
							close(out_p[0]);
						}
					} else {
						close(in_p[0]); close(in_p[1]);
					}
				}
			}
			memset(pw, 0, sizeof(pw));
			__atomic_store_n(&server->pk_auth_ok, auth_ok, __ATOMIC_RELEASE);
			__atomic_store_n(&server->pk_auth_done, true, __ATOMIC_RELEASE);
			uint64_t one = 1;
			ssize_t ignored = write(server->notify_fd, &one, sizeof(one));
			(void)ignored;
		} else if (task->type == TASK_LOCK_AUTH) {
			char user[64], pw[128];
			snprintf(user, sizeof(user), "%.63s", task->cmd);
			snprintf(pw, sizeof(pw), "%s", task->payload ? task->payload : "");
			if (task->payload) {
				memset(task->payload, 0, strlen(task->payload));
				free(task->payload);
			}
			bool auth_ok = false;
			void *pam_dl = dlopen("libpam.so.0", RTLD_LAZY);
			if (!pam_dl) pam_dl = dlopen("libpam.so", RTLD_LAZY);
			if (pam_dl) {
				int (*p_start)(const char *, const char *, const struct wm_pam_conv *, void **) = dlsym(pam_dl, "pam_start");
				int (*p_auth)(void *, int) = dlsym(pam_dl, "pam_authenticate");
				int (*p_end)(void *, int) = dlsym(pam_dl, "pam_end");
				if (p_start && p_auth && p_end) {
					struct wm_pam_conv conv = {wm_pam_conv_fn, pw};
					void *pamh = NULL;
					if (p_start("login", user, &conv, &pamh) == 0 && pamh) {
						int rc = p_auth(pamh, 0);
						if (rc == 0) auth_ok = true;
						p_end(pamh, rc);
					}
				}
				dlclose(pam_dl);
			}
			memset(pw, 0, sizeof(pw));
			__atomic_store_n(&server->lock_auth_ok, auth_ok, __ATOMIC_RELEASE);
			__atomic_store_n(&server->lock_auth_done, true, __ATOMIC_RELEASE);
			uint64_t one = 1;
			ssize_t ignored = write(server->notify_fd, &one, sizeof(one));
			(void)ignored;
		}
		free(task);
	}
	return NULL;
}

static void tray_redraw_bars(struct wm_server *server);
static void desktop_sync_visibility(struct wm_server *server);
static void poll_mixer_async(struct wm_server *server);
static void render_notif_toasts(struct wm_server *server);
static void render_control_center_ui(struct wm_server *server);
static bool cc_update_scroll_from_y(struct wm_server *server, int which, int ly);
static void render_power_menu_ui(struct wm_server *server);
static void hide_power_menu(struct wm_server *server);
static void render_polkit_modal(struct wm_server *server);
static void hide_polkit_modal(struct wm_server *server);
static void finish_polkit_auth(struct wm_server *server, bool ok);
static void finish_lock_auth(struct wm_server *server, bool ok);
static void focus_toplevel(struct wm_toplevel *toplevel);
static int desktop_current_ws(struct wm_server *server);
static void clear_window_focus(struct wm_server *server);
static struct wm_toplevel *find_last_focused_on_active_ws(
	struct wm_server *server,
	struct wm_output *out,
	struct wm_toplevel *exclude
);
static struct wm_output *current_cursor_output(struct wm_server *server);
static void toggle_control_center(struct wm_server *server);
static void render_lock_screen(struct wm_server *server);
static void preload_lock_wallpaper(struct wm_server *server);
static void start_lock_screen(struct wm_server *server);
static void sync_fullscreen_bar_nodes(struct wm_server *server);
static bool output_has_fullscreen(struct wm_server *server, struct wm_output *out);
static bool any_output_fullscreen(struct wm_server *server);
static bool all_outputs_fullscreen(struct wm_server *server);
static void render_volume_panel_ui(struct wm_server *server);
static void hide_volume_panel(struct wm_server *server);
static void render_calendar_panel_ui(struct wm_server *server);
static void hide_calendar_panel(struct wm_server *server);
static void render_sys_panel_ui(struct wm_server *server);
static void hide_sys_panel(struct wm_server *server);
static void poll_sys_async(struct wm_server *server);
static int collect_minimized_toplevels(struct wm_server *server, struct wm_toplevel **out_list, int max_n);
static void render_minimized_menu_ui(struct wm_server *server);
static void hide_minimized_menu(struct wm_server *server);
static void toggle_minimized_menu(struct wm_server *server);
static void apply_mixer_row_volume(struct wm_server *server, int row, int pct);
static bool execute_wm_action(struct wm_server *server, enum bind_action action, const char *arg);

static void push_wm_notification(struct wm_server *server, const char *summary, const char *body) {
	if (server->notif_count >= MAX_NOTIFS) {
		memmove(&server->notifs[0], &server->notifs[1], (MAX_NOTIFS - 1) * sizeof(server->notifs[0]));
		server->notif_count = MAX_NOTIFS - 1;
	}
	int slot = server->notif_count++;
	uint32_t nid = ++server->next_notif_id;
	if (nid == 0) nid = ++server->next_notif_id;
	memset(&server->notifs[slot], 0, sizeof(server->notifs[slot]));
	server->notifs[slot].id = nid;
	snprintf(server->notifs[slot].app, sizeof(server->notifs[slot].app), "win");
	snprintf(server->notifs[slot].summary, sizeof(server->notifs[slot].summary), "%.255s", summary ? summary : "");
	snprintf(server->notifs[slot].body, sizeof(server->notifs[slot].body), "%.511s", body ? body : "");
	server->notifs[slot].toast_visible = !server->dnd;
	int to = server->cfg.cc_notif_timeout > 0 ? server->cfg.cc_notif_timeout : 5000;
	server->notifs[slot].expire_ms = monotonic_ms() + to;
	render_notif_toasts(server);
	if (server->notif_timer) wl_event_source_timer_update(server->notif_timer, 500);
	if (server->cc_active) render_control_center_ui(server);
}

static void desktop_rescan_and_render(struct wm_server *server);

static int handle_worker_notify(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct wm_server *server = data;
	uint64_t count = 0;
	while (read(fd, &count, sizeof(count)) > 0) {}
	if (__atomic_exchange_n(&server->desktop_dirty, false, __ATOMIC_ACQ_REL)) {
		desktop_rescan_and_render(server);
	}
	if (__atomic_exchange_n(&server->cc_dirty, false, __ATOMIC_ACQ_REL) && server->cc_active) {
		render_control_center_ui(server);
	}
	if (__atomic_exchange_n(&server->vol_dirty, false, __ATOMIC_ACQ_REL)) {
		if (server->vol_active) render_volume_panel_ui(server);
		tray_redraw_bars(server);
	}
	if (__atomic_exchange_n(&server->sys_dirty, false, __ATOMIC_ACQ_REL) && server->sys_active) {
		render_sys_panel_ui(server);
	}
	if (__atomic_exchange_n(&server->pk_auth_done, false, __ATOMIC_ACQ_REL)) {
		bool ok = __atomic_load_n(&server->pk_auth_ok, __ATOMIC_ACQUIRE);
		finish_polkit_auth(server, ok);
	}
	if (__atomic_exchange_n(&server->lock_auth_done, false, __ATOMIC_ACQ_REL)) {
		bool ok = __atomic_load_n(&server->lock_auth_ok, __ATOMIC_ACQUIRE);
		finish_lock_auth(server, ok);
	}
	if (__atomic_exchange_n(&server->ss_full_done, false, __ATOMIC_ACQ_REL)) {
		char spath[640], body[512];
		pthread_mutex_lock(&server->cc_mutex);
		snprintf(spath, sizeof(spath), "%s", server->ss_full_path);
		pthread_mutex_unlock(&server->cc_mutex);
		const char *fname = strrchr(spath, '/');
		fname = fname ? fname + 1 : spath;
		snprintf(body, sizeof(body), "Copied: %.400s", fname);
		push_wm_notification(server, "Screenshot Saved", body);
	}
	if (__atomic_exchange_n(&server->ss_area_done, false, __ATOMIC_ACQ_REL)) {
		char spath[640], body[512];
		bool is_clip = false;
		pthread_mutex_lock(&server->cc_mutex);
		is_clip = server->ss_area_clip;
		snprintf(spath, sizeof(spath), "%s", server->ss_area_path);
		pthread_mutex_unlock(&server->cc_mutex);
		if (is_clip) {
			push_wm_notification(server, "Screenshot Copied", "Region copied to clipboard");
		} else {
			const char *fname = strrchr(spath, '/');
			fname = fname ? fname + 1 : spath;
			snprintf(body, sizeof(body), "Saved: %.400s", fname);
			push_wm_notification(server, "Screenshot Saved", body);
		}
	}
	if (__atomic_exchange_n(&server->cp_done, false, __ATOMIC_ACQ_REL)) {
		char body[128];
		pthread_mutex_lock(&server->cc_mutex);
		int cr = server->cp_r, cg = server->cp_g, cb = server->cp_b;
		pthread_mutex_unlock(&server->cc_mutex);
		snprintf(body, sizeof(body), "#%02x%02x%02x  rgb(%d,%d,%d)", cr, cg, cb, cr, cg, cb);
		push_wm_notification(server, "Color Picked", body);
	}
	pthread_mutex_lock(&server->queue_mutex);
	struct wm_wp_result *wp_list = server->wp_done_head;
	server->wp_done_head = NULL;
	server->wp_done_tail = NULL;
	struct wm_icon_result *ic_list = server->icon_done_head;
	server->icon_done_head = NULL;
	server->icon_done_tail = NULL;
	pthread_mutex_unlock(&server->queue_mutex);
	while (wp_list) {
		struct wm_wp_result *cur = wp_list;
		wp_list = cur->next;
		struct wlr_buffer *wbuf = wrap_raw_pixels(&cur->pixels);
		if (cur->target_kind == 1) {
			if (server->lock_wp_loading && strcmp(server->loading_lock_wp_path, cur->path) == 0) {
				server->lock_wp_loading = false;
				if (wbuf) {
					if (server->lock_wp_buf) wlr_buffer_unlock(server->lock_wp_buf);
					server->lock_wp_buf = wlr_buffer_lock(wbuf);
					snprintf(server->cur_lock_wp_path, sizeof(server->cur_lock_wp_path), "%s", cur->path);
					if (server->lock_active) render_lock_screen(server);
				}
			}
			if (wbuf) wlr_buffer_drop(wbuf);
			free(cur);
			continue;
		}
		struct wm_output *out;
		wl_list_for_each(out, &server->outputs, link) {
			if (out->wp_loading && strcmp(out->loading_wp_path, cur->path) == 0 && out->loading_wp_blur == cur->blur) {
				out->wp_loading = false;
				if (wbuf) {
					if (out->wp_buf) wlr_buffer_unlock(out->wp_buf);
					out->wp_buf = wlr_buffer_lock(wbuf);
					snprintf(out->cur_wp_path, sizeof(out->cur_wp_path), "%s", cur->path);
					out->cur_wp_blur = cur->blur;
					apply_output_wallpaper(out);
					if (server->overview_mode) layout_overview(server);
				}
			}
		}
		if (wbuf) wlr_buffer_drop(wbuf);
		free(cur);
	}
	while (ic_list) {
		struct wm_icon_result *cur = ic_list;
		ic_list = cur->next;
		if (cur->app_idx >= 0 && cur->app_idx < server->app_count &&
		    strcmp(server->apps[cur->app_idx].icon, cur->icon_name) == 0) {
			struct wm_app_entry *ae = &server->apps[cur->app_idx];
			ae->icon_loading = false;
			ae->icon_searched = true;
			struct wlr_buffer *ib = wrap_raw_pixels(&cur->pixels);
			if (ib) {
				if (ae->icon_buf) wlr_buffer_drop(ae->icon_buf);
				ae->icon_buf = ib;
				if (server->launcher_active && server->launcher_tree) {
					float cur_a = (float)server->ln_alpha;
					if (cur_a < 0.0f) cur_a = 0.0f;
					if (cur_a > 1.0f) cur_a = 1.0f;
					for (int si = 0; si < LAUNCHER_MAX_VISIBLE; si++) {
						if (server->launcher_icon_app_idx[si] == cur->app_idx &&
						    server->launcher_icon_nodes[si]) {
							wlr_scene_buffer_set_buffer(server->launcher_icon_nodes[si], ae->icon_buf);
							wlr_scene_buffer_set_dest_size(server->launcher_icon_nodes[si], 26, 26);
							wlr_scene_buffer_set_opacity(server->launcher_icon_nodes[si], cur_a);
						}
					}
				}
			}
		} else {
			free(cur->pixels.data);
		}
		free(cur);
	}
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
	pthread_attr_setstacksize(&attr, 128 * 1024);

	long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
	int wcnt = (ncpu >= 4) ? 4 : (ncpu >= 2 ? (int)ncpu : 2);
	server->worker_count = wcnt;
	for (int i = 0; i < server->worker_count; i++) {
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

	for (int i = 0; i < server->worker_count; i++) {
		pthread_join(server->workers[i], NULL);
	}
	while (server->task_head) {
		struct wm_task *t = server->task_head;
		server->task_head = t->next;
		if (t->payload) {
			if (t->type == TASK_POLKIT_AUTH || t->type == TASK_LOCK_AUTH) {
				memset(t->payload, 0, strlen(t->payload));
			}
			free(t->payload);
		}
		free(t);
	}
	server->task_tail = NULL;
	while (server->wp_done_head) {
		struct wm_wp_result *c = server->wp_done_head;
		server->wp_done_head = c->next;
		free(c->pixels.data);
		free(c);
	}
	while (server->icon_done_head) {
		struct wm_icon_result *c = server->icon_done_head;
		server->icon_done_head = c->next;
		free(c->pixels.data);
		free(c);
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
	if (t->vt_saved_output_name[0]) {
		struct wm_output *so;
		wl_list_for_each(so, &server->outputs, link) {
			if (so->wlr_output && so->wlr_output->name && strcmp(so->wlr_output->name, t->vt_saved_output_name) == 0) {
				return so;
			}
		}
		return NULL;
	}
	double cx = t->scene_tree->node.x + t->frame_w / 2.0;
	double cy = t->scene_tree->node.y + t->frame_h / 2.0;
	struct wlr_output *wlr_out =
		wlr_output_layout_output_at(server->output_layout, cx, cy);
	if (!wlr_out && t->has_pre_tile_geo) {
		double px = t->pre_tile_geo.x + (t->pre_tile_geo.width > 0 ? t->pre_tile_geo.width : t->frame_w) / 2.0;
		double py = t->pre_tile_geo.y + (t->pre_tile_geo.height > 0 ? t->pre_tile_geo.height : t->frame_h) / 2.0;
		wlr_out = wlr_output_layout_output_at(server->output_layout, px, py);
	}
	if (!wlr_out && t->animating_pos) {
		double tx = t->target_x + t->frame_w / 2.0;
		double ty = t->target_y + t->frame_h / 2.0;
		wlr_out = wlr_output_layout_output_at(server->output_layout, tx, ty);
	}
	if (!wlr_out) {
		struct wm_output *best = NULL;
		double best_dist = 1e30;
		struct wm_output *cand;
		wl_list_for_each(cand, &server->outputs, link) {
			if (!cand->wlr_output) continue;
			struct wlr_box ob = {0};
			wlr_output_layout_get_box(server->output_layout, cand->wlr_output, &ob);
			if (ob.width <= 0 || ob.height <= 0) continue;
			double ox = ob.x + ob.width / 2.0;
			double dx = cx - ox;
			double d = dx * dx;
			if (cx >= ob.x && cx < ob.x + ob.width) {
				best = cand;
				break;
			}
			if (d < best_dist) {
				best_dist = d;
				best = cand;
			}
		}
		if (best) return best;
	}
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

static bool toplevel_is_tiled(struct wm_toplevel *t) {
	if (!t || t->force_floating || t->is_fullscreen || t->maximized) return false;
	struct wm_output *out = output_for_toplevel(t);
	return out ? out->tiling_mode : t->server->tiling_mode;
}

static void apply_toplevel_opacity(struct wm_toplevel *t);

static void get_tile_content_size(struct wm_toplevel *t, struct wm_output *out, int *out_cw, int *out_ch) {
	struct wlr_box ob = {0};
	effective_output_box(t->server, out, &ob);
	int col_w = (int)llround((ob.width - 2 * TILING_GAP) * t->server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
	if (col_w < 120) col_w = 120;
	int max_w = ob.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
	int cw = (t->tile_width > 0) ? t->tile_width : col_w;
	if (cw < 120) cw = 120;
	if (max_w > 120 && cw > max_w) cw = max_w;
	int ch = ob.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
	if (ch < 120) ch = 120;
	*out_cw = cw;
	*out_ch = ch;
}

static void clip_fullscreen_toplevel_to_output(struct wm_toplevel *t, struct wm_output *out) {
	if (!t || !t->content_tree || !t->scene_tree || !out || !out->wlr_output) return;
	struct wlr_box fob = {0};
	wlr_output_layout_get_box(t->server->output_layout, out->wlr_output, &fob);
	if (fob.width <= 0 || fob.height <= 0) {
		wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
		if (!wl_list_empty(&t->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
			wlr_scene_subsurface_tree_set_clip(sn, NULL);
		}
		return;
	}
	struct wlr_box geo = (t->xdg_toplevel && t->xdg_toplevel->base) ? t->xdg_toplevel->base->geometry : (struct wlr_box){0};
	struct wlr_surface *surf = (t->xdg_toplevel && t->xdg_toplevel->base) ? t->xdg_toplevel->base->surface : NULL;
	int surf_w = surf ? surf->current.width : 0;
	int surf_h = surf ? surf->current.height : 0;
	if (surf_w <= 0 || surf_h <= 0) {
		wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
		if (!wl_list_empty(&t->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
			wlr_scene_subsurface_tree_set_clip(sn, NULL);
		}
		return;
	}
	int cw = geo.width > 0 ? geo.width : surf_w;
	int ch = geo.height > 0 ? geo.height : surf_h;
	int tx = t->scene_tree->node.x + t->content_tree->node.x;
	int ty = t->scene_tree->node.y + t->content_tree->node.y;
	int c_l = fob.x - tx;
	if (c_l < 0) c_l = 0;
	int c_r = (fob.x + fob.width) - tx;
	if (c_r > cw) c_r = cw;
	int c_t = fob.y - ty;
	if (c_t < 0) c_t = 0;
	int c_b = (fob.y + fob.height) - ty;
	if (c_b > ch) c_b = ch;
	if (c_r <= c_l || c_b <= c_t) {
		wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
		if (!wl_list_empty(&t->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
			wlr_scene_subsurface_tree_set_clip(sn, NULL);
		}
		return;
	}
	bool has_csd_margin = (geo.x > 0 || geo.y > 0 || geo.width < surf_w || geo.height < surf_h);
	if (c_l > 0 || c_r < cw || c_t > 0 || c_b < ch || has_csd_margin) {
		struct wlr_box clip = { .x = c_l, .y = c_t, .width = c_r - c_l, .height = c_b - c_t };
		wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, &clip);
		if (!wl_list_empty(&t->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
			int sx0 = geo.x + c_l;
			int sy0 = geo.y + c_t;
			int sw0 = c_r - c_l;
			int sh0 = c_b - c_t;
			if (sx0 < 0) { sw0 += sx0; sx0 = 0; }
			if (sy0 < 0) { sh0 += sy0; sy0 = 0; }
			if (sx0 + sw0 > surf_w) sw0 = surf_w - sx0;
			if (sy0 + sh0 > surf_h) sh0 = surf_h - sy0;
			if (sw0 > 0 && sh0 > 0) {
				struct wlr_box sub_clip = { .x = sx0, .y = sy0, .width = sw0, .height = sh0 };
				wlr_scene_subsurface_tree_set_clip(sn, &sub_clip);
			} else {
				wlr_scene_subsurface_tree_set_clip(sn, NULL);
			}
		}
	} else {
		wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
		if (!wl_list_empty(&t->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
			wlr_scene_subsurface_tree_set_clip(sn, NULL);
		}
	}
}

static void clip_toplevel_to_output(struct wm_toplevel *t, struct wm_output *out, const struct wlr_box *out_box) {
	if (!t || !t->content_tree) return;
	if (t->is_fullscreen && out && !t->server->overview_mode && !t->cross_output_anim &&
	    !(t == t->server->grabbed_toplevel && t->server->cursor_mode == CURSOR_MOVE)) {
		clip_fullscreen_toplevel_to_output(t, out);
		wlr_scene_node_set_enabled(&t->content_tree->node, true);
		return;
	}
	if (!out || !out->tiling_mode || t->server->overview_mode || t->is_fullscreen || t->maximized ||
	    t->cross_output_anim ||
	    (t == t->server->grabbed_toplevel && t->server->cursor_mode == CURSOR_MOVE)) {
		wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
		if (!wl_list_empty(&t->content_tree->children)) {
			struct wlr_scene_node *sub_node = wl_container_of(t->content_tree->children.next, sub_node, link);
			wlr_scene_subsurface_tree_set_clip(sub_node, NULL);
		}
		wlr_scene_node_set_enabled(&t->content_tree->node, true);
		return;
	}
	int tx = t->scene_tree->node.x;
	int ty = t->scene_tree->node.y;
	int bpx = TILING_ACTIVE_BORDER_PX;
	struct wlr_box geo = t->xdg_toplevel->base->geometry;
	struct wlr_surface *surf = t->xdg_toplevel->base->surface;
	int surf_w = surf ? surf->current.width : 0;
	int surf_h = surf ? surf->current.height : 0;
	int cw = geo.width > 0 ? geo.width : (surf_w > 0 ? surf_w : (t->frame_w - 2 * bpx));
	int ch = geo.height > 0 ? geo.height : (surf_h > 0 ? surf_h : (t->frame_h - 2 * bpx));
	if (surf_w > 0 && geo.x >= 0 && geo.x < surf_w && cw > surf_w - geo.x) cw = surf_w - geo.x;
	if (surf_h > 0 && geo.y >= 0 && geo.y < surf_h && ch > surf_h - geo.y) ch = surf_h - geo.y;
	if (cw < 1) cw = 1;
	if (ch < 1) ch = 1;
	if (toplevel_is_tiled(t) && !t->is_fullscreen && !t->maximized) {
		int tile_cw, tile_ch;
		get_tile_content_size(t, out, &tile_cw, &tile_ch);
		if (cw > tile_cw) cw = tile_cw;
		if (ch > tile_ch) ch = tile_ch;
	}
	int c_l = out_box->x - (tx + bpx);
	if (c_l < 0) c_l = 0;
	int c_r = (out_box->x + out_box->width) - (tx + bpx);
	if (c_r > cw) c_r = cw;
	int c_t = out_box->y - (ty + bpx);
	if (c_t < 0) c_t = 0;
	int c_b = (out_box->y + out_box->height) - (ty + bpx);
	if (c_b > ch) c_b = ch;
	struct wlr_scene_node *sub_node = NULL;
	if (!wl_list_empty(&t->content_tree->children)) {
		sub_node = wl_container_of(t->content_tree->children.next, sub_node, link);
	}
	if (c_r <= c_l || c_b <= c_t) {
		wlr_scene_node_set_enabled(&t->content_tree->node, false);
		wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
		if (!wl_list_empty(&t->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
			wlr_scene_subsurface_tree_set_clip(sn, NULL);
		}
		if (sub_node) wlr_scene_subsurface_tree_set_clip(sub_node, NULL);
	} else {
		bool was_disabled = !t->content_tree->node.enabled;
		wlr_scene_node_set_enabled(&t->content_tree->node, true);
		if (surf_w > 0 && surf_h > 0 && (c_l > 0 || c_r < cw || c_t > 0 || c_b < ch)) {
			struct wlr_box clip = { .x = c_l, .y = c_t, .width = c_r - c_l, .height = c_b - c_t };
			wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, &clip);
			if (sub_node) {
				int sx0 = geo.x + c_l;
				int sy0 = geo.y + c_t;
				int sw0 = c_r - c_l;
				int sh0 = c_b - c_t;
				if (sx0 < 0) { sw0 += sx0; sx0 = 0; }
				if (sy0 < 0) { sh0 += sy0; sy0 = 0; }
				if (sx0 + sw0 > surf_w) sw0 = surf_w - sx0;
				if (sy0 + sh0 > surf_h) sh0 = surf_h - sy0;
				if (sw0 > 0 && sh0 > 0) {
					struct wlr_box sub_clip = { .x = sx0, .y = sy0, .width = sw0, .height = sh0 };
					wlr_scene_subsurface_tree_set_clip(sub_node, &sub_clip);
				} else {
					wlr_scene_subsurface_tree_set_clip(sub_node, NULL);
				}
			}
		} else {
			wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
			if (!wl_list_empty(&t->content_tree->children)) {
				struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
				wlr_scene_subsurface_tree_set_clip(sn, NULL);
			}
			if (sub_node) wlr_scene_subsurface_tree_set_clip(sub_node, NULL);
		}
		if (was_disabled) apply_toplevel_opacity(t);
	}
	int fw = cw + 2 * bpx;
	int fh = ch + 2 * bpx;
	t->frame_w = fw;
	t->frame_h = fh;
	int vis_l = out_box->x - tx;
	if (vis_l < 0) vis_l = 0;
	int vis_r = (out_box->x + out_box->width) - tx;
	if (vis_r > fw) vis_r = fw;
	int vis_t = out_box->y - ty;
	if (vis_t < 0) vis_t = 0;
	int vis_b = (out_box->y + out_box->height) - ty;
	if (vis_b > fh) vis_b = fh;
	int r = t->server->cfg.corner_radius;
	if (r < 0) r = 0;
	if (r > 16) r = 16;
	if (r > fw / 2) r = fw / 2;
	if (r > fh / 2) r = fh / 2;
	if (t->border_top && t->border_bottom && t->border_left && t->border_right) {
		bool left_ok = (tx >= out_box->x) && (tx + bpx <= out_box->x + out_box->width);
		bool right_ok = (tx + fw <= out_box->x + out_box->width) && (tx + fw - bpx >= out_box->x);
		bool top_ok = (ty >= out_box->y) && (ty + bpx <= out_box->y + out_box->height);
		bool bot_ok = (ty + fh <= out_box->y + out_box->height) && (ty + fh - bpx >= out_box->y);

		int side_t = top_ok ? r : vis_t;
		int side_b = bot_ok ? (fh - r) : vis_b;
		wlr_scene_node_set_enabled(&t->border_left->node, left_ok && (side_b > side_t));
		if (side_b > side_t) {
			wlr_scene_node_set_position(&t->border_left->node, 0, side_t);
			wlr_scene_rect_set_size(t->border_left, bpx, side_b - side_t);
		}
		wlr_scene_node_set_enabled(&t->border_right->node, right_ok && (side_b > side_t));
		if (side_b > side_t) {
			wlr_scene_node_set_position(&t->border_right->node, fw - bpx, side_t);
			wlr_scene_rect_set_size(t->border_right, bpx, side_b - side_t);
		}

		int top_l = left_ok ? r : vis_l;
		int top_r = right_ok ? (fw - r) : vis_r;
		wlr_scene_node_set_enabled(&t->border_top->node, top_ok && (top_r > top_l));
		if (top_r > top_l) {
			wlr_scene_node_set_position(&t->border_top->node, top_l, 0);
			wlr_scene_rect_set_size(t->border_top, top_r - top_l, bpx);
		}
		wlr_scene_node_set_enabled(&t->border_bottom->node, bot_ok && (top_r > top_l));
		if (top_r > top_l) {
			wlr_scene_node_set_position(&t->border_bottom->node, top_l, fh - bpx);
			wlr_scene_rect_set_size(t->border_bottom, top_r - top_l, bpx);
		}

		int cx[4] = {0, fw - r, 0, fw - r};
		int cy[4] = {0, 0, fh - r, fh - r};
		for (int i = 0; i < 4; i++) {
			if (t->border_corners[i]) {
				wlr_scene_node_set_position(&t->border_corners[i]->node, cx[i], cy[i]);
				bool cx_ok = (i == 0 || i == 2)
					? (tx >= out_box->x && tx + r <= out_box->x + out_box->width)
					: (tx + fw <= out_box->x + out_box->width && tx + fw - r >= out_box->x);
				bool cy_ok = (i == 0 || i == 1)
					? (ty >= out_box->y && ty + r <= out_box->y + out_box->height)
					: (ty + fh <= out_box->y + out_box->height && ty + fh - r >= out_box->y);
				wlr_scene_node_set_enabled(&t->border_corners[i]->node,
					cx_ok && cy_ok && r > 0 && t->server->corner_arc_active != NULL);
			}
		}
	}
}

static void layout_tiling(struct wm_server *server, struct wm_toplevel *focused_t) {
	if (server->overview_mode) return;

	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (!out->tiling_mode) continue;
		struct wlr_box out_box;
		effective_output_box(server, out, &out_box);
		if (out_box.width <= 0 || out_box.height <= 0) continue;

		int count = 0;
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (!t->minimized && !t->closing && !t->force_floating && !t->is_fullscreen && !t->maximized && !(t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE) && output_for_toplevel(t) == out && t->workspace == out->active_ws) count++;
		}
		if (count == 0) continue;

		int col_w = (int)llround((out_box.width - 2 * TILING_GAP) * server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
		int col_h = out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
		if (col_w < 120) col_w = 120;
		if (col_h < 120) col_h = 120;

		double cur_x = 0.0;
		if (count == 1) {
			struct wm_toplevel *single = NULL;
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (!t->minimized && !t->closing && !t->force_floating && !t->is_fullscreen && !t->maximized && output_for_toplevel(t) == out && t->workspace == out->active_ws) {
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
		if (count > 1) {
			double total_w = 0.0;
			double view_w = out_box.width - 2 * TILING_GAP;
			int idx = 0;
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (t->minimized || t->closing || t->force_floating || t->is_fullscreen || t->maximized || output_for_toplevel(t) != out || t->workspace != out->active_ws) continue;
				if (t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE) continue;
				int w = (t->tile_width > 0) ? t->tile_width : col_w;
				int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
				if (w < 120) w = 120;
				if (w > max_w) w = max_w;
				int fw = w + 2 * TILING_ACTIVE_BORDER_PX;
				if (idx > 0) total_w += TILING_GAP;
				if (focused_t && t == focused_t) {
					double item_left = total_w;
					double item_right = total_w + fw;
					if (item_left < out->target_scroll_x) out->target_scroll_x = item_left;
					else if (item_right > out->target_scroll_x + view_w) out->target_scroll_x = item_right - view_w;
				}
				total_w += fw;
				idx++;
			}
			bool keep_centered = (focused_t && focused_t->center_locked && output_for_toplevel(focused_t) == out && focused_t->workspace == out->active_ws);
			if (keep_centered) {
				double c_cur_x = 0.0;
				wl_list_for_each(t, &server->tile_order, tile_link) {
					if (t->minimized || t->closing || t->force_floating || t->is_fullscreen || t->maximized || output_for_toplevel(t) != out || t->workspace != out->active_ws) continue;
					if (t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE) continue;
					int w = (t->tile_width > 0) ? t->tile_width : col_w;
					int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
					if (w < 120) w = 120;
					if (w > max_w) w = max_w;
					int fw = w + 2 * TILING_ACTIVE_BORDER_PX;
					if (t == focused_t) {
						out->target_scroll_x = c_cur_x - (view_w - fw) / 2.0;
						break;
					}
					c_cur_x += fw + TILING_GAP;
				}
			} else {
				double max_scroll = total_w - view_w;
				if (max_scroll < 0.0) max_scroll = 0.0;
				if (out->target_scroll_x > max_scroll) out->target_scroll_x = max_scroll;
				if (out->target_scroll_x < 0.0) out->target_scroll_x = 0.0;
			}
			if (fabs(out->scroll_x - out->target_scroll_x) > 0.5) {
				out->scroll_animating = true;
				start_anim_loop(server);
			}
		}
		wl_list_for_each(t, &server->tile_order, tile_link) {
			if (t->minimized || t->closing || t->force_floating || t->is_fullscreen || t->maximized || output_for_toplevel(t) != out || t->workspace != out->active_ws) continue;
			int w = (t->tile_width > 0) ? t->tile_width : col_w;
			int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			if (w < 120) w = 120;
			if (w > max_w) w = max_w;
			int fw = w + 2 * TILING_ACTIVE_BORDER_PX;

			double tx = out_box.x + TILING_GAP + cur_x - out->scroll_x;
			double ty = out_box.y + TILING_GAP;

			if (t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE) {
				continue;
			}
			double final_tx = out_box.x + TILING_GAP + cur_x - out->target_scroll_x;
			double use_tx = t->cross_output_anim ? final_tx : tx;
			t->target_x = use_tx;
			t->target_y = ty;
			t->pos_anim_spec = server->cfg.anims.window_movement;
			if (!t->animating_pos) {
				t->anim_x = t->scene_tree->node.x;
				t->anim_y = t->scene_tree->node.y;
			}
			int actual_fw = (t->frame_w > fw) ? t->frame_w : fw;
			bool cur_in_view = !(t->anim_x + actual_fw <= out_box.x || t->anim_x >= out_box.x + out_box.width);
			bool target_in_view = !(final_tx + actual_fw <= out_box.x || final_tx >= out_box.x + out_box.width);
			bool in_view = t->cross_output_anim || !(tx + actual_fw <= out_box.x || tx >= out_box.x + out_box.width) || cur_in_view || target_in_view;
			if (!t->hiding_after_anim) {
				wlr_scene_node_set_enabled(&t->scene_tree->node, in_view && !t->hidden_by_show_desktop);
			}
			if (in_view && (t->animating_alpha || t->anim_alpha < 0.999)) apply_toplevel_opacity(t);
			bool dx_far = fabs(t->anim_x - use_tx) > 0.5;
			bool dy_far = fabs(t->anim_y - ty) > 0.5;
			if (out->scroll_animating && !t->ws_y_anim && !t->animating_pos && !t->cross_output_anim) {
				t->anim_x = tx;
				t->vel_x = 0.0;
				dx_far = false;
			}
			if (dx_far || dy_far) {
				if (dx_far) t->ws_y_anim = false;
				t->animating_pos = true;
				clip_toplevel_to_output(t, out, &out_box);
				start_anim_loop(server);
			} else {
				t->anim_x = use_tx;
				t->anim_y = ty;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
				t->animating_pos = false;
				wlr_scene_node_set_position(&t->scene_tree->node, (int)llround(use_tx), (int)llround(ty));
				clip_toplevel_to_output(t, out, &out_box);
			}

			wlr_xdg_toplevel_set_tiled(t->xdg_toplevel, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
			wlr_xdg_toplevel_set_size(t->xdg_toplevel, w, col_h);
			cur_x += fw + TILING_GAP;
		}
	}
	wl_display_flush_clients(server->wl_display);
}

static void opacity_iter(struct wlr_scene_buffer *buffer, int sx, int sy, void *data);
static void apply_toplevel_opacity(struct wm_toplevel *t);
static void apply_overview_scale(struct wm_toplevel *t, double scale);
static void update_toplevel_decorations(struct wm_toplevel *toplevel);
static void layout_overview(struct wm_server *server);
static struct wm_toplevel *focused_wm_toplevel(struct wm_server *server);
static void sync_pointer_to_focused(struct wm_server *server, struct wm_toplevel *focused);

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

static void bar_put_px(uint32_t *px, int bw, int bh, int x, int y, uint32_t col) {
	if (x >= 0 && x < bw && y >= 0 && y < bh) px[y * bw + x] = col;
}

static void bar_fill_rect(uint32_t *px, int bw, int bh, int rx, int ry, int rw, int rh, uint32_t col) {
	for (int y = ry; y < ry + rh; y++) {
		for (int x = rx; x < rx + rw; x++) bar_put_px(px, bw, bh, x, y, col);
	}
}

static void ui_blend_px(uint32_t *px, int bw, int bh, int x, int y, uint32_t src_argb, double cov) {
	if (x < 0 || y < 0 || x >= bw || y >= bh || cov <= 0.001) return;
	if (cov > 1.0) cov = 1.0;
	double sa = (((src_argb >> 24) & 0xFFu) / 255.0) * cov;
	if (sa <= 0.001) return;
	double sr = (((src_argb >> 16) & 0xFFu) / 255.0) * sa;
	double sg = (((src_argb >> 8) & 0xFFu) / 255.0) * sa;
	double sb = ((src_argb & 0xFFu) / 255.0) * sa;
	uint32_t dst = px[y * bw + x];
	double da = ((dst >> 24) & 0xFFu) / 255.0;
	double dr = ((dst >> 16) & 0xFFu) / 255.0;
	double dg = ((dst >> 8) & 0xFFu) / 255.0;
	double db = (dst & 0xFFu) / 255.0;
	double inv = 1.0 - sa;
	double oa = sa + da * inv;
	double or_c = sr + dr * inv;
	double og_c = sg + dg * inv;
	double ob_c = sb + db * inv;
	if (oa > 1.0) oa = 1.0;
	if (or_c > oa) or_c = oa;
	if (og_c > oa) og_c = oa;
	if (ob_c > oa) ob_c = oa;
	px[y * bw + x] = ((uint32_t)llround(oa * 255.0) << 24) |
		((uint32_t)llround(or_c * 255.0) << 16) |
		((uint32_t)llround(og_c * 255.0) << 8) |
		(uint32_t)llround(ob_c * 255.0);
}

static void ui_fill_rounded_rect(uint32_t *px, int bw, int bh, int rx, int ry, int rw, int rh, int rad, uint32_t col) {
	if (rw <= 0 || rh <= 0) return;
	int max_r = (rw < rh ? rw : rh) / 2;
	if (rad < 0) rad = 0;
	if (rad > max_r) rad = max_r;
	int x0 = rx < 0 ? 0 : rx;
	int y0 = ry < 0 ? 0 : ry;
	int x1 = rx + rw > bw ? bw : rx + rw;
	int y1 = ry + rh > bh ? bh : ry + rh;
	for (int y = y0; y < y1; y++) {
		int ly = y - ry;
		if (rad > 0 && ly >= rad && ly < rh - rad) {
			for (int x = x0; x < x1; x++) ui_blend_px(px, bw, bh, x, y, col, 1.0);
			continue;
		}
		for (int x = x0; x < x1; x++) {
			int lx = x - rx;
			double dx = 0.0, dy = 0.0;
			if (lx < rad) dx = (rad - 0.5) - lx;
			else if (lx >= rw - rad) dx = lx - (rw - rad - 0.5);
			if (ly < rad) dy = (rad - 0.5) - ly;
			else if (ly >= rh - rad) dy = ly - (rh - rad - 0.5);
			double cov = 1.0;
			if (dx > 0.0 && dy > 0.0) {
				double dist = sqrt(dx * dx + dy * dy);
				cov = (double)rad - dist + 0.5;
				if (cov < 0.0) cov = 0.0;
				if (cov > 1.0) cov = 1.0;
			}
			if (cov > 0.001) ui_blend_px(px, bw, bh, x, y, col, cov);
		}
	}
}

static void ui_stroke_rounded_rect(uint32_t *px, int bw, int bh, int rx, int ry, int rw, int rh, int rad, uint32_t col) {
	if (rw <= 2 || rh <= 2) return;
	int max_r = (rw < rh ? rw : rh) / 2;
	if (rad < 0) rad = 0;
	if (rad > max_r) rad = max_r;
	int x0 = rx < 0 ? 0 : rx;
	int y0 = ry < 0 ? 0 : ry;
	int x1 = rx + rw > bw ? bw : rx + rw;
	int y1 = ry + rh > bh ? bh : ry + rh;
	for (int y = y0; y < y1; y++) {
		int ly = y - ry;
		for (int x = x0; x < x1; x++) {
			int lx = x - rx;
			double dx = 0.0, dy = 0.0;
			if (lx < rad) dx = (rad - 0.5) - lx;
			else if (lx >= rw - rad) dx = lx - (rw - rad - 0.5);
			if (ly < rad) dy = (rad - 0.5) - ly;
			else if (ly >= rh - rad) dy = ly - (rh - rad - 0.5);
			double cov = 0.0;
			if (dx > 0.0 && dy > 0.0) {
				double dist = sqrt(dx * dx + dy * dy);
				double outer = (double)rad - dist + 0.5;
				double inner = dist - (double)(rad - 1) + 0.5;
				if (outer < 0.0) outer = 0.0;
				if (outer > 1.0) outer = 1.0;
				if (inner < 0.0) inner = 0.0;
				if (inner > 1.0) inner = 1.0;
				cov = outer < inner ? outer : inner;
			} else if (lx == 0 || lx == rw - 1 || ly == 0 || ly == rh - 1) {
				cov = 1.0;
			}
			if (cov > 0.001) ui_blend_px(px, bw, bh, x, y, col, cov);
		}
	}
}

static void ui_blend_hline(uint32_t *px, int bw, int bh, int x, int y, int len, uint32_t col) {
	if (y < 0 || y >= bh || len <= 0) return;
	for (int i = 0; i < len; i++) ui_blend_px(px, bw, bh, x + i, y, col, 1.0);
}

static void draw_rounded_panel_bg(uint32_t *px, int w, int h, const float *canvas_col, const float *accent_col, int rad);


static struct wlr_buffer *render_bar_buffer(struct wm_server *server, struct wm_output *out, int w) {
	(void)out;
	int h = BAR_H;
	if (w <= 0) return NULL;
	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return NULL;
	uint32_t *px = (uint32_t *)raw;

	float bg[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.90f};
	float bdr[4] = {0.58f, 0.54f, 0.49f, 0.35f};
	int rad = server->cfg.corner_radius > 0 ? server->cfg.corner_radius : 7;
	if (rad > 7) rad = 7;
	if (rad > h / 2) rad = h / 2;
	if (rad > w / 2) rad = w / 2;

	uint32_t bg_u32 = ((uint32_t)llround(bg[3] * 255.0) << 24) |
		((uint32_t)llround(bg[0] * bg[3] * 255.0) << 16) |
		((uint32_t)llround(bg[1] * bg[3] * 255.0) << 8) |
		(uint32_t)llround(bg[2] * bg[3] * 255.0);
	uint32_t bdr_u32 = ((uint32_t)llround(bdr[3] * 255.0) << 24) |
		((uint32_t)llround(bdr[0] * bdr[3] * 255.0) << 16) |
		((uint32_t)llround(bdr[1] * bdr[3] * 255.0) << 8) |
		(uint32_t)llround(bdr[2] * bdr[3] * 255.0);
	for (int y = 0; y < h; y++) {
		uint32_t *row = px + y * w;
		if (y < h - rad && w > 2) {
			row[0] = bdr_u32;
			for (int x = 1; x < w - 1; x++) row[x] = bg_u32;
			row[w - 1] = bdr_u32;
			continue;
		}
		for (int x = 0; x < w; x++) {
			if (x >= rad && x < w - rad) {
				row[x] = (y == h - 1) ? bdr_u32 : bg_u32;
				continue;
			}
			double dy = y - (h - rad - 0.5);
			double dx = (x < rad) ? ((rad - 0.5) - x) : (x - (w - rad - 0.5));
			double dist = sqrt(dx * dx + dy * dy);
			double outer_cov = (double)rad - dist + 0.5;
			if (outer_cov < 0.0) outer_cov = 0.0;
			if (outer_cov > 1.0) outer_cov = 1.0;
			double inner_cov = dist - (double)(rad - 1) + 0.5;
			if (inner_cov < 0.0) inner_cov = 0.0;
			if (inner_cov > 1.0) inner_cov = 1.0;
			double bdr_cov = outer_cov < inner_cov ? outer_cov : inner_cov;
			if (outer_cov > 0.001) {
				double bg_cov = outer_cov - bdr_cov;
				if (bg_cov < 0.0) bg_cov = 0.0;
				double rf = bg[0] * bg[3] * bg_cov + bdr[0] * bdr[3] * bdr_cov;
				double gf = bg[1] * bg[3] * bg_cov + bdr[1] * bdr[3] * bdr_cov;
				double bf = bg[2] * bg[3] * bg_cov + bdr[2] * bdr[3] * bdr_cov;
				double af = bg[3] * bg_cov + bdr[3] * bdr_cov;
				uint8_t A = (uint8_t)llround(fmin(1.0, af) * 255.0);
				uint8_t R = (uint8_t)llround(fmin(1.0, rf) * 255.0);
				uint8_t G = (uint8_t)llround(fmin(1.0, gf) * 255.0);
				uint8_t B = (uint8_t)llround(fmin(1.0, bf) * 255.0);
				row[x] = ((uint32_t)A << 24) | ((uint32_t)R << 16) | ((uint32_t)G << 8) | B;
			}
		}
	}

	int64_t now_ram_ms = monotonic_ms();
	if (server->cached_ram_ms == 0 || now_ram_ms - server->cached_ram_ms >= 1000) {
		FILE *mf = fopen("/proc/meminfo", "r");
		if (mf) {
			long mem_total = 0, mem_avail = 0;
			char line[128];
			while (fgets(line, sizeof(line), mf)) {
				if (sscanf(line, "MemTotal: %ld kB", &mem_total) == 1) continue;
				if (sscanf(line, "MemAvailable: %ld kB", &mem_avail) == 1) continue;
			}
			fclose(mf);
			if (mem_total > 0) server->cached_ram_gib = (double)(mem_total - mem_avail) / (1024.0 * 1024.0);
		}
		server->cached_ram_ms = now_ram_ms;
	}
	double used_gib = server->cached_ram_gib;

	char ram_txt[32];
	snprintf(ram_txt, sizeof(ram_txt), "%.1f GiB", used_gib);

	const char *layout_code = (server->kb_layout == 1) ? "RU" : "US";
	struct wlr_keyboard *kb = wlr_seat_get_keyboard(server->seat);
	if (kb && kb->keymap) {
		xkb_layout_index_t grp = kb->modifiers.group;
		const char *lname = xkb_keymap_layout_get_name(kb->keymap, grp);
		if (lname) {
			if (strcasestr(lname, "Russian")) layout_code = "RU";
			else if (strcasestr(lname, "English")) layout_code = "US";
		}
	}

	time_t now = time(NULL);
	struct tm tm_now;
	localtime_r(&now, &tm_now);
	char time_str[16];
	strftime(time_str, sizeof(time_str), "%H:%M", &tm_now);

	int vol = __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE);
	char vol_txt[24];
	if (vol >= 0) snprintf(vol_txt, sizeof(vol_txt), "%d%%", vol);
	else snprintf(vol_txt, sizeof(vol_txt), "--%%");

#ifndef HAVE_PANGO
	uint32_t fg = 0xFFE6E4E0;
	fb_draw_text(px, w, w, h, 18, 4, 2, fg, ram_txt);
	char center_txt[32];
	snprintf(center_txt, sizeof(center_txt), "%s  %s", time_str, layout_code);
	int cw = (int)strlen(center_txt) * 12;
	fb_draw_text(px, w, w, h, (w - cw) / 2 + BAR_CENTER_OFFSET, 4, 2, fg, center_txt);
	int min_count = 0;
	struct wm_toplevel *mt;
	wl_list_for_each(mt, &server->toplevels, link) {
		if (mt->minimized) min_count++;
	}
	int total_tray = server->tray_count + min_count;
	int tray_w = total_tray > 0 ? (total_tray * 22 + 8) : 0;
	int vw = (int)strlen(vol_txt) * 12;
	fb_draw_text(px, w, w, h, w - tray_w - vw - 18, 4, 2, fg, vol_txt);
#else
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(15.5, false);
	pango_layout_set_font_description(layout, desc);
	cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);

	pango_layout_set_text(layout, ram_txt, -1);
	int rw = 0, rh = 0;
	pango_layout_get_pixel_size(layout, &rw, &rh);
	cairo_move_to(cr, 18, (h - rh) / 2);
	pango_cairo_show_layout(cr, layout);

	char center_txt[32];
	snprintf(center_txt, sizeof(center_txt), "%s  %s", time_str, layout_code);
	pango_layout_set_text(layout, center_txt, -1);
	int cw = 0, ch = 0;
	pango_layout_get_pixel_size(layout, &cw, &ch);
	cairo_move_to(cr, (w - cw) / 2 + BAR_CENTER_OFFSET, (h - ch) / 2);
	pango_cairo_show_layout(cr, layout);

	int min_count = 0;
	struct wm_toplevel *mt;
	wl_list_for_each(mt, &server->toplevels, link) {
		if (mt->minimized) min_count++;
	}
	int total_tray = server->tray_count + min_count;
	int tray_w = total_tray > 0 ? (total_tray * 22 + 8) : 0;
	pango_layout_set_text(layout, vol_txt, -1);
	int vw = 0, vh = 0;
	pango_layout_get_pixel_size(layout, &vw, &vh);
	cairo_move_to(cr, w - tray_w - vw - 18, (h - vh) / 2);
	pango_cairo_show_layout(cr, layout);

	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	int slot_i = 0;
	for (int ti = 0; ti < server->tray_count; ti++, slot_i++) {
		int ix0 = w - 14 - (total_tray - slot_i) * 22 + 4;
		int iy0 = (h - 16) / 2;
		struct wlr_buffer *ib = server->tray_items[ti].icon_buf;
		if (ib && ib->impl == &pixel_buffer_impl) {
			struct wm_pixel_buffer *pb = wl_container_of(ib, pb, base);
			const uint8_t *src_px = pb->data;
			for (int dy = 0; dy < 16; dy++) {
				int px_y = iy0 + dy;
				if (px_y < 0 || px_y >= h) continue;
				int sy = (dy * pb->height) >> 4;
				const uint8_t *srow = src_px + (size_t)sy * pb->stride;
				uint32_t *drow = px + (size_t)px_y * w;
				for (int dx = 0; dx < 16; dx++) {
					int px_x = ix0 + dx;
					if (px_x < 0 || px_x >= w) continue;
					int sx = (dx * pb->width) >> 4;
					const uint8_t *sp = srow + (size_t)sx * 4;
					uint8_t sa = sp[3];
					if (sa == 0) continue;
					uint32_t dst = drow[px_x];
					uint32_t inv = 255U - sa;
					uint32_t oa = sa + ((((dst >> 24) & 0xFFU) * inv * 257U) >> 16);
					uint32_t or_ = sp[2] + ((((dst >> 16) & 0xFFU) * inv * 257U) >> 16);
					uint32_t og = sp[1] + ((((dst >> 8) & 0xFFU) * inv * 257U) >> 16);
					uint32_t ob_ = sp[0] + (((dst & 0xFFU) * inv * 257U) >> 16);
					drow[px_x] = (oa << 24) | (or_ << 16) | (og << 8) | ob_;
				}
			}
		} else {
			bar_fill_rect(px, w, h, ix0 + 3, iy0 + 3, 10, 10, 0xFFAAAAAA);
		}
	}
	wl_list_for_each(mt, &server->toplevels, link) {
		if (!mt->minimized) continue;
		int ix0 = w - 14 - (total_tray - slot_i) * 22 + 4;
		int iy0 = (h - 16) / 2;
		if (!mt->icon_buf && !mt->icon_searched && mt->xdg_toplevel && mt->xdg_toplevel->app_id) {
			mt->icon_buf = load_app_icon_buffer(mt->xdg_toplevel->app_id);
			mt->icon_searched = true;
		}
		struct wlr_buffer *ib = mt->icon_buf;
		if (ib && ib->impl == &pixel_buffer_impl) {
			struct wm_pixel_buffer *pb = wl_container_of(ib, pb, base);
			const uint8_t *src_px = pb->data;
			for (int dy = 0; dy < 16; dy++) {
				int px_y = iy0 + dy;
				if (px_y < 0 || px_y >= h) continue;
				int sy = (dy * pb->height) >> 4;
				const uint8_t *srow = src_px + (size_t)sy * pb->stride;
				uint32_t *drow = px + (size_t)px_y * w;
				for (int dx = 0; dx < 16; dx++) {
					int px_x = ix0 + dx;
					if (px_x < 0 || px_x >= w) continue;
					int sx = (dx * pb->width) >> 4;
					const uint8_t *sp = srow + (size_t)sx * 4;
					uint8_t sa = sp[3];
					if (sa == 0) continue;
					uint32_t dst = drow[px_x];
					uint32_t inv = 255U - sa;
					uint32_t oa = sa + ((((dst >> 24) & 0xFFU) * inv * 257U) >> 16);
					uint32_t or_ = sp[2] + ((((dst >> 16) & 0xFFU) * inv * 257U) >> 16);
					uint32_t og = sp[1] + ((((dst >> 8) & 0xFFU) * inv * 257U) >> 16);
					uint32_t ob_ = sp[0] + (((dst & 0xFFU) * inv * 257U) >> 16);
					drow[px_x] = (oa << 24) | (or_ << 16) | (og << 8) | ob_;
				}
			}
		} else {
			draw_placeholder_app_icon(px, w, h, ix0, iy0, 16);
		}
		bar_fill_rect(px, w, h, ix0 + 6, h - 3, 4, 2, 0xFFE66B80);
		slot_i++;
	}

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw;
	buf->width = w;
	buf->height = h;
	buf->stride = stride;
	return &buf->base;
}

static void update_output_bar(struct wm_server *server, struct wm_output *out) {
	if (output_has_fullscreen(server, out) || (server->lock_active && !server->lock_closing)) {
		if (out->bar_node) wlr_scene_node_set_enabled(&out->bar_node->node, false);
		return;
	}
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
	wlr_scene_node_set_enabled(&out->bar_node->node, true);
	wlr_scene_node_set_position(&out->bar_node->node, ob.x, ob.y);
	wlr_scene_node_place_above(&out->bar_node->node, &server->bg_tree->node);
	if (server->overview_tree) wlr_scene_node_place_above(&out->bar_node->node, &server->overview_tree->node);
	if (server->lock_closing && server->lock_tree) {
		wlr_scene_node_place_above(&out->bar_node->node, &server->lock_tree->node);
	}
}

static void apply_output_warmth(struct wm_server *server, struct wm_output *out);
static void tray_redraw_bars(struct wm_server *server);
static void poll_cc_async(struct wm_server *server);
static void apply_output_config_mode_ex(struct wm_server *server, struct wlr_output *wlr_output, bool force_commit);
static void apply_output_config_mode(struct wm_server *server, struct wlr_output *wlr_output);
static void update_output_manager_config(struct wm_server *server);
static void render_tray_menu_ui(struct wm_server *server);

static int bar_timer_cb(void *data) {
	struct wm_server *server = data;
	server->bar_tick++;
	static int prev_min = -1;
	static int prev_vol = -2;
	static xkb_layout_index_t prev_lay = 999;
	static int prev_tray = -1;
	static int prev_lock_min = -1;
	time_t now_t = time(NULL);
	struct tm tm_now;
	localtime_r(&now_t, &tm_now);
	if (server->lock_active && tm_now.tm_min != prev_lock_min) {
		prev_lock_min = tm_now.tm_min;
		render_lock_screen(server);
	} else if (!server->lock_active) {
		prev_lock_min = -1;
	}
	int cur_vol = __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE);
	int min_cnt = 0;
	struct wm_toplevel *mt;
	wl_list_for_each(mt, &server->toplevels, link) { if (mt->minimized) min_cnt++; }
	int cur_tray = server->tray_count + min_cnt;
	bool need_bar_redraw = (tm_now.tm_min != prev_min) || (cur_vol != prev_vol) ||
	                       (server->kb_layout != prev_lay) || (cur_tray != prev_tray) ||
	                       (server->bar_tick % 5 == 0);
	if (need_bar_redraw) {
		prev_min = tm_now.tm_min;
		prev_vol = cur_vol;
		prev_lay = server->kb_layout;
		prev_tray = cur_tray;
	}
	bool any_bar = false;
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (out->bar_enabled && !output_has_fullscreen(server, out) && (!server->lock_active || server->lock_closing)) {
			any_bar = true;
			if (need_bar_redraw) update_output_bar(server, out);
		}
	}
	if (server->sys_active && (server->bar_tick % 2 == 0)) poll_sys_async(server);
	if (server->cc_active && (server->bar_tick % 2 == 0)) {
		poll_cc_async(server);
	}
	if (server->vol_active && server->vol_drag_row < 0 && !server->vol_cmd_pending &&
	    (monotonic_ms() - server->vol_last_cmd_ms >= 300) && (server->bar_tick % 2 == 0)) {
		poll_mixer_async(server);
	} else if (any_bar && !all_outputs_fullscreen(server) && (!server->lock_active || server->lock_closing) && !server->vol_cmd_pending && (monotonic_ms() - server->vol_last_cmd_ms >= 300) && server->bar_tick >= 4 && (server->bar_tick % 2 == 0)) {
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

static int autostart_timer_cb(void *data) {
	struct wm_server *server = data;
	if (server->autostart_next_idx < server->cfg.autostart_count) {
		spawn_command_async(server, server->cfg.autostart[server->autostart_next_idx++]);
	}
	if (server->autostart_next_idx < server->cfg.autostart_count && server->autostart_timer) {
		wl_event_source_timer_update(server->autostart_timer, 350);
	}
	return 0;
}

static void wm_save_tile_slot(struct wm_server *server, struct wm_toplevel *t, struct wm_output *out, int ws);
static int wm_find_tile_slot(const struct wm_toplevel *t, struct wm_output *out, int ws);
static void wm_place_tile_at_slot(struct wm_server *server, struct wm_toplevel *t, struct wm_output *out, int ws, int target_idx);
static void effective_deco_insets(struct wm_server *server, struct wm_toplevel *toplevel, int *bpx_out, int *tbh_out);
static void process_cursor_motion(struct wm_server *server, uint32_t time);

static int anim_timer_cb(void *data) {
	struct wm_server *server = data;
	if (server->session && !server->session->active) return 0;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	double dt = (now.tv_sec - server->last_anim_time.tv_sec) +
		(now.tv_nsec - server->last_anim_time.tv_nsec) / 1e9;
	server->last_anim_time = now;
	if (dt <= 0.0 || dt > 0.05) dt = 0.008;

	bool any_active = false;

	if ((server->lock_active || server->lock_closing) && server->lock_tree && server->lock_animating_alpha) {
		double l_ta = server->lock_closing ? 0.0 : 1.0;
		server->lock_animating_alpha = step_spring(&server->lock_alpha, l_ta, &server->lock_vel_alpha, &server->cfg.anims.overview_open_close, dt);
		float a = (float)server->lock_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		wlr_scene_node_for_each_buffer(&server->lock_tree->node, opacity_iter, &a);
		if (server->lock_animating_alpha) {
			any_active = true;
		} else if (server->lock_closing) {
			server->lock_closing = false;
			server->lock_active = false;
			server->lock_output = NULL;
			if (server->lock_tree) {
				wlr_scene_node_destroy(&server->lock_tree->node);
				server->lock_tree = NULL;
			}
			if (server->lock_wp_buf) {
				wlr_buffer_unlock(server->lock_wp_buf);
				server->lock_wp_buf = NULL;
				server->cur_lock_wp_path[0] = '\0';
			}
			sync_fullscreen_bar_nodes(server);
			struct wm_toplevel *ft = server->lock_prev_focus;
			server->lock_prev_focus = NULL;
			if (!ft || ft->minimized || ft->closing) {
				ft = NULL;
				struct wm_output *co = current_cursor_output(server);
				struct wm_toplevel *cand;
				wl_list_for_each(cand, &server->toplevels, link) {
					if (!cand->minimized && !cand->closing && (!co || (output_for_toplevel(cand) == co && cand->workspace == co->active_ws))) {
						ft = cand;
						break;
					}
				}
			}
			if (ft) focus_toplevel(ft);
			if (!any_output_fullscreen(server)) schedule_malloc_trim(server);
		}
	}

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
			if (out->desktop_tree) {
				int sy_px = (int)llround(out->ws_scroll_y);
				wlr_scene_node_set_position(&out->desktop_tree->node, 0, -sy_px);
				if (server->desktop_dragging) {
					int ws_off = out->active_ws * out->desktop_ws_stride - sy_px;
					for (int di = 0; di < server->desktop_item_count; di++) {
						if (server->desktop_items[di].selected &&
						    server->desktop_items[di].output == out &&
						    server->desktop_items[di].tree) {
							wlr_scene_node_set_position(&server->desktop_items[di].tree->node,
								server->desktop_items[di].x,
								server->desktop_items[di].y - ws_off);
						}
					}
				}
			}
			if (out->ws_scroll_animating) any_active = true;
			else sync_pointer_to_focused(server, focused_wm_toplevel(server));
		}
		if (out->scroll_animating) {
			double prev_sx = out->scroll_x;
			out->scroll_animating = step_spring(
				&out->scroll_x,
				out->target_scroll_x,
				&out->scroll_vx,
				&server->cfg.anims.horizontal_view_movement,
				dt
			);
			double scroll_delta = prev_sx - out->scroll_x;
			if (!server->overview_mode && out->tiling_mode && fabs(scroll_delta) > 0.0001) {
				struct wm_toplevel *st;
				wl_list_for_each(st, &server->tile_order, tile_link) {
					if (st->minimized || st->closing || st->force_floating || st->is_fullscreen || st->maximized || output_for_toplevel(st) != out || st->workspace != out->active_ws) continue;
					if (st == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE) continue;
					if (st->animating_pos && !st->ws_y_anim && !st->cross_output_anim) {
						st->anim_x += scroll_delta;
					}
				}
			}
			if (out->scroll_animating) any_active = true;
			else sync_pointer_to_focused(server, focused_wm_toplevel(server));
		}
	}

	{
		bool any_tile_w_changed = false;
		struct wm_toplevel *tw_it;
		wl_list_for_each(tw_it, &server->toplevels, link) {
			if (tw_it->animating_tile_w) {
				struct wm_anim_spec tw_spec = server->cfg.anims.window_resize;
				if (tw_spec.stiffness < 2600.0) tw_spec.stiffness = 2800.0;
				if (tw_spec.damping_ratio > 0.92) tw_spec.damping_ratio = 0.90;
				tw_spec.epsilon = 1.5;
				tw_it->animating_tile_w = step_spring(&tw_it->anim_tile_w, tw_it->target_tile_w, &tw_it->vel_tile_w, &tw_spec, dt);
				int nw = (int)llround(tw_it->anim_tile_w);
				if (!tw_it->animating_tile_w) nw = (int)llround(tw_it->target_tile_w);
				if (nw != tw_it->tile_width) {
					tw_it->tile_width = nw;
					any_tile_w_changed = true;
				}
				if (tw_it->animating_tile_w) any_active = true;
			}
		}
		if (any_tile_w_changed) {
			if (!server->overview_mode) {
				layout_tiling(server, focused_wm_toplevel(server));
			} else {
				wl_list_for_each(tw_it, &server->toplevels, link) {
					if (tw_it->closing || tw_it->minimized || !toplevel_is_tiled(tw_it)) continue;
					struct wm_output *tout = output_for_toplevel(tw_it);
					if (tout && tw_it->xdg_toplevel) {
						int tile_cw, tile_ch;
						get_tile_content_size(tw_it, tout, &tile_cw, &tile_ch);
						if (tw_it->xdg_toplevel->scheduled.width != tile_cw || tw_it->xdg_toplevel->scheduled.height != tile_ch) {
							wlr_xdg_toplevel_set_size(tw_it->xdg_toplevel, tile_cw, tile_ch);
						}
					}
				}
				wl_display_flush_clients(server->wl_display);
				layout_overview(server);
			}
		}
	}
	if (!server->overview_mode) {
		wl_list_for_each(out, &server->outputs, link) {
			if (!out->tiling_mode) continue;
			struct wlr_box out_box;
			effective_output_box(server, out, &out_box);
			int count = 0;
			struct wm_toplevel *t, *first_t = NULL;
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (!t->minimized && !t->closing && !t->force_floating && !t->is_fullscreen && !t->maximized && output_for_toplevel(t) == out && t->workspace == out->active_ws) {
					if (!first_t) first_t = t;
					count++;
				}
			}
			if (count == 0) continue;
			int col_w = (int)llround((out_box.width - 2 * TILING_GAP) * server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
			if (col_w < 120) col_w = 120;
			int full_col_w = col_w + 2 * TILING_ACTIVE_BORDER_PX;

			double cur_x = 0.0;
			if (count == 1 && first_t) {
				int w = (first_t->tile_width > 0) ? first_t->tile_width : col_w;
				int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
				if (w < 120) w = 120;
				if (w > max_w) w = max_w;
				int fw = w + 2 * TILING_ACTIVE_BORDER_PX;
				double view_w = out_box.width - 2 * TILING_GAP;
				if (fw < view_w) cur_x = (view_w - fw) / 2.0;
			}
			int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (t->minimized || t->closing || t->force_floating || t->is_fullscreen || t->maximized || output_for_toplevel(t) != out || t->workspace != out->active_ws) continue;
				if (t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE) continue;
				int w = (t->tile_width > 0) ? t->tile_width : col_w;
				if (w < 120) w = 120;
				if (w > max_w) w = max_w;
				int fw = w + 2 * TILING_ACTIVE_BORDER_PX;
				t->target_x = out_box.x + TILING_GAP + cur_x - (t->cross_output_anim ? out->target_scroll_x : out->scroll_x);
				t->target_y = out_box.y + TILING_GAP;
				if ((out->scroll_animating || abs(t->scene_tree->node.x - (int)llround(t->target_x)) >= 1) && (!t->animating_pos || t->ws_y_anim) && !t->cross_output_anim && !(t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE)) {
					t->anim_x = t->target_x;
					t->vel_x = 0.0;
					if (!t->animating_pos) {
						t->anim_y = t->target_y;
						t->animating_pos = false;
					}
					int actual_fw = (t->frame_w > fw) ? t->frame_w : fw;
					bool in_view = !(t->anim_x + actual_fw <= out_box.x || t->anim_x >= out_box.x + out_box.width);
					if (!t->hiding_after_anim) wlr_scene_node_set_enabled(&t->scene_tree->node, in_view && !t->hidden_by_show_desktop);
					wlr_scene_node_set_position(&t->scene_tree->node, (int)llround(t->anim_x), (int)llround(t->anim_y));
					clip_toplevel_to_output(t, out, &out_box);
					if (in_view && (t->animating_alpha || t->anim_alpha < 0.999)) apply_toplevel_opacity(t);
				}
				cur_x += fw + TILING_GAP;
			}
			(void)full_col_w;
		}
	}

	if (server->resize_outline && server->resize_outline->node.enabled) {
		for (int i = 0; i < 4; i++) {
			if (server->resize_borders[i]) wlr_scene_rect_set_color(server->resize_borders[i], server->cfg.accent_color);
		}
	}
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->animating_alpha) {
			struct wm_anim_spec fade_spec = { .stiffness = 1520.0, .damping_ratio = 0.92, .epsilon = 0.001 };
			t->animating_alpha = step_spring(&t->anim_alpha, t->target_alpha, &t->vel_alpha, &fade_spec, dt);
			apply_toplevel_opacity(t);
			if (t->animating_alpha) {
				any_active = true;
			} else if (t->closing) {
				t->animating_pos = false;
				t->hiding_after_anim = true;
				t->anim_alpha = 0.0;
				if (t->scene_tree) wlr_scene_node_set_enabled(&t->scene_tree->node, false);
				if (t->xdg_toplevel) wlr_xdg_toplevel_send_close(t->xdg_toplevel);
			}
		}
		if (t->animating_pos) {
			bool ax = false;
			if (t->ws_y_anim) {
				t->anim_x = t->target_x;
				t->vel_x = 0.0;
			} else {
				ax = step_spring(&t->anim_x, t->target_x, &t->vel_x, &t->pos_anim_spec, dt);
			}
			bool ay = step_spring(&t->anim_y, t->target_y, &t->vel_y, &t->pos_anim_spec, dt);
			t->animating_pos = ax || ay;
			if (!t->animating_pos) {
				t->ws_y_anim = false;
				t->cross_output_anim = false;
			}
			int nx = (int)llround(t->anim_x);
			int ny = (int)llround(t->anim_y);
			struct wm_output *tout = output_for_toplevel(t);
			bool pos_changed = (nx != t->scene_tree->node.x || ny != t->scene_tree->node.y);
			if (pos_changed) {
				wlr_scene_node_set_position(&t->scene_tree->node, nx, ny);
			}
			if (tout && tout->tiling_mode && !server->overview_mode && !t->hiding_after_anim && !t->minimized && !t->closing &&
			    !(t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE) &&
			    (pos_changed || !t->animating_pos)) {
				struct wlr_box ob;
				effective_output_box(server, tout, &ob);
				int check_fw = t->frame_w > 0 ? t->frame_w : 120;
				bool in_view = (t->cross_output_anim || !(nx + check_fw <= ob.x || nx >= ob.x + ob.width)) && !t->hidden_by_show_desktop;
				wlr_scene_node_set_enabled(&t->scene_tree->node, in_view);
				if (in_view) clip_toplevel_to_output(t, tout, &ob);
			}
			if (t->animating_pos) {
				any_active = true;
			} else {
				if (t->hiding_after_anim) {
					t->hiding_after_anim = false;
					wlr_scene_node_set_enabled(&t->scene_tree->node, false);
					if (!toplevel_is_tiled(t) && t->has_pre_tile_geo && !t->is_fullscreen && !t->maximized) {
						wlr_scene_node_set_position(&t->scene_tree->node, t->pre_tile_geo.x, t->pre_tile_geo.y);
					}
				}
				sync_pointer_to_focused(server, focused_wm_toplevel(server));
			}
		}
	}

	struct wm_anim_spec ui_spec = { .stiffness = 1520.0, .damping_ratio = 0.92, .epsilon = 0.001 };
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
				for (int si = 0; si < LAUNCHER_MAX_VISIBLE; si++) {
					server->launcher_icon_nodes[si] = NULL;
					server->launcher_icon_app_idx[si] = -1;
				}
				if (!any_output_fullscreen(server)) schedule_malloc_trim(server);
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
			for (int di = 0; di < server->sw_min_dot_count; di++) {
				if (server->sw_min_dots[di]) {
					float da = COL_SW_MIN_DOT[3] * a;
					float p[4] = {COL_SW_MIN_DOT[0]*da, COL_SW_MIN_DOT[1]*da, COL_SW_MIN_DOT[2]*da, da};
					wlr_scene_rect_set_color(server->sw_min_dots[di], p);
				}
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
					server->sw_min_dot_count = 0;
					memset(server->sw_min_dots, 0, sizeof(server->sw_min_dots));
				}
			}
		}
	}
	if (server->ov_animating_scale) {
		double target_al = server->ov_closing ? 0.0 : 1.0;
		server->ov_animating_scale = step_spring(&server->ov_alpha, target_al, &server->ov_vel_alpha, &ui_spec, dt);
		if (!server->ov_animating_scale) server->ov_alpha = target_al;
		float a = (float)server->ov_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->overview_tree) {
			wlr_scene_node_for_each_buffer(&server->overview_tree->node, opacity_iter, &a);
			struct wm_output *oo;
			wl_list_for_each(oo, &server->outputs, link) {
				if (oo->ov_bg_rect) {
					float bgc[4] = {server->cfg.canvas_color[0] * 0.7f, server->cfg.canvas_color[1] * 0.7f, server->cfg.canvas_color[2] * 0.7f, 0.94f * a};
					float bgp[4] = {bgc[0]*bgc[3], bgc[1]*bgc[3], bgc[2]*bgc[3], bgc[3]};
					wlr_scene_rect_set_color(oo->ov_bg_rect, bgp);
				}
				if (oo->ov_ws_bdr_rect) {
					float bc[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.80f * a};
					float bp[4] = {bc[0]*bc[3], bc[1]*bc[3], bc[2]*bc[3], bc[3]};
					wlr_scene_rect_set_color(oo->ov_ws_bdr_rect, bp);
				}
				for (int wi = 0; wi < MAX_WORKSPACES; wi++) {
					if (oo->ov_ws_bg_rects[wi]) {
						float wc[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.95f * a};
						float wp[4] = {wc[0]*wc[3], wc[1]*wc[3], wc[2]*wc[3], wc[3]};
						wlr_scene_rect_set_color(oo->ov_ws_bg_rects[wi], wp);
					}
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
				struct wm_output *oo;
				wl_list_for_each(oo, &server->outputs, link) {
					oo->ov_bg_rect = NULL;
					oo->ov_ws_bdr_rect = NULL;
					memset(oo->ov_ws_bg_rects, 0, sizeof(oo->ov_ws_bg_rects));
				}
			}
		}
	}

	if ((server->cc_active || server->cc_closing) && server->cc_tree) {
		if (server->cc_animating) {
			server->cc_animating = step_spring(&server->cc_anim_y, server->cc_target_y, &server->cc_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->cc_tree->node, server->cc_x, (int)llround(server->cc_anim_y));
			if (server->cc_animating) any_active = true;
		}
		if (server->cc_animating_alpha) {
			double cc_ta = server->cc_closing ? 0.0 : 1.0;
			server->cc_animating_alpha = step_spring(&server->cc_alpha, cc_ta, &server->cc_vel_alpha, &ui_spec, dt);
			float a = (float)server->cc_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->cc_tree->node, opacity_iter, &a);
			if (server->cc_animating_alpha) {
				any_active = true;
			} else if (server->cc_closing) {
				server->cc_closing = false;
				server->cc_active = false;
				server->cc_output = NULL;
				if (server->cc_tree) {
					wlr_scene_node_destroy(&server->cc_tree->node);
					server->cc_tree = NULL;
					server->cc_buf = NULL;
				}
				if (!any_output_fullscreen(server)) schedule_malloc_trim(server);
			}
		}
		if (server->cc_active && !server->cc_closing) {
			struct wm_anim_spec btn_spec = { .stiffness = 2000.0, .damping_ratio = 0.90, .epsilon = 0.01 };
			bool btn_changed = false;
			for (int bi = 0; bi < 4; bi++) {
				double ht = (server->cc_hover_btn == bi) ? 1.0 : 0.0;
				if (fabs(server->cc_btn_anim[bi] - ht) > 0.01 || fabs(server->cc_btn_vel[bi]) > 0.01) {
					step_spring(&server->cc_btn_anim[bi], ht, &server->cc_btn_vel[bi], &btn_spec, dt);
					btn_changed = true;
					any_active = true;
				}
				if (fabs(server->cc_btn_press[bi]) > 0.01 || fabs(server->cc_btn_pvel[bi]) > 0.01) {
					step_spring(&server->cc_btn_press[bi], 0.0, &server->cc_btn_pvel[bi], &btn_spec, dt);
					btn_changed = true;
					any_active = true;
				}
			}
			if (btn_changed) render_control_center_ui(server);
		}
	}
	if (server->notif_tree && server->notif_slot_count > 0) {
		for (int si = 0; si < server->notif_slot_count; ) {
			if (server->notif_slots[si].anim_x) {
				server->notif_slots[si].anim_x = step_spring(&server->notif_slots[si].x, server->notif_slots[si].target_x, &server->notif_slots[si].vx, &ui_spec, dt);
			}
			if (server->notif_slots[si].anim_y) {
				server->notif_slots[si].anim_y = step_spring(&server->notif_slots[si].y, server->notif_slots[si].target_y, &server->notif_slots[si].vy, &ui_spec, dt);
			}
			if (server->notif_slots[si].anim_a) {
				server->notif_slots[si].anim_a = step_spring(&server->notif_slots[si].alpha, server->notif_slots[si].target_alpha, &server->notif_slots[si].va, &ui_spec, dt);
			}
			if (server->notif_slots[si].sb) {
				wlr_scene_node_set_position(&server->notif_slots[si].sb->node, (int)llround(server->notif_slots[si].x), (int)llround(server->notif_slots[si].y));
				float a = (float)server->notif_slots[si].alpha;
				if (a < 0.0f) a = 0.0f;
				if (a > 1.0f) a = 1.0f;
				wlr_scene_buffer_set_opacity(server->notif_slots[si].sb, a);
			}
			if (server->notif_slots[si].anim_x || server->notif_slots[si].anim_y || server->notif_slots[si].anim_a) {
				any_active = true;
				si++;
			} else if (server->notif_slots[si].closing) {
				if (server->notif_slots[si].sb) wlr_scene_node_destroy(&server->notif_slots[si].sb->node);
				for (int sj = si + 1; sj < server->notif_slot_count; sj++) server->notif_slots[sj - 1] = server->notif_slots[sj];
				server->notif_slot_count--;
			} else {
				si++;
			}
		}
		if (server->notif_slot_count == 0) {
			server->notif_closing = false;
			server->notif_animating = false;
			server->notif_animating_alpha = false;
			server->notif_output = NULL;
			if (server->notif_tree) {
				wlr_scene_node_destroy(&server->notif_tree->node);
				server->notif_tree = NULL;
			}
		} else {
			bool any_open = false;
			for (int si = 0; si < server->notif_slot_count; si++) {
				if (!server->notif_slots[si].closing) { any_open = true; break; }
			}
			server->notif_closing = !any_open;
		}
	}

	if ((server->pm_active || server->pm_closing) && server->pm_tree && (server->pm_animating || server->pm_animating_alpha)) {
		if (server->pm_animating) {
			server->pm_animating = step_spring(&server->pm_anim_y, server->pm_target_y, &server->pm_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->pm_tree->node, server->pm_x, (int)llround(server->pm_anim_y));
			if (server->pm_animating) any_active = true;
		}
		if (server->pm_animating_alpha) {
			double pm_ta = server->pm_closing ? 0.0 : 1.0;
			server->pm_animating_alpha = step_spring(&server->pm_alpha, pm_ta, &server->pm_vel_alpha, &ui_spec, dt);
			float a = (float)server->pm_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->pm_tree->node, opacity_iter, &a);
			if (server->pm_animating_alpha) {
				any_active = true;
			} else if (server->pm_closing) {
				server->pm_closing = false;
				server->pm_active = false;
				server->pm_output = NULL;
				if (server->pm_tree) {
					wlr_scene_node_destroy(&server->pm_tree->node);
					server->pm_tree = NULL;
				}
			}
		}
	}
	if ((server->vol_active || server->vol_closing) && server->vol_tree && (server->vol_animating || server->vol_animating_alpha)) {
		if (server->vol_animating) {
			server->vol_animating = step_spring(&server->vol_anim_y, server->vol_target_y, &server->vol_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->vol_tree->node, server->vol_x, (int)llround(server->vol_anim_y));
			if (server->vol_animating) any_active = true;
		}
		if (server->vol_animating_alpha) {
			double vol_ta = server->vol_closing ? 0.0 : 1.0;
			server->vol_animating_alpha = step_spring(&server->vol_alpha, vol_ta, &server->vol_vel_alpha, &ui_spec, dt);
			float a = (float)server->vol_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->vol_tree->node, opacity_iter, &a);
			if (server->vol_animating_alpha) {
				any_active = true;
			} else if (server->vol_closing) {
				server->vol_closing = false;
				server->vol_active = false;
				server->vol_output = NULL;
				if (server->vol_tree) {
					wlr_scene_node_destroy(&server->vol_tree->node);
					server->vol_tree = NULL;
					server->vol_buf = NULL;
				}
			}
		}
	}
	if ((server->min_active || server->min_closing) && server->min_tree && (server->min_animating || server->min_animating_alpha)) {
		if (server->min_animating) {
			server->min_animating = step_spring(&server->min_anim_y, server->min_target_y, &server->min_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->min_tree->node, server->min_x, (int)llround(server->min_anim_y));
			if (server->min_animating) any_active = true;
		}
		if (server->min_animating_alpha) {
			double min_ta = server->min_closing ? 0.0 : 1.0;
			server->min_animating_alpha = step_spring(&server->min_alpha, min_ta, &server->min_vel_alpha, &ui_spec, dt);
			float a = (float)server->min_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->min_tree->node, opacity_iter, &a);
			if (server->min_animating_alpha) {
				any_active = true;
			} else if (server->min_closing) {
				server->min_closing = false;
				server->min_active = false;
				server->min_output = NULL;
				if (server->min_tree) {
					wlr_scene_node_destroy(&server->min_tree->node);
					server->min_tree = NULL;
				}
			}
		}
	}
	if ((server->sys_active || server->sys_closing) && server->sys_tree && (server->sys_animating || server->sys_animating_alpha)) {
		if (server->sys_animating) {
			server->sys_animating = step_spring(&server->sys_anim_y, server->sys_target_y, &server->sys_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->sys_tree->node, server->sys_x, (int)llround(server->sys_anim_y));
			if (server->sys_animating) any_active = true;
		}
		if (server->sys_animating_alpha) {
			double sys_ta = server->sys_closing ? 0.0 : 1.0;
			server->sys_animating_alpha = step_spring(&server->sys_alpha, sys_ta, &server->sys_vel_alpha, &ui_spec, dt);
			float a = (float)server->sys_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->sys_tree->node, opacity_iter, &a);
			if (server->sys_animating_alpha) {
				any_active = true;
			} else if (server->sys_closing) {
				server->sys_closing = false;
				server->sys_active = false;
				server->sys_output = NULL;
				if (server->sys_tree) {
					wlr_scene_node_destroy(&server->sys_tree->node);
					server->sys_tree = NULL;
				}
			}
		}
	}
	if ((server->cal_active || server->cal_closing) && server->cal_tree && (server->cal_animating || server->cal_animating_alpha)) {
		if (server->cal_animating) {
			server->cal_animating = step_spring(&server->cal_anim_y, server->cal_target_y, &server->cal_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->cal_tree->node, server->cal_x, (int)llround(server->cal_anim_y));
			if (server->cal_animating) any_active = true;
		}
		if (server->cal_animating_alpha) {
			double cal_ta = server->cal_closing ? 0.0 : 1.0;
			server->cal_animating_alpha = step_spring(&server->cal_alpha, cal_ta, &server->cal_vel_alpha, &ui_spec, dt);
			float a = (float)server->cal_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->cal_tree->node, opacity_iter, &a);
			if (server->cal_animating_alpha) {
				any_active = true;
			} else if (server->cal_closing) {
				server->cal_closing = false;
				server->cal_active = false;
				server->cal_output = NULL;
				if (server->cal_tree) {
					wlr_scene_node_destroy(&server->cal_tree->node);
					server->cal_tree = NULL;
				}
			}
		}
	}
	if ((server->pk_active || server->pk_closing) && server->pk_tree && (server->pk_animating || server->pk_animating_alpha)) {
		if (server->pk_animating) {
			server->pk_animating = step_spring(&server->pk_anim_y, server->pk_target_y, &server->pk_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->pk_tree->node, server->pk_x, (int)llround(server->pk_anim_y));
			if (server->pk_animating) any_active = true;
		}
		if (server->pk_animating_alpha) {
			double pk_ta = server->pk_closing ? 0.0 : 1.0;
			server->pk_animating_alpha = step_spring(&server->pk_alpha, pk_ta, &server->pk_vel_alpha, &ui_spec, dt);
			float a = (float)server->pk_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->pk_tree->node, opacity_iter, &a);
			if (server->pk_animating_alpha) {
				any_active = true;
			} else if (server->pk_closing) {
				server->pk_closing = false;
				server->pk_active = false;
				server->pk_output = NULL;
				if (server->pk_tree) {
					wlr_scene_node_destroy(&server->pk_tree->node);
					server->pk_tree = NULL;
				}
			}
		}
	}

	if ((server->wifi_pw_active || server->wifi_pw_closing) && server->wifi_pw_tree && (server->wifi_pw_animating || server->wifi_pw_animating_alpha)) {
		if (server->wifi_pw_animating) {
			server->wifi_pw_animating = step_spring(&server->wifi_pw_anim_y, server->wifi_pw_target_y, &server->wifi_pw_vel_y, &ui_spec, dt);
			wlr_scene_node_set_position(&server->wifi_pw_tree->node, server->wifi_pw_x, (int)llround(server->wifi_pw_anim_y));
			if (server->wifi_pw_animating) any_active = true;
		}
		if (server->wifi_pw_animating_alpha) {
			double wp_ta = server->wifi_pw_closing ? 0.0 : 1.0;
			server->wifi_pw_animating_alpha = step_spring(&server->wifi_pw_alpha, wp_ta, &server->wifi_pw_vel_alpha, &ui_spec, dt);
			float a = (float)server->wifi_pw_alpha;
			if (a < 0.0f) a = 0.0f;
			if (a > 1.0f) a = 1.0f;
			wlr_scene_node_for_each_buffer(&server->wifi_pw_tree->node, opacity_iter, &a);
			if (server->wifi_pw_animating_alpha) {
				any_active = true;
			} else if (server->wifi_pw_closing) {
				server->wifi_pw_closing = false;
				server->wifi_pw_active = false;
				server->wifi_pw_output = NULL;
				if (server->wifi_pw_tree) {
					wlr_scene_node_destroy(&server->wifi_pw_tree->node);
					server->wifi_pw_tree = NULL;
				}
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
			const char *cats[] = {"apps", "status", "panel"};
			for (size_t c = 0; c < 3; c++) {
				for (size_t s = 0; s < 9; s++) {
					for (size_t e = 0; e < 2; e++) {
						snprintf(candidate, sizeof(candidate), "%s/%s/%s/%s/%s%s",
							roots[r], theme->d_name, sizes[s], cats[c], icon_name, exts[e]);
						struct wlr_buffer *b = try_load_icon_file(candidate);
						if (b) {
							closedir(td);
							return b;
						}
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
	if (home && home[0] && strcasestr(icon_name, "spotify") != NULL) {
		const char *sp_files[] = {
			"spotify-linux-64.png", "spotify-linux-32.png", "spotify-linux-48.png", "spotify-linux-128.png"
		};
		for (size_t k = 0; k < 4; k++) {
			snprintf(candidate, sizeof(candidate),
				"%s/.local/share/spotify-launcher/install/usr/share/spotify/icons/%s",
				home, sp_files[k]);
			struct wlr_buffer *b = try_load_icon_file(candidate);
			if (b) return b;
		}
	}
	return NULL;
}

static struct wm_raw_pixels load_icon_raw_by_name(const char *raw_icon) {
	struct wm_raw_pixels rp = {0};
	struct wlr_buffer *b = load_icon_by_name(raw_icon);
	if (b && b->impl == &pixel_buffer_impl) {
		struct wm_pixel_buffer *pb = wl_container_of(b, pb, base);
		rp.data = pb->data;
		rp.width = pb->width;
		rp.height = pb->height;
		rp.stride = pb->stride;
		pb->data = NULL;
		wlr_buffer_drop(b);
	}
	return rp;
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
	for (int i = 0; i < server->app_count; i++) {
		if (server->apps[i].icon_buf) {
			wlr_buffer_drop(server->apps[i].icon_buf);
			server->apps[i].icon_buf = NULL;
		}
	}
	server->app_count = 0;

	const char *home = getenv("HOME");
	char user_apps[512] = "";
	if (home && home[0]) snprintf(user_apps, sizeof(user_apps), "%s/.local/share/applications", home);
	const char *dirs[] = {"/usr/share/applications", user_apps, "/usr/local/share/applications"};

	for (size_t d = 0; d < 3; d++) {
		if (!dirs[d][0]) { server->apps_dir_mtime[d] = 0; continue; }
		struct stat dst;
		server->apps_dir_mtime[d] = (stat(dirs[d], &dst) == 0) ? dst.st_mtime : 0;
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
				e->icon_searched = false;
				e->icon_loading = false;
			}
		}
		closedir(dir);
	}
	qsort(server->apps, (size_t)server->app_count, sizeof(server->apps[0]), cmp_app_entry);
	wlr_log(WLR_INFO, "Launcher indexed %d .desktop applications", server->app_count);
	malloc_trim(0);
}

struct launcher_match {
	int idx;
	int score;
};

static int cmp_launcher_match(const void *a, const void *b) {
	const struct launcher_match *ma = a;
	const struct launcher_match *mb = b;
	if (ma->score != mb->score) return (mb->score > ma->score) ? 1 : -1;
	return ma->idx - mb->idx;
}

static uint32_t utf8_next_cp(const char **p) {
	const unsigned char *s = (const unsigned char *)*p;
	if (!s || !*s) return 0;
	uint32_t cp = s[0];
	if (cp < 0x80) {
		*p += 1;
		return cp;
	}
	if ((cp & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
		cp = ((cp & 0x1F) << 6) | (s[1] & 0x3F);
		*p += 2;
		return cp;
	}
	if ((cp & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
		cp = ((cp & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
		*p += 3;
		return cp;
	}
	if ((cp & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
		cp = ((cp & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
		*p += 4;
		return cp;
	}
	*p += 1;
	return cp;
}

static uint32_t cp_to_lower(uint32_t cp) {
	if (cp >= 'A' && cp <= 'Z') return cp + 32;
	if (cp >= 0x0410 && cp <= 0x042F) return cp + 0x20;
	if (cp == 0x0401) return 0x0451;
	return cp;
}

struct wm_compiled_query {
	uint32_t lower_cps[128];
	char ascii_lower[128];
	size_t cp_count;
	size_t byte_len;
	bool is_ascii;
};

static inline unsigned char wm_ascii_lower_byte(unsigned char c) {
	return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + 32) : c;
}

static void wm_compile_query(struct wm_compiled_query *out, const char *q) {
	out->cp_count = 0;
	out->byte_len = 0;
	out->is_ascii = true;
	if (!q || !q[0]) {
		out->ascii_lower[0] = '\0';
		return;
	}
	const char *p = q;
	while (*p && out->cp_count < 127) {
		unsigned char c0 = (unsigned char)*p;
		if (c0 < 0x80) {
			unsigned char lc = wm_ascii_lower_byte(c0);
			out->lower_cps[out->cp_count] = lc;
			out->ascii_lower[out->cp_count] = (char)lc;
			out->cp_count++;
			p++;
		} else {
			out->is_ascii = false;
			uint32_t cp = cp_to_lower(utf8_next_cp(&p));
			out->lower_cps[out->cp_count++] = cp;
		}
	}
	out->byte_len = (size_t)(p - q);
	if (out->is_ascii) out->ascii_lower[out->cp_count] = '\0';
	else out->ascii_lower[0] = '\0';
}

static int wm_cq_casecmp(const char *a, const struct wm_compiled_query *q) {
	if (q->cp_count == 0) return a[0] ? 1 : 0;
	if (q->is_ascii) {
		size_t i = 0;
		while (i < q->cp_count && a[i]) {
			unsigned char ca = wm_ascii_lower_byte((unsigned char)a[i]);
			unsigned char cb = (unsigned char)q->ascii_lower[i];
			if (ca != cb) return (ca < cb) ? -1 : 1;
			i++;
		}
		if (a[i]) return 1;
		if (i < q->cp_count) return -1;
		return 0;
	}
	size_t i = 0;
	while (*a && i < q->cp_count) {
		uint32_t ca = cp_to_lower(utf8_next_cp(&a));
		uint32_t cb = q->lower_cps[i++];
		if (ca != cb) return (ca < cb) ? -1 : 1;
	}
	if (*a) return 1;
	if (i < q->cp_count) return -1;
	return 0;
}

static bool wm_cq_starts_with_ci(const char *hay, const struct wm_compiled_query *q) {
	if (q->is_ascii) {
		for (size_t i = 0; i < q->cp_count; i++) {
			unsigned char c = (unsigned char)hay[i];
			if (!c || wm_ascii_lower_byte(c) != (unsigned char)q->ascii_lower[i]) return false;
		}
		return true;
	}
	for (size_t i = 0; i < q->cp_count; i++) {
		if (!*hay) return false;
		if (cp_to_lower(utf8_next_cp(&hay)) != q->lower_cps[i]) return false;
	}
	return true;
}

static const char *wm_cq_ifind(const char *hay, const struct wm_compiled_query *q) {
	if (q->cp_count == 0) return hay;
	if (q->is_ascii) {
		unsigned char first = (unsigned char)q->ascii_lower[0];
		size_t qlen = q->cp_count;
		for (const char *p = hay; *p; p++) {
			if (wm_ascii_lower_byte((unsigned char)*p) != first) continue;
			size_t i = 1;
			while (i < qlen) {
				unsigned char c = (unsigned char)p[i];
				if (!c || wm_ascii_lower_byte(c) != (unsigned char)q->ascii_lower[i]) break;
				i++;
			}
			if (i == qlen) return p;
		}
		return NULL;
	}
	uint32_t first = q->lower_cps[0];
	size_t qlen = q->cp_count;
	const char *p = hay;
	while (*p) {
		const char *cur = p;
		uint32_t cp = cp_to_lower(utf8_next_cp(&p));
		if (cp != first) continue;
		const char *s = p;
		size_t i = 1;
		while (i < qlen) {
			if (!*s || cp_to_lower(utf8_next_cp(&s)) != q->lower_cps[i]) break;
			i++;
		}
		if (i == qlen) return cur;
	}
	return NULL;
}

static bool ru_layout_to_en(const char *src, char *dst, size_t dst_sz) {
	static const char ru_to_en_lut[32] = {
		'f', ',', 'd', 'u', 'l', 't', ';', 'p',
		'b', 'q', 'r', 'k', 'v', 'y', 'j', 'g',
		'h', 'c', 'n', 'e', 'a', '[', 'w', 'x',
		'i', 'o', ']', 's', 'm', '\'', '.', 'z'
	};
	bool changed = false;
	size_t di = 0;
	const char *p = src;
	while (*p && di + 4 < dst_sz) {
		const char *prev = p;
		uint32_t cp = cp_to_lower(utf8_next_cp(&p));
		char mapped = 0;
		if (cp >= 0x0430 && cp <= 0x044F) mapped = ru_to_en_lut[cp - 0x0430];
		else if (cp == 0x0451) mapped = '`';
		if (mapped) {
			dst[di++] = mapped;
			changed = true;
		} else {
			size_t clen = (size_t)(p - prev);
			if (di + clen >= dst_sz) break;
			memcpy(dst + di, prev, clen);
			di += clen;
		}
	}
	dst[di] = '\0';
	return changed;
}

struct wm_emoji_entry {
	uint32_t cp;
	char emoji[24];
	char name[96];
	char keywords[160];
};

struct wm_emoji_cp_idx {
	uint32_t cp;
	int idx;
};

static int cmp_emoji_cp_idx(const void *a, const void *b) {
	uint32_t ca = ((const struct wm_emoji_cp_idx *)a)->cp;
	uint32_t cb = ((const struct wm_emoji_cp_idx *)b)->cp;
	return (ca < cb) ? -1 : ((ca > cb) ? 1 : 0);
}

static int wm_emoji_find_by_cp(const struct wm_emoji_cp_idx *map, int n, uint32_t cp) {
	int lo = 0, hi = n - 1;
	while (lo <= hi) {
		int mid = lo + (hi - lo) / 2;
		uint32_t mc = map[mid].cp;
		if (mc == cp) return map[mid].idx;
		if (mc < cp) lo = mid + 1;
		else hi = mid - 1;
	}
	return -1;
}

static struct wm_emoji_entry *launcher_emojis = NULL;
static int launcher_emoji_count = 0;
static bool launcher_emojis_loaded = false;

static int cp_to_utf8(uint32_t cp, char *out) {
	if (cp < 0x80) {
		out[0] = (char)cp;
		out[1] = '\0';
		return 1;
	} else if (cp < 0x800) {
		out[0] = (char)(0xC0 | (cp >> 6));
		out[1] = (char)(0x80 | (cp & 0x3F));
		out[2] = '\0';
		return 2;
	} else if (cp < 0x10000) {
		out[0] = (char)(0xE0 | (cp >> 12));
		out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
		out[2] = (char)(0x80 | (cp & 0x3F));
		out[3] = '\0';
		return 3;
	} else {
		out[0] = (char)(0xF0 | (cp >> 18));
		out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
		out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
		out[3] = (char)(0x80 | (cp & 0x3F));
		out[4] = '\0';
		return 4;
	}
}

static bool is_skip_emoji_cp(uint32_t cp) {
	if (cp < 0x203C) return true;
	if (cp >= 0xFE00 && cp <= 0xFE0F) return true;
	if (cp == 0x200D || cp == 0x20E3) return true;
	if (cp >= 0x1F3FB && cp <= 0x1F3FF) return true;
	if (cp >= 0x1F1E6 && cp <= 0x1F1FF) return true;
	return false;
}

static void add_noto_emoji_cp(uint32_t cp, int *cap) {
	if (is_skip_emoji_cp(cp)) return;
	if (launcher_emoji_count >= *cap) {
		int ncap = (*cap == 0) ? 512 : (*cap * 2);
		struct wm_emoji_entry *nb = realloc(launcher_emojis, (size_t)ncap * sizeof(*nb));
		if (!nb) return;
		launcher_emojis = nb;
		*cap = ncap;
	}
	struct wm_emoji_entry *e = &launcher_emojis[launcher_emoji_count++];
	memset(e, 0, sizeof(*e));
	e->cp = cp;
	int n = cp_to_utf8(cp, e->emoji);
	if (cp < 0x10000 && n + 3 < (int)sizeof(e->emoji)) {
		e->emoji[n++] = (char)0xEF;
		e->emoji[n++] = (char)0xB8;
		e->emoji[n++] = (char)0x8F;
		e->emoji[n] = '\0';
	}
	snprintf(e->name, sizeof(e->name), "U+%X", cp);
	snprintf(e->keywords, sizeof(e->keywords), "U+%X", cp);
}

static void ensure_noto_emojis_loaded(void) {
	if (launcher_emojis_loaded) return;
	launcher_emojis_loaded = true;

	void *fc_dl = dlopen("libfontconfig.so.1", RTLD_LAZY);
	if (!fc_dl) fc_dl = dlopen("libfontconfig.so", RTLD_LAZY);
	if (!fc_dl) return;

	typedef struct { int nfont; int sfont; void **fonts; } FcFontSetShim;
	void *(*p_FcInitLoadConfigAndFonts)(void) = dlsym(fc_dl, "FcInitLoadConfigAndFonts");
	void *(*p_FcConfigGetCurrent)(void) = dlsym(fc_dl, "FcConfigGetCurrent");
	void *(*p_FcPatternCreate)(void) = dlsym(fc_dl, "FcPatternCreate");
	int (*p_FcPatternAddString)(void *, const char *, const unsigned char *) = dlsym(fc_dl, "FcPatternAddString");
	void *(*p_FcObjectSetBuild)(const char *, ...) = dlsym(fc_dl, "FcObjectSetBuild");
	FcFontSetShim *(*p_FcFontList)(void *, void *, void *) = dlsym(fc_dl, "FcFontList");
	int (*p_FcConfigSubstitute)(void *, void *, int) = dlsym(fc_dl, "FcConfigSubstitute");
	void (*p_FcDefaultSubstitute)(void *) = dlsym(fc_dl, "FcDefaultSubstitute");
	void *(*p_FcFontMatch)(void *, void *, int *) = dlsym(fc_dl, "FcFontMatch");
	int (*p_FcPatternGetCharSet)(const void *, const char *, int, void **) = dlsym(fc_dl, "FcPatternGetCharSet");
	int (*p_FcCharSetHasChar)(const void *, uint32_t) = dlsym(fc_dl, "FcCharSetHasChar");
	void (*p_FcFontSetDestroy)(void *) = dlsym(fc_dl, "FcFontSetDestroy");
	void (*p_FcObjectSetDestroy)(void *) = dlsym(fc_dl, "FcObjectSetDestroy");
	void (*p_FcPatternDestroy)(void *) = dlsym(fc_dl, "FcPatternDestroy");

	if (!p_FcPatternCreate || !p_FcPatternAddString || !p_FcPatternGetCharSet || !p_FcCharSetHasChar) {
		dlclose(fc_dl);
		return;
	}

	void *cfg = p_FcConfigGetCurrent ? p_FcConfigGetCurrent() : NULL;
	if (!cfg && p_FcInitLoadConfigAndFonts) cfg = p_FcInitLoadConfigAndFonts();

	void *pat = p_FcPatternCreate();
	void *os = p_FcObjectSetBuild ? p_FcObjectSetBuild("charset", (char *)0) : NULL;
	if (pat) {
		p_FcPatternAddString(pat, "family", (const unsigned char *)"Noto Color Emoji");
		void *cs = NULL;
		void *matched = NULL;
		FcFontSetShim *fs = (p_FcFontList && os) ? p_FcFontList(cfg, pat, os) : NULL;
		if (fs && fs->nfont > 0) {
			p_FcPatternGetCharSet(fs->fonts[0], "charset", 0, &cs);
		} else if (p_FcConfigSubstitute && p_FcDefaultSubstitute && p_FcFontMatch) {
			p_FcConfigSubstitute(cfg, pat, 0);
			p_FcDefaultSubstitute(pat);
			int res = 0;
			matched = p_FcFontMatch(cfg, pat, &res);
			if (matched) p_FcPatternGetCharSet(matched, "charset", 0, &cs);
		}
		if (cs) {
			int cap = 0;
			for (uint32_t cp = 0x1F600; cp <= 0x1F64F; cp++) {
				if (p_FcCharSetHasChar(cs, cp)) add_noto_emoji_cp(cp, &cap);
			}
			for (uint32_t cp = 0x1F900; cp <= 0x1F9FF; cp++) {
				if (p_FcCharSetHasChar(cs, cp)) add_noto_emoji_cp(cp, &cap);
			}
			for (uint32_t cp = 0x1F300; cp <= 0x1F5FF; cp++) {
				if (p_FcCharSetHasChar(cs, cp)) add_noto_emoji_cp(cp, &cap);
			}
			for (uint32_t cp = 0x1F680; cp <= 0x1F6FF; cp++) {
				if (p_FcCharSetHasChar(cs, cp)) add_noto_emoji_cp(cp, &cap);
			}
			for (uint32_t cp = 0x1FA00; cp <= 0x1FAFF; cp++) {
				if (p_FcCharSetHasChar(cs, cp)) add_noto_emoji_cp(cp, &cap);
			}
			for (uint32_t cp = 0x203C; cp <= 0x3299; cp++) {
				if (p_FcCharSetHasChar(cs, cp)) add_noto_emoji_cp(cp, &cap);
			}
			for (uint32_t cp = 0x1F000; cp < 0x1F300; cp++) {
				if (p_FcCharSetHasChar(cs, cp)) add_noto_emoji_cp(cp, &cap);
			}
		}
		if (fs && p_FcFontSetDestroy) p_FcFontSetDestroy(fs);
		if (matched && p_FcPatternDestroy) p_FcPatternDestroy(matched);
		if (p_FcPatternDestroy) p_FcPatternDestroy(pat);
	}
	if (os && p_FcObjectSetDestroy) p_FcObjectSetDestroy(os);
	dlclose(fc_dl);

	struct wm_emoji_cp_idx *cp_map = NULL;
	if (launcher_emoji_count > 0) {
		cp_map = malloc((size_t)launcher_emoji_count * sizeof(*cp_map));
		if (cp_map) {
			for (int i = 0; i < launcher_emoji_count; i++) {
				cp_map[i].cp = launcher_emojis[i].cp;
				cp_map[i].idx = i;
			}
			qsort(cp_map, (size_t)launcher_emoji_count, sizeof(*cp_map), cmp_emoji_cp_idx);
		}
	}

	FILE *ef = fopen("/usr/share/unicode/emoji/emoji-test.txt", "r");
	if (ef && cp_map) {
		char line[512];
		while (fgets(line, sizeof(line), ef)) {
			if (line[0] == '#' || line[0] == '\n') continue;
			char *semi = strchr(line, ';');
			if (!semi) continue;
			char *hash = strchr(semi, '#');
			if (!hash) continue;
			unsigned long cp1 = strtoul(line, NULL, 16);
			const char *p = line;
			while (*p == ' ') p++;
			while (isxdigit((unsigned char)*p)) p++;
			while (*p == ' ') p++;
			if (*p != ';') continue;
			int ei = wm_emoji_find_by_cp(cp_map, launcher_emoji_count, (uint32_t)cp1);
			if (ei < 0 || strncmp(launcher_emojis[ei].name, "U+", 2) != 0) continue;
			char *nm = hash + 1;
			while (*nm && (unsigned char)*nm != ' ') nm++;
			while (*nm == ' ') nm++;
			if (nm[0] == 'E' && isdigit((unsigned char)nm[1])) {
				while (*nm && *nm != ' ') nm++;
				while (*nm == ' ') nm++;
			}
			char *nl = strpbrk(nm, "\r\n");
			if (nl) *nl = '\0';
			if (!nm[0]) continue;
			snprintf(launcher_emojis[ei].name, sizeof(launcher_emojis[ei].name), "%s", nm);
		}
		fclose(ef);
	}

	const char *ucd_paths[] = {
		"/usr/share/unicode/UnicodeData.txt",
		"/usr/share/unicode/ucd/UnicodeData.txt",
		NULL
	};
	for (int up = 0; ucd_paths[up] && cp_map; up++) {
		FILE *uf = fopen(ucd_paths[up], "r");
		if (!uf) continue;
		char line[512];
		while (fgets(line, sizeof(line), uf)) {
			char *s1 = strchr(line, ';');
			if (!s1) continue;
			*s1 = '\0';
			unsigned long cp1 = strtoul(line, NULL, 16);
			if (cp1 < 0x203C) continue;
			int ei = wm_emoji_find_by_cp(cp_map, launcher_emoji_count, (uint32_t)cp1);
			if (ei < 0 || strncmp(launcher_emojis[ei].name, "U+", 2) != 0) continue;
			char *nm = s1 + 1;
			char *s2 = strchr(nm, ';');
			if (!s2) continue;
			*s2 = '\0';
			if (!nm[0] || nm[0] == '<') continue;
			bool new_word = true;
			size_t j = 0;
			for (; nm[j] && j + 1 < sizeof(launcher_emojis[ei].name); j++) {
				unsigned char c = (unsigned char)nm[j];
				if (c == ' ' || c == '-') {
					launcher_emojis[ei].name[j] = (char)c;
					new_word = true;
				} else {
					launcher_emojis[ei].name[j] = (char)(new_word ? toupper(c) : tolower(c));
					new_word = false;
				}
			}
			launcher_emojis[ei].name[j] = '\0';
		}
		fclose(uf);
		break;
	}

	bool has_unnamed = false;
	for (int i = 0; i < launcher_emoji_count; i++) {
		if (strncmp(launcher_emojis[i].name, "U+", 2) == 0) {
			has_unnamed = true;
			break;
		}
	}
	if (has_unnamed && cp_map) {
		FILE *pf = popen(
			"python3 -c 'import unicodedata\n"
			"for a,b in ((0x203C,0x3299),(0x1F000,0x1FAFF)):\n"
			" for cp in range(a,b+1):\n"
			"  n=unicodedata.name(chr(cp), chr(0))\n"
			"  if n != chr(0): print(format(cp, chr(88)) + chr(9) + n.title())' 2>/dev/null",
			"r"
		);
		if (pf) {
			char line[256];
			while (fgets(line, sizeof(line), pf)) {
				char *tab = strchr(line, '\t');
				if (!tab) continue;
				*tab = '\0';
				unsigned long cp1 = strtoul(line, NULL, 16);
				int ei = wm_emoji_find_by_cp(cp_map, launcher_emoji_count, (uint32_t)cp1);
				if (ei < 0 || strncmp(launcher_emojis[ei].name, "U+", 2) != 0) continue;
				char *nm = tab + 1;
				char *nl = strpbrk(nm, "\r\n");
				if (nl) *nl = '\0';
				if (!nm[0]) continue;
				snprintf(launcher_emojis[ei].name, sizeof(launcher_emojis[ei].name), "%s", nm);
			}
			pclose(pf);
		}
	}
	free(cp_map);
}

static bool launcher_is_emoji_mode(const struct wm_server *server) {
	return server->launcher_query[0] == ':';
}

static void launcher_copy_emoji(struct wm_server *server, int emoji_idx) {
	ensure_noto_emojis_loaded();
	if (emoji_idx < 0 || emoji_idx >= launcher_emoji_count) return;
	const char *em = launcher_emojis[emoji_idx].emoji;
	char cmd[256];
	snprintf(cmd, sizeof(cmd),
		"printf '%%s' '%s' | wl-copy 2>/dev/null || printf '%%s' '%s' | xclip -selection clipboard 2>/dev/null",
		em, em);
	spawn_command_async(server, cmd);
}

static int filter_launcher_emojis(const char *q, int *out_indices, int max_out) {
	ensure_noto_emojis_loaded();
	const char *needle = (q && q[0] == ':') ? q + 1 : q;
	if (!needle || !needle[0]) {
		int n = launcher_emoji_count < max_out ? launcher_emoji_count : max_out;
		for (int i = 0; i < n; i++) out_indices[i] = i;
		return n;
	}
	struct wm_compiled_query cq;
	wm_compile_query(&cq, needle);
	char en_needle[128];
	struct wm_compiled_query en_cq;
	bool has_en = ru_layout_to_en(needle, en_needle, sizeof(en_needle));
	if (has_en) wm_compile_query(&en_cq, en_needle);
	int mc = 0;
	for (int i = 0; i < launcher_emoji_count && mc < max_out; i++) {
		if (wm_cq_ifind(launcher_emojis[i].name, &cq) ||
		    wm_cq_ifind(launcher_emojis[i].keywords, &cq) ||
		    (has_en && (wm_cq_ifind(launcher_emojis[i].name, &en_cq) ||
		                wm_cq_ifind(launcher_emojis[i].keywords, &en_cq)))) {
			out_indices[mc++] = i;
		}
	}
	return mc;
}

static int score_launcher_app_cq(const struct wm_app_entry *app, const struct wm_compiled_query *q) {
	if (q->cp_count == 0) return 1;
	size_t nlen = strlen(app->name);
	if (wm_cq_casecmp(app->name, q) == 0) return 10000;
	if (wm_cq_starts_with_ci(app->name, q)) {
		int sc = 8000 - (int)nlen;
		return sc > 7000 ? sc : 7000;
	}
	const char *nm = wm_cq_ifind(app->name, q);
	if (nm) {
		int pos = (int)(nm - app->name);
		bool word_start = (pos == 0) ||
			(app->name[pos - 1] == ' ' || app->name[pos - 1] == '-' ||
			 app->name[pos - 1] == '_' || app->name[pos - 1] == '.' ||
			 app->name[pos - 1] == '/');
		int base = word_start ? 6000 : 4000;
		int sc = base - pos * 10 - (int)nlen;
		int min_sc = word_start ? 4500 : 3000;
		return sc > min_sc ? sc : min_sc;
	}
	char cmd[128];
	size_t clen = 0;
	while (app->exec[clen] && app->exec[clen] != ' ' && app->exec[clen] != '\t' && clen + 1 < sizeof(cmd)) {
		cmd[clen] = app->exec[clen];
		clen++;
	}
	cmd[clen] = '\0';
	const char *base_cmd = strrchr(cmd, '/');
	base_cmd = base_cmd ? base_cmd + 1 : cmd;
	int nlen_cap = (int)(nlen > 200 ? 200 : nlen);
	if (wm_cq_casecmp(base_cmd, q) == 0) return 2500 - nlen_cap;
	if (wm_cq_starts_with_ci(base_cmd, q)) return 2000 - nlen_cap;
	const char *em = wm_cq_ifind(base_cmd, q);
	if (em) {
		int pos = (int)(em - base_cmd);
		return 1500 - pos * 10 - nlen_cap;
	}
	if (q->byte_len >= 2 && wm_cq_ifind(app->exec, q)) {
		return 500 - nlen_cap;
	}
	return 0;
}

static int filter_launcher_apps(
	struct wm_server *server,
	int *out_indices,
	int max_out
) {
	if (launcher_is_emoji_mode(server)) {
		return filter_launcher_emojis(server->launcher_query, out_indices, max_out);
	}
	if (!server->launcher_query[0]) {
		int n = server->app_count < max_out ? server->app_count : max_out;
		for (int i = 0; i < n; i++) out_indices[i] = i;
		return n;
	}
	struct wm_compiled_query cq;
	wm_compile_query(&cq, server->launcher_query);
	char en_q[128];
	struct wm_compiled_query en_cq;
	bool has_en = ru_layout_to_en(server->launcher_query, en_q, sizeof(en_q));
	if (has_en) wm_compile_query(&en_cq, en_q);
	struct launcher_match matches[MAX_LAUNCHER_APPS];
	int mc = 0;
	for (int i = 0; i < server->app_count && mc < MAX_LAUNCHER_APPS; i++) {
		int sc = score_launcher_app_cq(&server->apps[i], &cq);
		if (sc == 0 && has_en) {
			int sc2 = score_launcher_app_cq(&server->apps[i], &en_cq);
			if (sc2 > 0) sc = sc2 > 100 ? sc2 - 50 : sc2;
		}
		if (sc > 0) {
			matches[mc].idx = i;
			matches[mc].score = sc;
			mc++;
		}
	}
	if (mc > 1) {
		qsort(matches, (size_t)mc, sizeof(matches[0]), cmp_launcher_match);
	}
	int n = mc < max_out ? mc : max_out;
	for (int i = 0; i < n; i++) out_indices[i] = matches[i].idx;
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

static const uint8_t FONT_CYR_5X7[66][5] = {
	{0x7c,0x12,0x11,0x12,0x7c},
	{0x7f,0x49,0x49,0x49,0x31},
	{0x7f,0x49,0x49,0x49,0x36},
	{0x7f,0x01,0x01,0x01,0x01},
	{0x60,0x3e,0x21,0x3f,0x60},
	{0x7f,0x49,0x49,0x49,0x41},
	{0x77,0x08,0x7f,0x08,0x77},
	{0x22,0x41,0x49,0x49,0x36},
	{0x7f,0x10,0x08,0x04,0x7f},
	{0x7e,0x10,0x09,0x04,0x7e},
	{0x7f,0x08,0x14,0x22,0x41},
	{0x40,0x3e,0x01,0x01,0x7f},
	{0x7f,0x02,0x0c,0x02,0x7f},
	{0x7f,0x08,0x08,0x08,0x7f},
	{0x3e,0x41,0x41,0x41,0x3e},
	{0x7f,0x01,0x01,0x01,0x7f},
	{0x7f,0x09,0x09,0x09,0x06},
	{0x3e,0x41,0x41,0x41,0x22},
	{0x01,0x01,0x7f,0x01,0x01},
	{0x27,0x48,0x48,0x48,0x3f},
	{0x1c,0x22,0x7f,0x22,0x1c},
	{0x63,0x14,0x08,0x14,0x63},
	{0x3f,0x20,0x20,0x3f,0x60},
	{0x07,0x08,0x08,0x08,0x7f},
	{0x7f,0x40,0x7f,0x40,0x7f},
	{0x3f,0x20,0x3f,0x20,0x7f},
	{0x01,0x7f,0x48,0x48,0x30},
	{0x7f,0x48,0x30,0x00,0x7f},
	{0x7f,0x48,0x48,0x48,0x30},
	{0x22,0x41,0x49,0x49,0x3e},
	{0x7f,0x08,0x3e,0x41,0x3e},
	{0x46,0x29,0x19,0x09,0x7f},
	{0x20,0x54,0x54,0x54,0x78},
	{0x38,0x4c,0x4a,0x49,0x30},
	{0x7c,0x54,0x54,0x54,0x28},
	{0x7c,0x04,0x04,0x04,0x0c},
	{0x60,0x38,0x24,0x3c,0x60},
	{0x38,0x54,0x54,0x54,0x18},
	{0x6c,0x10,0x7c,0x10,0x6c},
	{0x44,0x44,0x54,0x54,0x28},
	{0x7c,0x20,0x10,0x08,0x7c},
	{0x7c,0x20,0x12,0x08,0x7c},
	{0x7c,0x10,0x28,0x44,0x00},
	{0x40,0x38,0x04,0x04,0x7c},
	{0x7c,0x08,0x10,0x08,0x7c},
	{0x7c,0x10,0x10,0x10,0x7c},
	{0x38,0x44,0x44,0x44,0x38},
	{0x7c,0x04,0x04,0x04,0x7c},
	{0x7c,0x14,0x14,0x14,0x08},
	{0x38,0x44,0x44,0x44,0x20},
	{0x04,0x04,0x7c,0x04,0x04},
	{0x0c,0x50,0x50,0x50,0x3c},
	{0x18,0x24,0x7e,0x24,0x18},
	{0x44,0x28,0x10,0x28,0x44},
	{0x3c,0x20,0x20,0x3c,0x60},
	{0x0c,0x10,0x10,0x10,0x7c},
	{0x7c,0x40,0x7c,0x40,0x7c},
	{0x3c,0x20,0x3c,0x20,0x7c},
	{0x04,0x7c,0x50,0x50,0x20},
	{0x7c,0x50,0x20,0x00,0x7c},
	{0x7c,0x50,0x50,0x50,0x20},
	{0x28,0x44,0x54,0x54,0x38},
	{0x7c,0x10,0x38,0x44,0x38},
	{0x48,0x54,0x34,0x14,0x7c},
	{0x7c,0x4a,0x48,0x4a,0x40},
	{0x38,0x55,0x54,0x55,0x18},
};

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
	for (size_t i = 0; txt[i]; ) {
		if (x + 5 * scale > bw - 8) break;
		unsigned char c = (unsigned char)txt[i];
		const uint8_t *glyph = FONT_5X7[0];
		if (c < 0x80) {
			i++;
			if (c >= 32 && c <= 122) glyph = FONT_5X7[c - 32];
		} else if ((c & 0xE0) == 0xC0 && txt[i + 1]) {
			uint32_t cp = ((uint32_t)(c & 0x1F) << 6) | ((unsigned char)txt[i + 1] & 0x3F);
			i += 2;
			if (cp >= 0x0410 && cp <= 0x042F) glyph = FONT_CYR_5X7[cp - 0x0410];
			else if (cp >= 0x0430 && cp <= 0x044F) glyph = FONT_CYR_5X7[32 + (cp - 0x0430)];
			else if (cp == 0x0401) glyph = FONT_CYR_5X7[64];
			else if (cp == 0x0451) glyph = FONT_CYR_5X7[65];
			else if (cp == 0x00B7) glyph = FONT_5X7['.' - 32];
			else if (cp == 0x00AB || cp == 0x00BB) glyph = FONT_5X7['"' - 32];
		} else if ((c & 0xF0) == 0xE0 && txt[i + 1] && txt[i + 2]) {
			uint32_t cp = ((uint32_t)(c & 0x0F) << 12) | (((uint32_t)(unsigned char)txt[i + 1] & 0x3F) << 6) | ((unsigned char)txt[i + 2] & 0x3F);
			i += 3;
			if (cp == 0x2013 || cp == 0x2014) glyph = FONT_5X7['-' - 32];
			else if (cp == 0x2026) glyph = FONT_5X7['.' - 32];
		} else if ((c & 0xF8) == 0xF0 && txt[i + 1] && txt[i + 2] && txt[i + 3]) {
			i += 4;
			continue;
		} else {
			i++;
			continue;
		}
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
	int stride_i = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, w);
	if (stride_i <= 0 || h <= 0) return NULL;
	uint8_t *raw_px = calloc((size_t)h, (size_t)stride_i);
	if (!raw_px) return NULL;
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw_px, CAIRO_FORMAT_ARGB32, w, h, stride_i);
	cairo_t *cr = cairo_create(surf);

	double r_ln = server->cfg.corner_radius > 0 ? (double)server->cfg.corner_radius : 10.0;
	if (r_ln > 12.0) r_ln = 12.0;
	double cc0 = server->cfg.canvas_color[0];
	double cc1 = server->cfg.canvas_color[1];
	double cc2 = server->cfg.canvas_color[2];
	double ac0 = server->cfg.accent_color[0];
	double ac1 = server->cfg.accent_color[1];
	double ac2 = server->cfg.accent_color[2];

	cairo_new_sub_path(cr);
	cairo_arc(cr, w - r_ln - 0.5, r_ln + 0.5, r_ln, -M_PI / 2.0, 0.0);
	cairo_arc(cr, w - r_ln - 0.5, h - r_ln - 0.5, r_ln, 0.0, M_PI / 2.0);
	cairo_arc(cr, r_ln + 0.5, h - r_ln - 0.5, r_ln, M_PI / 2.0, M_PI);
	cairo_arc(cr, r_ln + 0.5, r_ln + 0.5, r_ln, M_PI, 3.0 * M_PI / 2.0);
	cairo_close_path(cr);
	cairo_pattern_t *bg_pat = cairo_pattern_create_linear(0, 0, 0, h);
	cairo_pattern_add_color_stop_rgba(bg_pat, 0.0, fmin(1.0, cc0 * 1.08 + 0.015), fmin(1.0, cc1 * 1.08 + 0.015), fmin(1.0, cc2 * 1.08 + 0.015), 0.97);
	cairo_pattern_add_color_stop_rgba(bg_pat, 1.0, cc0 * 0.92, cc1 * 0.92, cc2 * 0.92, 0.97);
	cairo_set_source(cr, bg_pat);
	cairo_fill_preserve(cr);
	cairo_pattern_destroy(bg_pat);
	cairo_pattern_t *bd_pat = cairo_pattern_create_linear(0, 0, 0, h);
	cairo_pattern_add_color_stop_rgba(bd_pat, 0.0, ac0, ac1, ac2, 0.56);
	cairo_pattern_add_color_stop_rgba(bd_pat, 1.0, ac0, ac1, ac2, 0.28);
	cairo_set_source(cr, bd_pat);
	cairo_set_line_width(cr, 1.0);
	cairo_stroke(cr);
	cairo_pattern_destroy(bd_pat);

	cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.07);
	cairo_move_to(cr, r_ln + 2.0, 1.5);
	cairo_line_to(cr, w - r_ln - 2.0, 1.5);
	cairo_stroke(cr);

	double sr = 8.0;
	double sx = 12.0, sy = 12.0, sw = w - 24.0, sh = 34.0;
	cairo_new_sub_path(cr);
	cairo_arc(cr, sx + sw - sr, sy + sr, sr, -M_PI / 2.0, 0.0);
	cairo_arc(cr, sx + sw - sr, sy + sh - sr, sr, 0.0, M_PI / 2.0);
	cairo_arc(cr, sx + sr, sy + sh - sr, sr, M_PI / 2.0, M_PI);
	cairo_arc(cr, sx + sr, sy + sr, sr, M_PI, 3.0 * M_PI / 2.0);
	cairo_close_path(cr);
	cairo_set_source_rgba(cr, 0.16, 0.15, 0.13, 0.96);
	cairo_fill_preserve(cr);
	if (server->launcher_query[0]) {
		cairo_set_source_rgba(cr, ac0, ac1, ac2, 0.44);
	} else {
		cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.10);
	}
	cairo_set_line_width(cr, 1.0);
	cairo_stroke(cr);

	cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.07);
	cairo_move_to(cr, 16.0, 50.5);
	cairo_line_to(cr, w - 16.0, 50.5);
	cairo_stroke(cr);

	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(17.0, false);
	pango_layout_set_font_description(layout, desc);

	char search_txt[160];
	if (server->launcher_query[0]) {
		int qlen_r = (int)strlen(server->launcher_query);
		int qpos_r = server->launcher_cursor_pos;
		if (qpos_r < 0) qpos_r = 0;
		if (qpos_r > qlen_r) qpos_r = qlen_r;
		snprintf(search_txt, sizeof(search_txt), "> %.*s|%s", qpos_r, server->launcher_query, server->launcher_query + qpos_r);
		cairo_set_source_rgba(cr, 0.94, 0.94, 0.96, 1.0);
	} else {
		snprintf(search_txt, sizeof(search_txt), "> Search apps or :emoji...");
		cairo_set_source_rgba(cr, 0.56, 0.57, 0.60, 1.0);
	}
	pango_layout_set_text(layout, search_txt, -1);
	cairo_move_to(cr, 22, 19);
	pango_cairo_show_layout(cr, layout);

	bool emoji_mode = launcher_is_emoji_mode(server);
	for (int i = 0; i < match_count; i++) {
		int ry = 56 + i * 38;
		if (i + server->launcher_scroll == server->launcher_sel) {
			double rr = 7.0;
			double rx = 12.0, ryy = (double)ry, rw = w - 24.0, rh = 34.0;
			cairo_new_sub_path(cr);
			cairo_arc(cr, rx + rw - rr, ryy + rr, rr, -M_PI / 2.0, 0.0);
			cairo_arc(cr, rx + rw - rr, ryy + rh - rr, rr, 0.0, M_PI / 2.0);
			cairo_arc(cr, rx + rr, ryy + rh - rr, rr, M_PI / 2.0, M_PI);
			cairo_arc(cr, rx + rr, ryy + rr, rr, M_PI, 3.0 * M_PI / 2.0);
			cairo_close_path(cr);
			cairo_set_source_rgba(cr, ac0, ac1, ac2, 0.22);
			cairo_fill_preserve(cr);
			cairo_set_source_rgba(cr, ac0, ac1, ac2, 0.42);
			cairo_set_line_width(cr, 1.0);
			cairo_stroke(cr);
		}
		cairo_set_source_rgba(cr, 0.90, 0.91, 0.93, 1.0);
		if (emoji_mode) {
			const struct wm_emoji_entry *em = &launcher_emojis[matches[i]];
			pango_layout_set_text(layout, em->emoji, -1);
			cairo_move_to(cr, 20, ry + 7);
			pango_cairo_show_layout(cr, layout);
			pango_layout_set_text(layout, em->name, -1);
			cairo_move_to(cr, 52, ry + 7);
			pango_cairo_show_layout(cr, layout);
		} else {
			struct wm_app_entry *app = &server->apps[matches[i]];
			pango_layout_set_text(layout, app->name, -1);
			cairo_move_to(cr, 52, ry + 7);
			pango_cairo_show_layout(cr, layout);
		}
	}

	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_surface_flush(surf);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);

	struct wm_raw_pixels rp = { raw_px, w, h, (size_t)stride_i };
	return wrap_raw_pixels(&rp);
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
		int qlen_r = (int)strlen(server->launcher_query);
		int qpos_r = server->launcher_cursor_pos;
		if (qpos_r < 0) qpos_r = 0;
		if (qpos_r > qlen_r) qpos_r = qlen_r;
		snprintf(search_txt, sizeof(search_txt), "> %.*s_%s", qpos_r, server->launcher_query, server->launcher_query + qpos_r);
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

struct wm_blur_ctx {
	uint8_t *data;
	uint8_t *tmp;
	int bw;
	int bh;
	size_t stride;
	int threads;
	pthread_barrier_t barrier;
};

struct wm_blur_arg {
	struct wm_blur_ctx *ctx;
	int tid;
};

static void *wallpaper_blur_worker(void *arg) {
	setpriority(PRIO_PROCESS, 0, 10);
	struct wm_blur_arg *ba = arg;
	struct wm_blur_ctx *c = ba->ctx;
	int tid = ba->tid;
	int y0 = (c->bh * tid) / c->threads;
	int y1 = (c->bh * (tid + 1)) / c->threads;
	int vy0 = (y0 < 1) ? 1 : y0;
	int vy1 = (y1 > c->bh - 1) ? (c->bh - 1) : y1;
	for (int pass = 0; pass < 6; pass++) {
		for (int y = y0; y < y1; y++) {
			uint8_t *drow = c->data + (size_t)y * c->stride;
			uint8_t *trow = c->tmp + (size_t)y * c->stride;
			for (int x = 1; x < c->bw - 1; x++) {
				size_t xo = (size_t)x * 4;
				for (int ch = 0; ch < 3; ch++) {
					uint32_t s = (uint32_t)drow[xo - 4 + ch] + drow[xo + ch] + drow[xo + 4 + ch];
					trow[xo + ch] = (uint8_t)((s * 21845u) >> 16);
				}
			}
		}
		pthread_barrier_wait(&c->barrier);
		for (int y = vy0; y < vy1; y++) {
			uint8_t *drow = c->data + (size_t)y * c->stride;
			const uint8_t *r0 = c->tmp + (size_t)(y - 1) * c->stride;
			const uint8_t *r1 = c->tmp + (size_t)y * c->stride;
			const uint8_t *r2 = c->tmp + (size_t)(y + 1) * c->stride;
			for (int x = 1; x < c->bw - 1; x++) {
				size_t xo = (size_t)x * 4;
				for (int ch = 0; ch < 3; ch++) {
					uint32_t s = (uint32_t)r0[xo + ch] + r1[xo + ch] + r2[xo + ch];
					drow[xo + ch] = (uint8_t)((s * 21845u) >> 16);
				}
			}
		}
		pthread_barrier_wait(&c->barrier);
	}
	return NULL;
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
				setpriority(PRIO_PROCESS, 0, 10);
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
		if (tmp && bw > 2 && bh > 2) {
			memcpy(tmp, pb->data, pb->stride * (size_t)bh);
			int bthreads = (bh >= 256) ? 4 : 1;
			struct wm_blur_ctx bctx = {
				.data = pb->data,
				.tmp = tmp,
				.bw = bw,
				.bh = bh,
				.stride = pb->stride,
				.threads = bthreads,
			};
			pthread_barrier_init(&bctx.barrier, NULL, (unsigned)bthreads);
			pthread_t btids[3];
			struct wm_blur_arg bargs[4];
			for (int ti = 0; ti < bthreads; ti++) {
				bargs[ti].ctx = &bctx;
				bargs[ti].tid = ti;
			}
			for (int ti = 1; ti < bthreads; ti++) {
				pthread_create(&btids[ti - 1], NULL, wallpaper_blur_worker, &bargs[ti]);
			}
			wallpaper_blur_worker(&bargs[0]);
			for (int ti = 1; ti < bthreads; ti++) {
				pthread_join(btids[ti - 1], NULL);
			}
			pthread_barrier_destroy(&bctx.barrier);
		}
		free(tmp);
	}
	malloc_trim(0);
	return buf;
}

static struct wm_raw_pixels load_wallpaper_raw(const char *raw_path, bool blur) {
	struct wm_raw_pixels rp = {0};
	struct wlr_buffer *b = load_wallpaper_buffer(raw_path, blur);
	if (b && b->impl == &pixel_buffer_impl) {
		struct wm_pixel_buffer *pb = wl_container_of(b, pb, base);
		rp.data = pb->data;
		rp.width = pb->width;
		rp.height = pb->height;
		rp.stride = pb->stride;
		pb->data = NULL;
		wlr_buffer_drop(b);
	}
	return rp;
}

static void set_rect_color_premul(struct wlr_scene_rect *rect, const float col[4]);

static void desktop_expand_path(const char *in, char *out, size_t out_sz) {
	if (!in || !in[0]) {
		const char *home = getenv("HOME");
		snprintf(out, out_sz, "%s/Desktop", (home && home[0]) ? home : "/tmp");
		return;
	}
	if (in[0] == '~' && (in[1] == '/' || in[1] == '\0')) {
		const char *home = getenv("HOME");
		if (home && home[0]) {
			snprintf(out, out_sz, "%s%s", home, in + 1);
			return;
		}
	}
	snprintf(out, out_sz, "%s", in);
}

static struct wm_output *desktop_output_for_point(struct wm_server *server, double lx, double ly) {
	if (!server || wl_list_empty(&server->outputs)) return NULL;
	struct wlr_output *wo = wlr_output_layout_output_at(server->output_layout, lx, ly);
	if (!wo) {
		double clx = 0.0, cly = 0.0;
		wlr_output_layout_closest_point(server->output_layout, NULL, lx, ly, &clx, &cly);
		wo = wlr_output_layout_output_at(server->output_layout, clx, cly);
	}
	if (wo) {
		struct wm_output *o;
		wl_list_for_each(o, &server->outputs, link) {
			if (o->wlr_output == wo) return o;
		}
	}
	return wl_container_of(server->outputs.next, (struct wm_output *)NULL, link);
}

static int desktop_current_ws(struct wm_server *server) {
	if (!server) return 0;
	if (server->cursor && !wl_list_empty(&server->outputs)) {
		struct wm_output *co = desktop_output_for_point(server, server->cursor->x, server->cursor->y);
		if (co && co->active_ws >= 0 && co->active_ws < MAX_WORKSPACES) {
			return co->active_ws;
		}
	}
	if (server->desktop_ws >= 0 && server->desktop_ws < MAX_WORKSPACES) {
		return server->desktop_ws;
	}
	return 0;
}

static void desktop_get_ws_dir_for(struct wm_server *server, int ws, char *out, size_t out_sz) {
	char base[512];
	desktop_expand_path(server->cfg.desktop_folder, base, sizeof(base));
	if (ws <= 0) {
		snprintf(out, out_sz, "%s", base);
	} else {
		mkdir(base, 0755);
		snprintf(out, out_sz, "%.490s/.ws_%d", base, ws);
	}
}

static void desktop_get_ws_dir(struct wm_server *server, char *out, size_t out_sz) {
	desktop_get_ws_dir_for(server, desktop_current_ws(server), out, out_sz);
}

static void desktop_save_positions(struct wm_server *server);

struct desktop_saved_pos_entry {
	char name[512];
	int x;
	int y;
	char output_name[64];
};

struct desktop_saved_pos_table {
	struct desktop_saved_pos_entry entries[260];
	int count;
};

static void desktop_load_saved_pos_table(int ws, struct desktop_saved_pos_table *tbl) {
	tbl->count = 0;
	const char *home = getenv("HOME");
	if (!home || !home[0]) return;
	char path[640];
	if (ws <= 0) {
		snprintf(path, sizeof(path), "%.512s/.cache/win/desktop_positions.txt", home);
	} else {
		snprintf(path, sizeof(path), "%.512s/.cache/win/desktop_positions_ws%d.txt", home, ws);
	}
	FILE *f = fopen(path, "r");
	if (!f) {
		if (ws <= 0) {
			snprintf(path, sizeof(path), "%.512s/.config/win/desktop_positions.txt", home);
		} else {
			snprintf(path, sizeof(path), "%.512s/.config/win/desktop_positions_ws%d.txt", home, ws);
		}
		f = fopen(path, "r");
	}
	if (!f) return;
	char line[512];
	while (fgets(line, sizeof(line), f) && tbl->count < 260) {
		char *t1 = strchr(line, '\t');
		if (!t1) continue;
		*t1 = '\0';
		char *t2 = strchr(t1 + 1, '\t');
		if (!t2) continue;
		*t2 = '\0';
		char *t3 = strchr(t2 + 1, '\t');
		if (t3) {
			*t3 = '\0';
			char *nl = strpbrk(t3 + 1, "\r\n");
			if (nl) *nl = '\0';
		} else {
			char *nl = strpbrk(t2 + 1, "\r\n");
			if (nl) *nl = '\0';
		}
		struct desktop_saved_pos_entry *e = &tbl->entries[tbl->count++];
		snprintf(e->name, sizeof(e->name), "%s", line);
		e->x = atoi(t1 + 1);
		e->y = atoi(t2 + 1);
		if (t3 && t3[1]) {
			snprintf(e->output_name, sizeof(e->output_name), "%s", t3 + 1);
		} else {
			e->output_name[0] = '\0';
		}
	}
	fclose(f);
}

static bool desktop_lookup_saved_pos(const struct desktop_saved_pos_table *tbl, const char *name, int *out_x, int *out_y, char *out_name, size_t out_name_sz) {
	if (!tbl || !name || !name[0]) return false;
	for (int i = 0; i < tbl->count; i++) {
		if (strcmp(tbl->entries[i].name, name) == 0) {
			*out_x = tbl->entries[i].x;
			*out_y = tbl->entries[i].y;
			if (out_name && out_name_sz > 0) {
				snprintf(out_name, out_name_sz, "%s", tbl->entries[i].output_name);
			}
			return true;
		}
	}
	return false;
}

static void desktop_save_positions_ws(struct wm_server *server, int ws) {
	const char *home = getenv("HOME");
	if (!home || !home[0]) return;
	char cdir[600];
	snprintf(cdir, sizeof(cdir), "%.512s/.cache", home);
	mkdir(cdir, 0755);
	snprintf(cdir, sizeof(cdir), "%.512s/.cache/win", home);
	mkdir(cdir, 0755);

	struct desktop_saved_pos_table *tbl = calloc(1, sizeof(*tbl));
	if (!tbl) return;
	desktop_load_saved_pos_table(ws, tbl);
	for (int i = 0; i < server->desktop_item_count; i++) {
		if (server->desktop_items[i].ws != ws) continue;
		const char *key = server->desktop_items[i].is_trash ? "__TRASH__" : server->desktop_items[i].name;
		const char *oname = (server->desktop_items[i].output && server->desktop_items[i].output->wlr_output &&
		                     server->desktop_items[i].output->wlr_output->name)
		                    ? server->desktop_items[i].output->wlr_output->name : "";
		bool found = false;
		for (int k = 0; k < tbl->count; k++) {
			if (strcmp(tbl->entries[k].name, key) == 0) {
				tbl->entries[k].x = server->desktop_items[i].x;
				tbl->entries[k].y = server->desktop_items[i].y;
				if (oname[0]) snprintf(tbl->entries[k].output_name, sizeof(tbl->entries[k].output_name), "%s", oname);
				found = true;
				break;
			}
		}
		if (!found && tbl->count < 260) {
			snprintf(tbl->entries[tbl->count].name, sizeof(tbl->entries[tbl->count].name), "%s", key);
			tbl->entries[tbl->count].x = server->desktop_items[i].x;
			tbl->entries[tbl->count].y = server->desktop_items[i].y;
			snprintf(tbl->entries[tbl->count].output_name, sizeof(tbl->entries[tbl->count].output_name), "%s", oname);
			tbl->count++;
		}
	}

	char path[640];
	if (ws <= 0) {
		snprintf(path, sizeof(path), "%s/desktop_positions.txt", cdir);
	} else {
		snprintf(path, sizeof(path), "%s/desktop_positions_ws%d.txt", cdir, ws);
	}
	FILE *f = fopen(path, "w");
	if (!f) {
		free(tbl);
		return;
	}
	for (int k = 0; k < tbl->count; k++) {
		if (tbl->entries[k].output_name[0]) {
			fprintf(f, "%s\t%d\t%d\t%s\n", tbl->entries[k].name, tbl->entries[k].x, tbl->entries[k].y, tbl->entries[k].output_name);
		} else {
			fprintf(f, "%s\t%d\t%d\n", tbl->entries[k].name, tbl->entries[k].x, tbl->entries[k].y);
		}
	}
	fclose(f);
	free(tbl);
}

static void desktop_save_moved_positions_ws(int ws, const char *out_name, char names[][256], const int *xs, const int *ys, int cnt) {
	if (cnt <= 0) return;
	const char *home = getenv("HOME");
	if (!home || !home[0]) return;
	char cdir[600];
	snprintf(cdir, sizeof(cdir), "%.512s/.cache", home);
	mkdir(cdir, 0755);
	snprintf(cdir, sizeof(cdir), "%.512s/.cache/win", home);
	mkdir(cdir, 0755);

	struct desktop_saved_pos_table *tbl = calloc(1, sizeof(*tbl));
	if (!tbl) return;
	desktop_load_saved_pos_table(ws, tbl);
	for (int m = 0; m < cnt; m++) {
		bool found = false;
		for (int k = 0; k < tbl->count; k++) {
			if (strcmp(tbl->entries[k].name, names[m]) == 0) {
				tbl->entries[k].x = xs[m];
				tbl->entries[k].y = ys[m];
				if (out_name && out_name[0]) snprintf(tbl->entries[k].output_name, sizeof(tbl->entries[k].output_name), "%s", out_name);
				found = true;
				break;
			}
		}
		if (!found && tbl->count < 260) {
			snprintf(tbl->entries[tbl->count].name, sizeof(tbl->entries[tbl->count].name), "%.*s", (int)sizeof(tbl->entries[tbl->count].name) - 1, names[m]);
			tbl->entries[tbl->count].x = xs[m];
			tbl->entries[tbl->count].y = ys[m];
			if (out_name && out_name[0]) snprintf(tbl->entries[tbl->count].output_name, sizeof(tbl->entries[tbl->count].output_name), "%s", out_name);
			tbl->count++;
		}
	}

	char path[640];
	if (ws <= 0) {
		snprintf(path, sizeof(path), "%s/desktop_positions.txt", cdir);
	} else {
		snprintf(path, sizeof(path), "%s/desktop_positions_ws%d.txt", cdir, ws);
	}
	FILE *f = fopen(path, "w");
	if (!f) {
		free(tbl);
		return;
	}
	for (int k = 0; k < tbl->count; k++) {
		if (tbl->entries[k].output_name[0]) {
			fprintf(f, "%s\t%d\t%d\t%s\n", tbl->entries[k].name, tbl->entries[k].x, tbl->entries[k].y, tbl->entries[k].output_name);
		} else {
			fprintf(f, "%s\t%d\t%d\n", tbl->entries[k].name, tbl->entries[k].x, tbl->entries[k].y);
		}
	}
	fclose(f);
	free(tbl);
}

static void desktop_save_positions(struct wm_server *server) {
	bool saved_ws[MAX_WORKSPACES] = {false};
	for (int i = 0; i < server->desktop_item_count; i++) {
		int ws = server->desktop_items[i].ws;
		if (ws >= 0 && ws < MAX_WORKSPACES && !saved_ws[ws]) {
			saved_ws[ws] = true;
			desktop_save_positions_ws(server, ws);
		}
	}
	int cur = desktop_current_ws(server);
	if (cur >= 0 && cur < MAX_WORKSPACES && !saved_ws[cur]) {
		desktop_save_positions_ws(server, cur);
	}
}

static void desktop_update_item_selection(struct wm_server *server, int idx) {
	if (idx < 0 || idx >= server->desktop_item_count || server->desktop_items[idx].is_trash) return;
	bool sel = server->desktop_items[idx].selected;
	if (server->desktop_items[idx].sel_bg) {
		wlr_scene_node_set_enabled(&server->desktop_items[idx].sel_bg->node, sel);
	}
	for (int b = 0; b < 4; b++) {
		if (server->desktop_items[idx].sel_bdr[b]) {
			wlr_scene_node_set_enabled(&server->desktop_items[idx].sel_bdr[b]->node, sel);
		}
	}
	(void)server;
}

static struct wlr_buffer *render_desktop_item_buf(
	struct wm_server *server,
	const char *name,
	const char *full_path,
	bool is_dir,
	int icon_sz,
	int cell_w,
	int cell_h
) {
#ifdef HAVE_PANGO
	int stride_i = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, cell_w);
	if (stride_i <= 0 || cell_h <= 0) return NULL;
	uint8_t *raw_px = calloc((size_t)cell_h, (size_t)stride_i);
	if (!raw_px) return NULL;
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw_px, CAIRO_FORMAT_ARGB32, cell_w, cell_h, stride_i);
	cairo_t *cr = cairo_create(surf);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

	double ix = (cell_w - icon_sz) * 0.5;
	double iy = 8.0;
	double s = (double)icon_sz;

	struct wlr_buffer *papirus_buf = !is_dir ? desktop_try_tumbler_thumb(server, name, full_path, icon_sz) : NULL;
	if (!papirus_buf) papirus_buf = load_papirus_desktop_icon(name, full_path, is_dir, icon_sz);
	bool drew_papirus = false;
	if (papirus_buf) {
		void *sdata = NULL;
		uint32_t sfmt = 0;
		size_t sstride = 0;
		if (wlr_buffer_begin_data_ptr_access(papirus_buf, WLR_BUFFER_DATA_PTR_ACCESS_READ, &sdata, &sfmt, &sstride) && sdata) {
			cairo_surface_t *isurf = cairo_image_surface_create_for_data(
				(unsigned char *)sdata, CAIRO_FORMAT_ARGB32, papirus_buf->width, papirus_buf->height, (int)sstride);
			if (cairo_surface_status(isurf) == CAIRO_STATUS_SUCCESS && papirus_buf->width > 0 && papirus_buf->height > 0) {
				double scx = s / (double)papirus_buf->width;
				double scy = s / (double)papirus_buf->height;
				double sc = scx < scy ? scx : scy;
				double dw = papirus_buf->width * sc;
				double dh = papirus_buf->height * sc;
				cairo_save(cr);
				cairo_translate(cr, ix + (s - dw) * 0.5, iy + (s - dh) * 0.5);
				cairo_scale(cr, sc, sc);
				cairo_set_source_surface(cr, isurf, 0, 0);
				cairo_paint(cr);
				cairo_restore(cr);
				drew_papirus = true;
			}
			cairo_surface_destroy(isurf);
			wlr_buffer_end_data_ptr_access(papirus_buf);
		}
		wlr_buffer_drop(papirus_buf);
	}

	if (drew_papirus) {
	} else if (is_dir) {
		double r = s * 0.10;
		double tab_w = s * 0.42;
		double tab_h = s * 0.16;
		double body_y = iy + tab_h * 0.65;
		double body_h = s * 0.72;
		cairo_set_source_rgba(cr, 0.78, 0.56, 0.24, 0.96);
		cairo_rectangle(cr, ix + s * 0.04, iy + s * 0.08, tab_w, tab_h + r);
		cairo_fill(cr);
		cairo_set_source_rgba(cr, 0.93, 0.70, 0.32, 0.98);
		cairo_new_sub_path(cr);
		cairo_arc(cr, ix + s - r, body_y + r, r, -M_PI / 2, 0);
		cairo_arc(cr, ix + s - r, body_y + body_h - r, r, 0, M_PI / 2);
		cairo_arc(cr, ix + r, body_y + body_h - r, r, M_PI / 2, M_PI);
		cairo_arc(cr, ix + r, body_y + r, r, M_PI, 3 * M_PI / 2);
		cairo_close_path(cr);
		cairo_fill_preserve(cr);
		cairo_set_source_rgba(cr, 1.0, 0.86, 0.56, 0.55);
		cairo_set_line_width(cr, 1.2);
		cairo_stroke(cr);
	} else {
		double fx = ix + s * 0.14;
		double fy = iy + s * 0.06;
		double fw = s * 0.72;
		double fh = s * 0.88;
		double fold = s * 0.20;
		cairo_set_source_rgba(cr, 0.92, 0.93, 0.95, 0.96);
		cairo_move_to(cr, fx, fy);
		cairo_line_to(cr, fx + fw - fold, fy);
		cairo_line_to(cr, fx + fw, fy + fold);
		cairo_line_to(cr, fx + fw, fy + fh);
		cairo_line_to(cr, fx, fy + fh);
		cairo_close_path(cr);
		cairo_fill_preserve(cr);
		cairo_set_source_rgba(cr, 0.25, 0.27, 0.32, 0.55);
		cairo_set_line_width(cr, 1.2);
		cairo_stroke(cr);

		cairo_set_source_rgba(cr, 0.76, 0.78, 0.82, 0.95);
		cairo_move_to(cr, fx + fw - fold, fy);
		cairo_line_to(cr, fx + fw - fold, fy + fold);
		cairo_line_to(cr, fx + fw, fy + fold);
		cairo_close_path(cr);
		cairo_fill(cr);

		const char *dot = strrchr(name, '.');
		if (dot && dot[1] && strlen(dot + 1) <= 5) {
			char ext[8];
			size_t elen = strlen(dot + 1);
			for (size_t k = 0; k < elen && k < 5; k++) {
				ext[k] = (char)toupper((unsigned char)dot[1 + k]);
			}
			ext[elen < 5 ? elen : 5] = '\0';
			PangoLayout *el = pango_cairo_create_layout(cr);
			PangoFontDescription *ed = wm_pango_font_px(12.5, true);
			pango_layout_set_font_description(el, ed);
			pango_layout_set_text(el, ext, -1);
			int ew = 0, eh = 0;
			pango_layout_get_pixel_size(el, &ew, &eh);
			cairo_set_source_rgba(cr, server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.92);
			cairo_rectangle(cr, fx + (fw - ew - 8) * 0.5, fy + fh * 0.56, ew + 8, eh + 4);
			cairo_fill(cr);
			cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.98);
			cairo_move_to(cr, fx + (fw - ew) * 0.5, fy + fh * 0.56 + 2);
			pango_cairo_show_layout(cr, el);
			pango_font_description_free(ed);
			g_object_unref(el);
		}
	}

	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(17.0, false);
	pango_layout_set_font_description(layout, desc);
	pango_layout_set_width(layout, (cell_w - 8) * PANGO_SCALE);
	pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
	pango_layout_set_height(layout, -2);
	pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
	pango_layout_set_text(layout, name, -1);

	double ty = iy + s + 4.0;
	cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.78);
	cairo_move_to(cr, 5.0, ty + 1.0);
	pango_cairo_show_layout(cr, layout);
	cairo_set_source_rgba(cr, 0.96, 0.96, 0.97, 0.98);
	cairo_move_to(cr, 4.0, ty);
	pango_cairo_show_layout(cr, layout);

	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_surface_flush(surf);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
	struct wm_raw_pixels rp = { raw_px, cell_w, cell_h, (size_t)stride_i };
	return wrap_raw_pixels(&rp);
#else
	size_t stride = (size_t)cell_w * 4;
	uint8_t *raw = calloc((size_t)cell_h, stride);
	if (!raw) return NULL;
	uint32_t *px = (uint32_t *)raw;
	int ix = (cell_w - icon_sz) / 2;
	int iy = 8;
	struct wlr_buffer *papirus_buf = !is_dir ? desktop_try_tumbler_thumb(server, name, full_path, icon_sz) : NULL;
	if (!papirus_buf) papirus_buf = load_papirus_desktop_icon(name, full_path, is_dir, icon_sz);
	bool drew_papirus = false;
	if (papirus_buf) {
		void *sdata = NULL;
		uint32_t sfmt = 0;
		size_t sstride = 0;
		if (wlr_buffer_begin_data_ptr_access(papirus_buf, WLR_BUFFER_DATA_PTR_ACCESS_READ, &sdata, &sfmt, &sstride) && sdata &&
		    papirus_buf->width > 0 && papirus_buf->height > 0) {
			int sw = papirus_buf->width;
			int sh = papirus_buf->height;
			int dw = icon_sz;
			int dh = icon_sz;
			if (sw * dh > sh * dw) {
				dh = (sh * dw) / sw;
			} else if (sh * dw > sw * dh) {
				dw = (sw * dh) / sh;
			}
			if (dw < 1) dw = 1;
			if (dh < 1) dh = 1;
			int ox = ix + (icon_sz - dw) / 2;
			int oy = iy + (icon_sz - dh) / 2;
			const uint8_t *sb = (const uint8_t *)sdata;
			for (int y = 0; y < dh; y++) {
				int dy = oy + y;
				if (dy < 0 || dy >= cell_h) continue;
				int sy_i = (y * sh) / dh;
				if (sy_i >= sh) sy_i = sh - 1;
				const uint32_t *srow = (const uint32_t *)(sb + (size_t)sy_i * sstride);
				uint32_t *drow = px + (size_t)dy * cell_w;
				for (int x = 0; x < dw; x++) {
					int dx = ox + x;
					if (dx < 0 || dx >= cell_w) continue;
					int sx_i = (x * sw) / dw;
					if (sx_i >= sw) sx_i = sw - 1;
					drow[dx] = srow[sx_i];
				}
			}
			drew_papirus = true;
			wlr_buffer_end_data_ptr_access(papirus_buf);
		}
		wlr_buffer_drop(papirus_buf);
	}
	if (drew_papirus) {
	} else if (is_dir) {
		int tab_w = (icon_sz * 42) / 100;
		int tab_h = (icon_sz * 16) / 100;
		int body_y = iy + (tab_h * 65) / 100;
		int body_h = (icon_sz * 72) / 100;
		for (int y = iy + 2; y < iy + 2 + tab_h && y < cell_h; y++) {
			for (int x = ix + 2; x < ix + 2 + tab_w && x < cell_w; x++) px[y * cell_w + x] = 0xFFC78F3D;
		}
		for (int y = body_y; y < body_y + body_h && y < cell_h; y++) {
			for (int x = ix; x < ix + icon_sz && x < cell_w; x++) px[y * cell_w + x] = 0xFFEDB352;
		}
	} else {
		int fx = ix + (icon_sz * 14) / 100;
		int fy = iy + (icon_sz * 6) / 100;
		int fw = (icon_sz * 72) / 100;
		int fh = (icon_sz * 88) / 100;
		int fold = (icon_sz * 20) / 100;
		for (int y = fy; y < fy + fh && y < cell_h; y++) {
			int row_w = (y - fy < fold) ? (fw - fold + (y - fy)) : fw;
			for (int x = fx; x < fx + row_w && x < cell_w; x++) {
				bool is_fold = (y - fy < fold) && (x >= fx + fw - fold);
				px[y * cell_w + x] = is_fold ? 0xFFC2C6CE : 0xFFEAECEF;
			}
		}
	}
	char l1[32], l2[32];
	l1[0] = '\0';
	l2[0] = '\0';
	size_t nlen = strlen(name);
	int max_chars = (cell_w - 8) / 12;
	if (max_chars < 6) max_chars = 6;
	if (max_chars > 24) max_chars = 24;
	if ((int)nlen <= max_chars) {
		memcpy(l1, name, nlen);
		l1[nlen] = '\0';
	} else {
		memcpy(l1, name, (size_t)max_chars);
		l1[max_chars] = '\0';
		const char *rest = name + max_chars;
		size_t rlen = strlen(rest);
		if ((int)rlen > max_chars) {
			memcpy(l2, rest, (size_t)(max_chars - 2));
			l2[max_chars - 2] = '.';
			l2[max_chars - 1] = '.';
			l2[max_chars] = '\0';
		} else {
			memcpy(l2, rest, rlen);
			l2[rlen] = '\0';
		}
	}
	int ty = iy + icon_sz + 6;
	int tw1 = (int)strlen(l1) * 12;
	int tx1 = (cell_w - tw1) / 2;
	if (tx1 < 2) tx1 = 2;
	fb_draw_text(px, cell_w, cell_w, cell_h, tx1 + 2, ty + 2, 2, 0xC8000000, l1);
	fb_draw_text(px, cell_w, cell_w, cell_h, tx1, ty, 2, 0xFFF5F6F8, l1);
	if (l2[0]) {
		int tw2 = (int)strlen(l2) * 12;
		int tx2 = (cell_w - tw2) / 2;
		if (tx2 < 2) tx2 = 2;
		int ty2 = ty + 18;
		fb_draw_text(px, cell_w, cell_w, cell_h, tx2 + 2, ty2 + 2, 2, 0xC8000000, l2);
		fb_draw_text(px, cell_w, cell_w, cell_h, tx2, ty2, 2, 0xFFF5F6F8, l2);
	}
	(void)server;
	struct wm_pixel_buffer *pbuf = calloc(1, sizeof(*pbuf));
	if (!pbuf) {
		free(raw);
		return NULL;
	}
	wlr_buffer_init(&pbuf->base, &pixel_buffer_impl, cell_w, cell_h);
	pbuf->data = raw;
	pbuf->width = cell_w;
	pbuf->height = cell_h;
	pbuf->stride = stride;
	return &pbuf->base;
#endif
}

static void desktop_sync_visibility(struct wm_server *server) {
	if (!server->desktop_tree) return;
	bool vis = !server->overview_mode &&
	           server->cfg.desktop_icons_enabled &&
	           !server->desktop_icons_hidden;
	wlr_scene_node_set_enabled(&server->desktop_tree->node, vis);
}

static void desktop_clear_drag_previews(struct wm_server *server) {
	for (int i = 0; i < 256; i++) {
		if (server->desktop_drag_previews[i]) {
			wlr_scene_node_destroy(&server->desktop_drag_previews[i]->node);
			server->desktop_drag_previews[i] = NULL;
		}
	}
}

static void desktop_rebuild_drag_previews(struct wm_server *server) {
	desktop_clear_drag_previews(server);
	if (!server->drag_icon_tree) return;
	wlr_scene_node_set_position(&server->drag_icon_tree->node, 0, 0);
	for (int i = 0; i < server->desktop_item_count; i++) {
		if (!server->desktop_items[i].selected || server->desktop_items[i].is_trash) continue;
		if (server->desktop_items[i].buf && server->desktop_items[i].buf->buffer) {
			server->desktop_drag_previews[i] = wlr_scene_buffer_create(
				server->drag_icon_tree, server->desktop_items[i].buf->buffer);
			if (server->desktop_drag_previews[i]) {
				wlr_scene_buffer_set_opacity(server->desktop_drag_previews[i], 0.90f);
				wlr_scene_node_set_position(&server->desktop_drag_previews[i]->node,
					server->desktop_items[i].x, server->desktop_items[i].y);
			}
		}
	}
	wlr_scene_node_raise_to_top(&server->drag_icon_tree->node);
}

static struct wlr_buffer *create_show_desktop_star_buffer(int sz) {
	if (sz < 12) sz = 12;
	size_t stride = (size_t)sz * 4;
	uint8_t *data = calloc((size_t)sz, stride);
	if (!data) return NULL;
	double cx = (sz - 1) * 0.5;
	double cy = (sz - 1) * 0.5;
	double half_len = sz * 0.36;
	double half_w = sz * 0.088;
	double cap_r = sz * 0.025;
	const double angles[3] = { 0.0, M_PI / 3.0, -M_PI / 3.0 };
	double ca[3], sa[3];
	for (int k = 0; k < 3; k++) {
		ca[k] = cos(angles[k]);
		sa[k] = sin(angles[k]);
	}
	const int sub = 4;
	const double inv_sub = 1.0 / (double)sub;
	const double inv_tot = 1.0 / (double)(sub * sub);
	uint32_t *px = (uint32_t *)data;
	for (int y = 0; y < sz; y++) {
		for (int x = 0; x < sz; x++) {
			int hits = 0;
			int sh_hits = 0;
			for (int sy = 0; sy < sub; sy++) {
				double py = y + (sy + 0.5) * inv_sub;
				for (int sx = 0; sx < sub; sx++) {
					double ppx = x + (sx + 0.5) * inv_sub;
					double dx = ppx - cx;
					double dy = py - cy;
					bool inside = false;
					for (int k = 0; k < 3; k++) {
						double lx = dx * ca[k] + dy * sa[k];
						double ly = -dx * sa[k] + dy * ca[k];
						double ax = fabs(lx) - (half_w - cap_r);
						double ay = fabs(ly) - (half_len - cap_r);
						double qx = ax > 0.0 ? ax : 0.0;
						double qy = ay > 0.0 ? ay : 0.0;
						double ox = ax > ay ? ax : ay;
						double dist = sqrt(qx * qx + qy * qy) + (ox < 0.0 ? ox : 0.0) - cap_r;
						if (dist <= 0.0) { inside = true; break; }
					}
					if (inside) hits++;
					double sdy = dy - 1.0;
					bool sh_in = false;
					for (int k = 0; k < 3; k++) {
						double lx = dx * ca[k] + sdy * sa[k];
						double ly = -dx * sa[k] + sdy * ca[k];
						double ax = fabs(lx) - (half_w - cap_r);
						double ay = fabs(ly) - (half_len - cap_r);
						double qx = ax > 0.0 ? ax : 0.0;
						double qy = ay > 0.0 ? ay : 0.0;
						double ox = ax > ay ? ax : ay;
						double dist = sqrt(qx * qx + qy * qy) + (ox < 0.0 ? ox : 0.0) - cap_r;
						if (dist <= 0.0) { sh_in = true; break; }
					}
					if (sh_in) sh_hits++;
				}
			}
			if (hits > 0 || sh_hits > 0) {
				double fa = hits * inv_tot * 0.96;
				double sa_a = sh_hits * inv_tot * 0.45;
				double out_a = fa + sa_a * (1.0 - fa);
				if (out_a > 0.0) {
					double pr = 231.0 * fa;
					double pg = 143.0 * fa;
					double pb = 145.0 * fa;
					uint32_t a = (uint32_t)(out_a * 255.0 + 0.5);
					uint32_t r = (uint32_t)(pr + 0.5);
					uint32_t g = (uint32_t)(pg + 0.5);
					uint32_t b = (uint32_t)(pb + 0.5);
					if (a > 255) a = 255;
					if (r > a) r = a;
					if (g > a) g = a;
					if (b > a) b = a;
					px[y * sz + x] = (a << 24) | (r << 16) | (g << 8) | b;
				}
			}
		}
	}
	struct wm_raw_pixels rp = { .data = data, .width = sz, .height = sz, .stride = stride };
	return wrap_raw_pixels(&rp);
}

static void hide_show_desktop_star(struct wm_server *server) {
	if (!server || !server->show_desktop_star_tree) return;
	wlr_scene_node_destroy(&server->show_desktop_star_tree->node);
	server->show_desktop_star_tree = NULL;
}

static void show_show_desktop_star(struct wm_server *server, struct wm_output *out) {
	if (!server) return;
	hide_show_desktop_star(server);
	if (!out || !out->wlr_output) return;
	if (!server->show_desktop_star_buf) {
		server->show_desktop_star_buf = create_show_desktop_star_buffer(24);
	}
	if (!server->show_desktop_star_buf) return;
	struct wlr_box ob;
	effective_output_box(server, out, &ob);
	server->show_desktop_star_tree = wlr_scene_tree_create(&server->scene->tree);
	if (!server->show_desktop_star_tree) return;
	struct wlr_scene_buffer *sb = wlr_scene_buffer_create(server->show_desktop_star_tree, server->show_desktop_star_buf);
	if (sb) {
		wlr_scene_node_set_position(&sb->node, ob.x + 12, ob.y + 12);
	}
	wlr_scene_node_raise_to_top(&server->show_desktop_star_tree->node);
}

static void toggle_show_desktop(struct wm_server *server) {
	if (!server) return;
	if (!server->show_desktop_active) {
		struct wm_output *focus_out = NULL;
		struct wlr_output *wo = wlr_output_layout_output_at(server->output_layout, server->cursor->x, server->cursor->y);
		if (wo) {
			struct wm_output *o;
			wl_list_for_each(o, &server->outputs, link) {
				if (o->wlr_output == wo) { focus_out = o; break; }
			}
		}
		if (!focus_out) {
			struct wm_toplevel *ft = focused_wm_toplevel(server);
			focus_out = ft ? output_for_toplevel(ft) : current_cursor_output(server);
		}
		server->show_desktop_active = true;
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (!t->minimized && !t->closing && t->scene_tree) {
				t->hidden_by_show_desktop = true;
				t->hiding_after_anim = false;
				t->animating_pos = false;
				t->animating_alpha = false;
				t->anim_alpha = 1.0;
				t->target_alpha = 1.0;
				t->vel_alpha = 0.0;
				wlr_scene_node_set_enabled(&t->scene_tree->node, false);
			}
		}
		clear_window_focus(server);
		if (server->overview_mode) layout_overview(server);
		show_show_desktop_star(server, focus_out);
	} else {
		server->show_desktop_active = false;
		hide_show_desktop_star(server);
		struct wm_output *cur_out = current_cursor_output(server);
		struct wm_toplevel *t, *best_focus = NULL, *fallback_focus = NULL;
		wl_list_for_each(t, &server->toplevels, link) {
			if (t->hidden_by_show_desktop) {
				t->hidden_by_show_desktop = false;
				t->hiding_after_anim = false;
				t->animating_pos = false;
				t->animating_alpha = false;
				t->anim_alpha = 1.0;
				t->target_alpha = 1.0;
				t->vel_alpha = 0.0;
				if (!t->minimized && !t->closing && t->scene_tree) {
					apply_toplevel_opacity(t);
					struct wm_output *tout = output_for_toplevel(t);
					bool vis = server->overview_mode || (tout && t->workspace == tout->active_ws);
					wlr_scene_node_set_enabled(&t->scene_tree->node, vis);
					if (vis) {
						if (!best_focus && (!cur_out || (tout == cur_out && t->workspace == cur_out->active_ws))) {
							best_focus = t;
						}
						if (!fallback_focus) fallback_focus = t;
					}
				}
			}
		}
		if (!best_focus) best_focus = fallback_focus;
		if (!best_focus) best_focus = find_last_focused_on_active_ws(server, cur_out, NULL);
		if (server->overview_mode) {
			layout_overview(server);
		} else {
			layout_tiling(server, best_focus ? best_focus : focused_wm_toplevel(server));
			if (best_focus) focus_toplevel(best_focus);
		}
	}
}

static struct wm_output *output_for_wlr_output(struct wm_server *server, struct wlr_output *wlr_out);
static bool desktop_snap_to_free_grid(struct wm_server *server, struct wm_output *out, int ws, int ignore_idx,
                                      int cw, int ch, int *x, int *y,
                                      const int *extra_xs, const int *extra_ys, int extra_cnt);

static void desktop_rescan_ws(struct wm_server *server, int ws) {
	if (!server->desktop_tree || ws < 0 || ws >= MAX_WORKSPACES) return;
	char dir_path[512];
	desktop_get_ws_dir_for(server, ws, dir_path, sizeof(dir_path));
	mkdir(dir_path, 0755);

	bool any_active = false;
	struct wm_output *first_o = NULL;
	struct wm_output *out_it;
	wl_list_for_each(out_it, &server->outputs, link) {
		if (!first_o) first_o = out_it;
		if (out_it->active_ws == ws) any_active = true;
	}
	if (!first_o) return;

	if (any_active) {
		struct stat dst;
		if (stat(dir_path, &dst) == 0) {
			server->desktop_dir_mtime = dst.st_mtime;
		}
	}

	int widx = 0;
	for (int i = 0; i < server->desktop_item_count; i++) {
		if (server->desktop_items[i].ws != ws) {
			if (widx != i) server->desktop_items[widx] = server->desktop_items[i];
			widx++;
		}
	}
	server->desktop_item_count = widx;
	server->desktop_drop_hover_idx = -1;

	wlr_scene_node_set_position(&server->desktop_tree->node, 0, 0);

	struct wlr_box ob = {0, 0, 1280, 720};
	wl_list_for_each(out_it, &server->outputs, link) {
		struct wlr_box obox = {0, 0, 1280, 720};
		if (out_it->wlr_output) {
			wlr_output_layout_get_box(server->output_layout, out_it->wlr_output, &obox);
		}
		if (out_it == first_o) ob = obox;
		out_it->desktop_ws_stride = obox.height + WS_DIVIDER_PX;
		if (!out_it->desktop_tree) {
			out_it->desktop_tree = wlr_scene_tree_create(server->desktop_tree);
		}
		wlr_scene_node_set_position(&out_it->desktop_tree->node, 0, -(int)llround(out_it->ws_scroll_y));
		if (out_it->desktop_ws_trees[ws]) {
			wlr_scene_node_destroy(&out_it->desktop_ws_trees[ws]->node);
		}
		out_it->desktop_ws_trees[ws] = wlr_scene_tree_create(out_it->desktop_tree);
		wlr_scene_node_set_position(&out_it->desktop_ws_trees[ws]->node, 0, ws * out_it->desktop_ws_stride);
	}

	int icon_sz = server->cfg.desktop_icon_size;
	if (icon_sz < 24) icon_sz = 24;
	if (icon_sz > 128) icon_sz = 128;
	int cell_w = icon_sz + 64;
	if (cell_w < 108) cell_w = 108;
	int cell_h = icon_sz + 58;

	struct desktop_saved_pos_table *pos_tbl = calloc(1, sizeof(*pos_tbl));
	if (!pos_tbl) return;
	desktop_load_saved_pos_table(ws, pos_tbl);
	int gx = ob.x + 24;
	int gy = ob.y + BAR_H + 24;
	struct wm_output *placed_out[256];
	int placed_x[256];
	int placed_y[256];
	int placed_cnt = 0;
	int count = 0;
	DIR *d = opendir(dir_path);
	if (d) {
		struct dirent *ent;
		while ((ent = readdir(d)) != NULL && count < 256) {
			if (ent->d_name[0] == '.') continue;
			char fp[768];
			snprintf(fp, sizeof(fp), "%s/%s", dir_path, ent->d_name);
			struct stat st;
			bool is_dir = (stat(fp, &st) == 0 && S_ISDIR(st.st_mode));

			int sx = 0, sy = 0;
			char saved_oname[64] = "";
			struct wm_output *item_out = first_o;
			if (desktop_lookup_saved_pos(pos_tbl, ent->d_name, &sx, &sy, saved_oname, sizeof(saved_oname))) {
				struct wm_output *so = NULL;
				if (saved_oname[0]) {
					struct wm_output *oit;
					wl_list_for_each(oit, &server->outputs, link) {
						if (oit->wlr_output && oit->wlr_output->name &&
						    strcmp(oit->wlr_output->name, saved_oname) == 0) {
							so = oit;
							break;
						}
					}
				}
				if (!so) so = desktop_output_for_point(server, sx + cell_w / 2.0, sy + cell_h / 2.0);
				if (so) item_out = so;
			} else {
				sx = gx;
				sy = gy;
				gy += cell_h + 12;
				if (gy + cell_h > ob.y + ob.height - 20) {
					gy = ob.y + BAR_H + 24;
					gx += cell_w + 16;
				}
			}
			if (server->cfg.desktop_grid) {
				int ex_xs[256], ex_ys[256], ex_cnt = 0;
				for (int p = 0; p < placed_cnt; p++) {
					if (placed_out[p] == item_out) {
						ex_xs[ex_cnt] = placed_x[p];
						ex_ys[ex_cnt] = placed_y[p];
						ex_cnt++;
					}
				}
				desktop_snap_to_free_grid(server, item_out, -1, -1, cell_w, cell_h, &sx, &sy, ex_xs, ex_ys, ex_cnt);
			}
			if (placed_cnt < 256) {
				placed_out[placed_cnt] = item_out;
				placed_x[placed_cnt] = sx;
				placed_y[placed_cnt] = sy;
				placed_cnt++;
			}

			struct wlr_scene_tree *target_tree = (item_out && item_out->desktop_ws_trees[ws]) ? item_out->desktop_ws_trees[ws] : first_o->desktop_ws_trees[ws];
			struct wlr_scene_tree *itree = wlr_scene_tree_create(target_tree);
			wlr_scene_node_set_position(&itree->node, sx, sy);

			bool reg = (item_out && item_out->active_ws == ws && server->desktop_item_count < 256);
			if (reg) {
				int idx = server->desktop_item_count++;
				memset(&server->desktop_items[idx], 0, sizeof(server->desktop_items[idx]));
				snprintf(server->desktop_items[idx].name, sizeof(server->desktop_items[idx].name), "%s", ent->d_name);
				snprintf(server->desktop_items[idx].full_path, sizeof(server->desktop_items[idx].full_path), "%s", fp);
				server->desktop_items[idx].is_dir = is_dir;
				server->desktop_items[idx].cell_w = cell_w;
				server->desktop_items[idx].cell_h = cell_h;
				server->desktop_items[idx].x = sx;
				server->desktop_items[idx].y = sy;
				server->desktop_items[idx].ws = ws;
				server->desktop_items[idx].output = item_out;
				server->desktop_items[idx].tree = itree;

				float sbg[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.28f};
				float sbdr[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.85f};
				server->desktop_items[idx].sel_bg = wlr_scene_rect_create(itree, cell_w, cell_h, sbg);
				set_rect_color_premul(server->desktop_items[idx].sel_bg, sbg);
				wlr_scene_node_set_enabled(&server->desktop_items[idx].sel_bg->node, false);

				server->desktop_items[idx].sel_bdr[0] = wlr_scene_rect_create(itree, cell_w, 1, sbdr);
				server->desktop_items[idx].sel_bdr[1] = wlr_scene_rect_create(itree, cell_w, 1, sbdr);
				wlr_scene_node_set_position(&server->desktop_items[idx].sel_bdr[1]->node, 0, cell_h - 1);
				server->desktop_items[idx].sel_bdr[2] = wlr_scene_rect_create(itree, 1, cell_h, sbdr);
				server->desktop_items[idx].sel_bdr[3] = wlr_scene_rect_create(itree, 1, cell_h, sbdr);
				wlr_scene_node_set_position(&server->desktop_items[idx].sel_bdr[3]->node, cell_w - 1, 0);
				for (int b = 0; b < 4; b++) {
					set_rect_color_premul(server->desktop_items[idx].sel_bdr[b], sbdr);
					wlr_scene_node_set_enabled(&server->desktop_items[idx].sel_bdr[b]->node, false);
				}
			}

			struct wlr_buffer *ibuf = render_desktop_item_buf(server, ent->d_name, fp, is_dir, icon_sz, cell_w, cell_h);
			if (ibuf) {
				struct wlr_scene_buffer *sb = wlr_scene_buffer_create(itree, ibuf);
				if (reg) server->desktop_items[server->desktop_item_count - 1].buf = sb;
				wlr_buffer_drop(ibuf);
			}
			count++;
		}
		closedir(d);
	}

	if (server->cfg.desktop_trash && count < 256) {
		bool tfull = false;
		const char *xdg_d = getenv("XDG_DATA_HOME");
		char tdir[640];
		if (xdg_d && xdg_d[0]) snprintf(tdir, sizeof(tdir), "%s/Trash/files", xdg_d);
		else {
			const char *hm = getenv("HOME");
			snprintf(tdir, sizeof(tdir), "%s/.local/share/Trash/files", hm ? hm : "/tmp");
		}
		DIR *td = opendir(tdir);
		if (td) {
			struct dirent *te;
			while ((te = readdir(td)) != NULL) {
				if (strcmp(te->d_name, ".") != 0 && strcmp(te->d_name, "..") != 0) {
					tfull = true;
					break;
				}
			}
			closedir(td);
		}
		const char *tpath = tfull ? "__TRASH__FULL" : "__TRASH__EMPTY";
		int sx = 0, sy = 0;
		char saved_oname[64] = "";
		struct wm_output *item_out = first_o;
		if (desktop_lookup_saved_pos(pos_tbl, "__TRASH__", &sx, &sy, saved_oname, sizeof(saved_oname))) {
			struct wm_output *so = NULL;
			if (saved_oname[0]) {
				struct wm_output *oit;
				wl_list_for_each(oit, &server->outputs, link) {
					if (oit->wlr_output && oit->wlr_output->name &&
					    strcmp(oit->wlr_output->name, saved_oname) == 0) {
						so = oit;
						break;
					}
				}
			}
			if (!so) so = desktop_output_for_point(server, sx + cell_w / 2.0, sy + cell_h / 2.0);
			if (so) item_out = so;
		} else {
			sx = gx;
			sy = gy;
		}
		if (server->cfg.desktop_grid) {
			int ex_xs[256], ex_ys[256], ex_cnt = 0;
			for (int p = 0; p < placed_cnt; p++) {
				if (placed_out[p] == item_out) {
					ex_xs[ex_cnt] = placed_x[p];
					ex_ys[ex_cnt] = placed_y[p];
					ex_cnt++;
				}
			}
			desktop_snap_to_free_grid(server, item_out, -1, -1, cell_w, cell_h, &sx, &sy, ex_xs, ex_ys, ex_cnt);
		}
		struct wlr_scene_tree *target_tree = (item_out && item_out->desktop_ws_trees[ws]) ? item_out->desktop_ws_trees[ws] : first_o->desktop_ws_trees[ws];
		struct wlr_scene_tree *itree = wlr_scene_tree_create(target_tree);
		wlr_scene_node_set_position(&itree->node, sx, sy);
		bool reg = (item_out && item_out->active_ws == ws && server->desktop_item_count < 256);
		if (reg) {
			int idx = server->desktop_item_count++;
			memset(&server->desktop_items[idx], 0, sizeof(server->desktop_items[idx]));
			snprintf(server->desktop_items[idx].name, sizeof(server->desktop_items[idx].name), "Trash");
			snprintf(server->desktop_items[idx].full_path, sizeof(server->desktop_items[idx].full_path), "%s", tpath);
			server->desktop_items[idx].is_dir = true;
			server->desktop_items[idx].is_trash = true;
			server->desktop_items[idx].cell_w = cell_w;
			server->desktop_items[idx].cell_h = cell_h;
			server->desktop_items[idx].x = sx;
			server->desktop_items[idx].y = sy;
			server->desktop_items[idx].ws = ws;
			server->desktop_items[idx].output = item_out;
			server->desktop_items[idx].tree = itree;
			float sbg[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.28f};
			float sbdr[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.85f};
			server->desktop_items[idx].sel_bg = wlr_scene_rect_create(itree, cell_w, cell_h, sbg);
			set_rect_color_premul(server->desktop_items[idx].sel_bg, sbg);
			wlr_scene_node_set_enabled(&server->desktop_items[idx].sel_bg->node, false);
			server->desktop_items[idx].sel_bdr[0] = wlr_scene_rect_create(itree, cell_w, 1, sbdr);
			server->desktop_items[idx].sel_bdr[1] = wlr_scene_rect_create(itree, cell_w, 1, sbdr);
			wlr_scene_node_set_position(&server->desktop_items[idx].sel_bdr[1]->node, 0, cell_h - 1);
			server->desktop_items[idx].sel_bdr[2] = wlr_scene_rect_create(itree, 1, cell_h, sbdr);
			server->desktop_items[idx].sel_bdr[3] = wlr_scene_rect_create(itree, 1, cell_h, sbdr);
			wlr_scene_node_set_position(&server->desktop_items[idx].sel_bdr[3]->node, cell_w - 1, 0);
			for (int b = 0; b < 4; b++) {
				set_rect_color_premul(server->desktop_items[idx].sel_bdr[b], sbdr);
				wlr_scene_node_set_enabled(&server->desktop_items[idx].sel_bdr[b]->node, false);
			}
		}
		struct wlr_buffer *ibuf = render_desktop_item_buf(server, "Trash", tpath, false, icon_sz, cell_w, cell_h);
		if (ibuf) {
			struct wlr_scene_buffer *sb = wlr_scene_buffer_create(itree, ibuf);
			if (reg) server->desktop_items[server->desktop_item_count - 1].buf = sb;
			wlr_buffer_drop(ibuf);
		}
	}

	if (!server->desktop_rb_fill) {
		float rb_fill_c[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.22f};
		float rb_bdr_c[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.85f};
		server->desktop_rb_fill = wlr_scene_rect_create(server->desktop_tree, 1, 1, rb_fill_c);
		set_rect_color_premul(server->desktop_rb_fill, rb_fill_c);
		wlr_scene_node_set_enabled(&server->desktop_rb_fill->node, false);
		for (int b = 0; b < 4; b++) {
			server->desktop_rb_bdr[b] = wlr_scene_rect_create(server->desktop_tree, 1, 1, rb_bdr_c);
			set_rect_color_premul(server->desktop_rb_bdr[b], rb_bdr_c);
			wlr_scene_node_set_enabled(&server->desktop_rb_bdr[b]->node, false);
		}
	}
	free(pos_tbl);
	wlr_scene_node_place_above(&server->desktop_tree->node, &server->bg_tree->node);
	desktop_sync_visibility(server);
}

static void desktop_rescan_and_render(struct wm_server *server) {
	if (!server->desktop_tree) return;
	bool any = false;
	for (int ws = 0; ws < MAX_WORKSPACES; ws++) {
		bool need = false;
		struct wm_output *o;
		wl_list_for_each(o, &server->outputs, link) {
			if (o->active_ws == ws || !o->desktop_ws_trees[ws]) {
				need = true;
				break;
			}
		}
		if (need) {
			desktop_rescan_ws(server, ws);
			any = true;
		}
	}
	if (any && server->overview_mode) layout_overview(server);
}

struct desktop_drop_ctx {
	struct wm_server *server;
	struct wl_event_source *ev;
	struct wlr_data_source *dnd_source;
	struct wl_listener dnd_source_destroy;
	char buf[16384];
	size_t len;
	bool is_move;
	bool is_gnome_copied;
	bool has_release;
	uint32_t release_time;
	uint32_t release_btn;
	bool has_drop_pos;
	int drop_x;
	int drop_y;
};

static void desktop_drop_source_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct desktop_drop_ctx *ctx = wl_container_of(listener, ctx, dnd_source_destroy);
	wl_list_remove(&ctx->dnd_source_destroy.link);
	ctx->dnd_source = NULL;
}

static void desktop_make_unique_path(const char *dir, const char *base, bool is_dir, char *out, size_t out_sz);
static void desktop_shell_quote(const char *in, char *out, size_t out_sz);

static int desktop_url_decode(const char *src, char *dst, size_t dst_sz) {
	size_t j = 0;
	for (size_t i = 0; src[i] && j + 1 < dst_sz; i++) {
		if (src[i] == '%' && isxdigit((unsigned char)src[i+1]) && isxdigit((unsigned char)src[i+2])) {
			char hex[3] = {src[i+1], src[i+2], '\0'};
			dst[j++] = (char)strtol(hex, NULL, 16);
			i += 2;
		} else {
			dst[j++] = src[i];
		}
	}
	dst[j] = '\0';
	return (int)j;
}

static int desktop_drop_pipe_cb(int fd, uint32_t mask, void *data) {
	struct desktop_drop_ctx *ctx = data;
	(void)mask;
	while (ctx->len + 1 < sizeof(ctx->buf)) {
		ssize_t r = read(fd, ctx->buf + ctx->len, sizeof(ctx->buf) - 1 - ctx->len);
		if (r > 0) {
			ctx->len += (size_t)r;
		} else if (r == 0) {
			break;
		} else {
			if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
			break;
		}
	}
	ctx->buf[ctx->len] = '\0';
	if (ctx->ev) wl_event_source_remove(ctx->ev);
	close(fd);

	char dir_path[512];
	desktop_get_ws_dir(ctx->server, dir_path, sizeof(dir_path));
	mkdir(dir_path, 0755);

	char *p = ctx->buf;
	if (ctx->is_gnome_copied && p && *p) {
		char *nl = strpbrk(p, "\r\n");
		if (nl) *nl = '\0';
		if (strcasecmp(p, "cut") == 0) ctx->is_move = true;
		else if (strcasecmp(p, "copy") == 0) ctx->is_move = false;
		p = nl ? nl + 1 : NULL;
		while (p && (*p == '\r' || *p == '\n')) p++;
	}

	char dropped_paths[64][768];
	int added = 0;
	while (p && *p) {
		char *nl = strpbrk(p, "\r\n");
		if (nl) *nl = '\0';
		if (p[0] != '#' && strncmp(p, "file://", 7) == 0) {
			const char *uri_path = p + 7;
			if (strncmp(uri_path, "localhost/", 10) == 0) uri_path += 9;
			char decoded[1024];
			desktop_url_decode(uri_path, decoded, sizeof(decoded));
			size_t dlen = strlen(decoded);
			while (dlen > 1 && decoded[dlen - 1] == '/') decoded[--dlen] = '\0';
			if (decoded[0] == '/') {
				struct stat st;
				if (stat(decoded, &st) == 0) {
					const char *slash = strrchr(decoded, '/');
					const char *base = slash ? (slash + 1) : decoded;
					if (base[0]) {
						char dst_p[768];
						desktop_make_unique_path(dir_path, base, S_ISDIR(st.st_mode), dst_p, sizeof(dst_p));
						char qsrc[2100], qdst[1600], cmd[4000];
						desktop_shell_quote(decoded, qsrc, sizeof(qsrc));
						desktop_shell_quote(dst_p, qdst, sizeof(qdst));
						snprintf(cmd, sizeof(cmd), "%s -- '%s' '%s'",
							ctx->is_move ? "mv" : "cp -a", qsrc, qdst);
						(void)!system(cmd);
						if (added < 64) {
							snprintf(dropped_paths[added], sizeof(dropped_paths[added]), "%s", dst_p);
						}
						added++;
					}
				}
			}
		}
		p = nl ? nl + 1 : NULL;
	}
	if (added > 0) {
		desktop_rescan_and_render(ctx->server);
		if (ctx->has_drop_pos) {
			struct wm_server *srv = ctx->server;
			struct wlr_box ob = {0, 0, 1280, 720};
			struct wm_output *drop_out = desktop_output_for_point(srv, ctx->drop_x, ctx->drop_y);
			if (drop_out && drop_out->wlr_output) {
				wlr_output_layout_get_box(srv->output_layout, drop_out->wlr_output, &ob);
			} else if (!wl_list_empty(&srv->outputs)) {
				struct wm_output *first = wl_container_of(srv->outputs.next, first, link);
				if (first->wlr_output) {
					wlr_output_layout_get_box(srv->output_layout, first->wlr_output, &ob);
				}
			}
			int dcnt = added < 64 ? added : 64;
			int placed = 0;
			for (int i = 0; i < srv->desktop_item_count; i++) {
				srv->desktop_items[i].selected = false;
				for (int k = 0; k < dcnt; k++) {
					if (strcmp(srv->desktop_items[i].full_path, dropped_paths[k]) == 0) {
						srv->desktop_items[i].selected = true;
						int cw = srv->desktop_items[i].cell_w;
						int ch = srv->desktop_items[i].cell_h;
						int nx = ctx->drop_x - cw / 2;
						int ny = ctx->drop_y - ch / 2 + placed * (ch + 12);
						if (srv->cfg.desktop_grid) {
							desktop_snap_to_free_grid(srv, drop_out, srv->desktop_items[i].ws, i, cw, ch, &nx, &ny, NULL, NULL, 0);
						}
						if (nx < ob.x + 8) nx = ob.x + 8;
						if (nx > ob.x + ob.width - cw - 8) nx = ob.x + ob.width - cw - 8;
						if (ny < ob.y + BAR_H + 8) ny = ob.y + BAR_H + 8;
						if (ny > ob.y + ob.height - ch - 8) ny = ob.y + ob.height - ch - 8;
						srv->desktop_items[i].x = nx;
						srv->desktop_items[i].y = ny;
						if (drop_out) {
							srv->desktop_items[i].output = drop_out;
							int item_ws = srv->desktop_items[i].ws;
							if (item_ws >= 0 && item_ws < MAX_WORKSPACES && drop_out->desktop_ws_trees[item_ws] && srv->desktop_items[i].tree) {
								wlr_scene_node_reparent(&srv->desktop_items[i].tree->node, drop_out->desktop_ws_trees[item_ws]);
							}
						}
						if (srv->desktop_items[i].tree) {
							wlr_scene_node_set_position(&srv->desktop_items[i].tree->node, nx, ny);
						}
						placed++;
						break;
					}
				}
				desktop_update_item_selection(srv, i);
			}
			desktop_save_positions(srv);
		}
	}
	if (ctx->dnd_source) {
		wl_list_remove(&ctx->dnd_source_destroy.link);
		wlr_data_source_dnd_finish(ctx->dnd_source);
		ctx->dnd_source = NULL;
	}
	if (ctx->has_release && ctx->server && ctx->server->seat) {
		wl_display_flush_clients(ctx->server->wl_display);
		if (ctx->server->seat->drag) {
			wlr_seat_pointer_notify_button(ctx->server->seat, ctx->release_time, ctx->release_btn, WL_POINTER_BUTTON_STATE_RELEASED);
		}
	}
	free(ctx);
	return 0;
}

static int desktop_poll_timer_cb(void *data) {
	struct wm_server *server = data;
	char dir_path[512];
	desktop_get_ws_dir(server, dir_path, sizeof(dir_path));
	struct stat st;
	if (((stat(dir_path, &st) == 0 && st.st_mtime != server->desktop_dir_mtime) || server->desktop_thumb_pending) &&
	    !server->desktop_dragging && !server->desktop_rubber_banding) {
		server->desktop_thumb_pending = false;
		desktop_rescan_ws(server, desktop_current_ws(server));
		if (server->overview_mode) layout_overview(server);
	}
	if (server->desktop_poll_timer) {
		wl_event_source_timer_update(server->desktop_poll_timer, 1000);
	}
	return 0;
}

static void desktop_shell_escape(const char *src, char *dst, size_t dst_sz) {
	size_t j = 0;
	if (!src || dst_sz == 0) {
		if (dst_sz > 0) dst[0] = '\0';
		return;
	}
	for (size_t i = 0; src[i] && j + 5 < dst_sz; i++) {
		if (src[i] == '\'') {
			dst[j++] = '\'';
			dst[j++] = '\\';
			dst[j++] = '\'';
			dst[j++] = '\'';
		} else {
			dst[j++] = src[i];
		}
	}
	dst[j] = '\0';
}

static void desktop_open_item(struct wm_server *server, const char *full_path) {
	if (full_path && strncmp(full_path, "__TRASH__", 9) == 0) {
		const char *xdg_d = getenv("XDG_DATA_HOME");
		char tdir[640], tfiles[700];
		if (xdg_d && xdg_d[0]) snprintf(tdir, sizeof(tdir), "%s/Trash", xdg_d);
		else {
			const char *hm = getenv("HOME");
			snprintf(tdir, sizeof(tdir), "%s/.local/share/Trash", hm ? hm : "/tmp");
		}
		mkdir(tdir, 0700);
		snprintf(tfiles, sizeof(tfiles), "%s/files", tdir);
		mkdir(tfiles, 0700);
		char escaped_t[1200];
		desktop_shell_escape(tfiles, escaped_t, sizeof(escaped_t));
		char cmd[1280];
		snprintf(cmd, sizeof(cmd), "fm '%s'", escaped_t);
		spawn_command_async(server, cmd);
		return;
	}
	if (!full_path || !full_path[0]) return;
	char escaped[1200];
	desktop_shell_escape(full_path, escaped, sizeof(escaped));
	struct stat st;
	char cmd[1280];
	if (stat(full_path, &st) == 0 && S_ISDIR(st.st_mode)) {
		snprintf(cmd, sizeof(cmd), "fm '%s'", escaped);
	} else {
		snprintf(cmd, sizeof(cmd), "xdg-open '%s'", escaped);
	}
	spawn_command_async(server, cmd);
}

static void desktop_update_rubber_band(struct wm_server *server) {
	int x1 = server->desktop_rb_x1 < server->desktop_rb_x2 ? server->desktop_rb_x1 : server->desktop_rb_x2;
	int y1 = server->desktop_rb_y1 < server->desktop_rb_y2 ? server->desktop_rb_y1 : server->desktop_rb_y2;
	int x2 = server->desktop_rb_x1 > server->desktop_rb_x2 ? server->desktop_rb_x1 : server->desktop_rb_x2;
	int y2 = server->desktop_rb_y1 > server->desktop_rb_y2 ? server->desktop_rb_y1 : server->desktop_rb_y2;
	int rw = x2 - x1;
	int rh = y2 - y1;
	if (rw < 1) rw = 1;
	if (rh < 1) rh = 1;
	if (server->desktop_rb_fill) {
		wlr_scene_node_set_position(&server->desktop_rb_fill->node, x1, y1);
		wlr_scene_rect_set_size(server->desktop_rb_fill, rw, rh);
		wlr_scene_node_set_enabled(&server->desktop_rb_fill->node, true);
		wlr_scene_node_raise_to_top(&server->desktop_rb_fill->node);
	}
	if (server->desktop_rb_bdr[0]) {
		wlr_scene_node_set_position(&server->desktop_rb_bdr[0]->node, x1, y1);
		wlr_scene_rect_set_size(server->desktop_rb_bdr[0], rw, 1);
		wlr_scene_node_set_position(&server->desktop_rb_bdr[1]->node, x1, y1 + rh - 1);
		wlr_scene_rect_set_size(server->desktop_rb_bdr[1], rw, 1);
		wlr_scene_node_set_position(&server->desktop_rb_bdr[2]->node, x1, y1);
		wlr_scene_rect_set_size(server->desktop_rb_bdr[2], 1, rh);
		wlr_scene_node_set_position(&server->desktop_rb_bdr[3]->node, x1 + rw - 1, y1);
		wlr_scene_rect_set_size(server->desktop_rb_bdr[3], 1, rh);
		for (int b = 0; b < 4; b++) {
			wlr_scene_node_set_enabled(&server->desktop_rb_bdr[b]->node, true);
			wlr_scene_node_raise_to_top(&server->desktop_rb_bdr[b]->node);
		}
	}
	struct wm_output *rb_out = desktop_output_for_point(server, server->desktop_rb_x1, server->desktop_rb_y1);
	for (int i = 0; i < server->desktop_item_count; i++) {
		int ix1 = server->desktop_items[i].x;
		int iy1 = server->desktop_items[i].y;
		int ix2 = ix1 + server->desktop_items[i].cell_w;
		int iy2 = iy1 + server->desktop_items[i].cell_h;
		bool on_out = (!rb_out || (server->desktop_items[i].output == rb_out && server->desktop_items[i].ws == rb_out->active_ws));
		bool hit = on_out && !(ix2 < x1 || ix1 > x2 || iy2 < y1 || iy1 > y2);
		server->desktop_items[i].selected = hit;
		desktop_update_item_selection(server, i);
	}
}

enum {
	DMENU_OPEN = 1,
	DMENU_COPY,
	DMENU_CUT,
	DMENU_RENAME,
	DMENU_DELETE,
	DMENU_NEW_FOLDER,
	DMENU_NEW_FILE,
	DMENU_PASTE,
	DMENU_REFRESH,
	DMENU_EMPTY_TRASH
};

static void desktop_shell_quote(const char *in, char *out, size_t out_sz) {
	size_t j = 0;
	for (size_t i = 0; in[i] && j + 5 < out_sz; i++) {
		if (in[i] == '\'') {
			out[j++] = '\'';
			out[j++] = '\\';
			out[j++] = '\'';
			out[j++] = '\'';
		} else {
			out[j++] = in[i];
		}
	}
	out[j] = '\0';
}

static void desktop_make_unique_path(const char *dir, const char *base, bool is_dir, char *out, size_t out_sz) {
	snprintf(out, out_sz, "%s/%s", dir, base);
	if (access(out, F_OK) != 0) return;
	const char *dot = is_dir ? NULL : strrchr(base, '.');
	char stem[256];
	char ext[64] = "";
	if (dot && dot != base) {
		size_t slen = (size_t)(dot - base);
		if (slen >= sizeof(stem)) slen = sizeof(stem) - 1;
		memcpy(stem, base, slen);
		stem[slen] = '\0';
		snprintf(ext, sizeof(ext), "%s", dot);
	} else {
		snprintf(stem, sizeof(stem), "%s", base);
	}
	for (int n = 2; n < 1000; n++) {
		snprintf(out, out_sz, "%s/%s (%d)%s", dir, stem, n, ext);
		if (access(out, F_OK) != 0) return;
	}
}

struct desktop_clip_source {
	struct wlr_data_source base;
	char (*paths)[768];
	int count;
	bool is_cut;
};

static void desktop_clip_source_send(struct wlr_data_source *wlr_src, const char *mime_type, int32_t fd) {
	struct desktop_clip_source *src = wl_container_of(wlr_src, src, base);
	if (!mime_type) { close(fd); return; }
	bool is_gnome = (strcmp(mime_type, "x-special/gnome-copied-files") == 0);
	bool is_uri = (strcmp(mime_type, "text/uri-list") == 0);
	if (is_gnome) {
		const char *hdr = src->is_cut ? "cut\n" : "copy\n";
		ssize_t w = write(fd, hdr, strlen(hdr));
		(void)w;
	}
	for (int i = 0; i < src->count; i++) {
		char line[1200];
		if (is_gnome || is_uri) {
			char uri[1100];
			desktop_build_file_uri(src->paths[i], uri, sizeof(uri));
			int n = snprintf(line, sizeof(line), is_uri ? "%s\r\n" : "%s\n", uri);
			if (n > 0) { ssize_t w = write(fd, line, (size_t)n); (void)w; }
		} else {
			int n = snprintf(line, sizeof(line), "%s\n", src->paths[i]);
			if (n > 0) { ssize_t w = write(fd, line, (size_t)n); (void)w; }
		}
	}
	close(fd);
}

static void desktop_clip_source_destroy(struct wlr_data_source *wlr_src) {
	struct desktop_clip_source *src = wl_container_of(wlr_src, src, base);
	free(src->paths);
	free(src);
}

static const struct wlr_data_source_impl desktop_clip_source_impl = {
	.send = desktop_clip_source_send,
	.destroy = desktop_clip_source_destroy,
};

static void desktop_copy_selected(struct wm_server *server, bool is_cut) {
	server->desktop_clip_count = 0;
	server->desktop_clip_cut = is_cut;
	int sel_count = 0;
	for (int i = 0; i < server->desktop_item_count && sel_count < 256; i++) {
		if (server->desktop_items[i].selected) sel_count++;
	}
	if (sel_count > 0) {
		if (sel_count > server->desktop_clip_cap) {
			char (*nb)[768] = realloc(server->desktop_clip_paths, (size_t)sel_count * sizeof(*nb));
			if (!nb) return;
			server->desktop_clip_paths = nb;
			server->desktop_clip_cap = sel_count;
		}
		for (int i = 0; i < server->desktop_item_count && server->desktop_clip_count < sel_count; i++) {
			if (server->desktop_items[i].selected) {
				snprintf(server->desktop_clip_paths[server->desktop_clip_count++], 768,
					"%s", server->desktop_items[i].full_path);
			}
		}
	}
	if (server->desktop_clip_count > 0 && server->seat && server->wl_display) {
		struct desktop_clip_source *csrc = calloc(1, sizeof(*csrc));
		if (csrc) {
			csrc->paths = calloc((size_t)server->desktop_clip_count, sizeof(*csrc->paths));
			if (!csrc->paths) {
				free(csrc);
				return;
			}
			wlr_data_source_init(&csrc->base, &desktop_clip_source_impl);
			csrc->count = server->desktop_clip_count;
			csrc->is_cut = is_cut;
			for (int i = 0; i < csrc->count; i++) {
				snprintf(csrc->paths[i], sizeof(csrc->paths[i]), "%s", server->desktop_clip_paths[i]);
			}
			const char *mimes[4] = {"x-special/gnome-copied-files", "text/uri-list", "text/plain;charset=utf-8", "text/plain"};
			for (int m = 0; m < 4; m++) {
				char **slot = wl_array_add(&csrc->base.mime_types, sizeof(char *));
				if (slot) *slot = strdup(mimes[m]);
			}
			wlr_seat_set_selection(server->seat, &csrc->base, wl_display_next_serial(server->wl_display));
		}
	}
}

static bool desktop_selection_has_files(struct wm_server *server, const char **out_mime, bool *out_gnome) {
	if (!server || !server->seat || !server->seat->selection_source) return false;
	struct wlr_data_source *src = server->seat->selection_source;
	if (src->impl == &desktop_clip_source_impl) return false;
	char **pmime;
	wl_array_for_each(pmime, &src->mime_types) {
		if (*pmime && strcmp(*pmime, "x-special/gnome-copied-files") == 0) {
			if (out_mime) *out_mime = "x-special/gnome-copied-files";
			if (out_gnome) *out_gnome = true;
			return true;
		}
	}
	wl_array_for_each(pmime, &src->mime_types) {
		if (*pmime && strcmp(*pmime, "text/uri-list") == 0) {
			if (out_mime) *out_mime = "text/uri-list";
			if (out_gnome) *out_gnome = false;
			return true;
		}
	}
	return false;
}

static void desktop_paste(struct wm_server *server) {
	if (server->desktop_clip_count <= 0) {
		const char *mime = NULL;
		bool is_gnome = false;
		if (desktop_selection_has_files(server, &mime, &is_gnome) && server->wl_display) {
			int pfd[2];
			if (pipe(pfd) == 0) {
				fcntl(pfd[0], F_SETFL, O_NONBLOCK);
				struct desktop_drop_ctx *dctx = calloc(1, sizeof(*dctx));
				if (dctx) {
					dctx->server = server;
					dctx->is_gnome_copied = is_gnome;
					if (server->cursor) {
						dctx->has_drop_pos = true;
						dctx->drop_x = (int)llround(server->cursor->x);
						dctx->drop_y = (int)llround(server->cursor->y);
					}
					dctx->ev = wl_event_loop_add_fd(
						wl_display_get_event_loop(server->wl_display), pfd[0],
						WL_EVENT_READABLE, desktop_drop_pipe_cb, dctx);
					wlr_data_source_send(server->seat->selection_source, mime, pfd[1]);
					close(pfd[1]);
				} else {
					close(pfd[0]);
					close(pfd[1]);
				}
			}
		}
		return;
	}
	char dir_path[512];
	int target_ws = desktop_current_ws(server);
	desktop_get_ws_dir_for(server, target_ws, dir_path, sizeof(dir_path));
	mkdir(dir_path, 0755);
	bool has_cur = server->cursor != NULL;
	int cx = has_cur ? (int)llround(server->cursor->x) : 0;
	int cy = has_cur ? (int)llround(server->cursor->y) : 0;
	struct wm_output *cur_out = has_cur ? desktop_output_for_point(server, cx, cy) : NULL;
	struct wlr_box ob = {0, 0, 1280, 720};
	if (cur_out && cur_out->wlr_output) {
		wlr_output_layout_get_box(server->output_layout, cur_out->wlr_output, &ob);
	} else if (!wl_list_empty(&server->outputs)) {
		struct wm_output *first = wl_container_of(server->outputs.next, first, link);
		if (first->wlr_output) wlr_output_layout_get_box(server->output_layout, first->wlr_output, &ob);
	}
	const char *out_name = (cur_out && cur_out->wlr_output && cur_out->wlr_output->name) ? cur_out->wlr_output->name : "";
	int icon_sz = server->cfg.desktop_icon_size;
	if (icon_sz < 24) icon_sz = 24;
	if (icon_sz > 128) icon_sz = 128;
	int cell_w = icon_sz + 64;
	if (cell_w < 108) cell_w = 108;
	int cell_h = icon_sz + 58;
	char paste_names[64][256];
	int paste_xs[64];
	int paste_ys[64];
	int paste_cnt = 0;
	for (int i = 0; i < server->desktop_clip_count; i++) {
		const char *src_p = server->desktop_clip_paths[i];
		const char *slash = strrchr(src_p, '/');
		const char *base = slash ? (slash + 1) : src_p;
		if (!base[0]) continue;
		struct stat st;
		if (stat(src_p, &st) != 0) continue;
		bool is_dir = S_ISDIR(st.st_mode);
		char dst_p[768];
		desktop_make_unique_path(dir_path, base, is_dir, dst_p, sizeof(dst_p));
		if (has_cur && paste_cnt < 64) {
			const char *dslash = strrchr(dst_p, '/');
			const char *dbase = dslash ? (dslash + 1) : dst_p;
			if (dbase[0]) {
				int nx = cx - cell_w / 2;
				int ny = cy - cell_h / 2 + paste_cnt * (cell_h + 12);
				if (server->cfg.desktop_grid) {
					desktop_snap_to_free_grid(server, cur_out, target_ws, -1, cell_w, cell_h, &nx, &ny, paste_xs, paste_ys, paste_cnt);
				}
				if (nx < ob.x + 8) nx = ob.x + 8;
				if (nx > ob.x + ob.width - cell_w - 8) nx = ob.x + ob.width - cell_w - 8;
				if (ny < ob.y + BAR_H + 8) ny = ob.y + BAR_H + 8;
				if (ny > ob.y + ob.height - cell_h - 8) ny = ob.y + ob.height - cell_h - 8;
				snprintf(paste_names[paste_cnt], sizeof(paste_names[paste_cnt]), "%.*s", (int)sizeof(paste_names[paste_cnt]) - 1, dbase);
				paste_xs[paste_cnt] = nx;
				paste_ys[paste_cnt] = ny;
				paste_cnt++;
			}
		}
		char qsrc[1200], qdst[1200], cmd[2600];
		desktop_shell_quote(src_p, qsrc, sizeof(qsrc));
		desktop_shell_quote(dst_p, qdst, sizeof(qdst));
		if (server->desktop_clip_cut) {
			snprintf(cmd, sizeof(cmd), "mv -- '%s' '%s'", qsrc, qdst);
		} else {
			snprintf(cmd, sizeof(cmd), "cp -a -- '%s' '%s'", qsrc, qdst);
		}
		struct wm_task *dt = calloc(1, sizeof(*dt));
		if (dt) {
			dt->type = TASK_DESKTOP_CMD;
			dt->payload = strdup(cmd);
			enqueue_worker_task(server, dt);
		} else {
			(void)!system(cmd);
			desktop_rescan_and_render(server);
		}
	}
	if (paste_cnt > 0) {
		desktop_save_moved_positions_ws(target_ws, out_name, paste_names, paste_xs, paste_ys, paste_cnt);
	}
	if (server->desktop_clip_cut) {
		free(server->desktop_clip_paths);
		server->desktop_clip_paths = NULL;
		server->desktop_clip_cap = 0;
		server->desktop_clip_count = 0;
		server->desktop_clip_cut = false;
	}
}

static bool desktop_trash_path(const char *src_path) {
	if (!src_path || !src_path[0] || strncmp(src_path, "__TRASH__", 9) == 0) return false;
	const char *xdg_d = getenv("XDG_DATA_HOME");
	char tbase[640], tfiles[700], tinfo[700];
	if (xdg_d && xdg_d[0]) {
		snprintf(tbase, sizeof(tbase), "%s/Trash", xdg_d);
	} else {
		const char *hm = getenv("HOME");
		char local_share[600];
		snprintf(local_share, sizeof(local_share), "%s/.local/share", hm ? hm : "/tmp");
		mkdir(local_share, 0700);
		snprintf(tbase, sizeof(tbase), "%s/Trash", local_share);
	}
	mkdir(tbase, 0700);
	snprintf(tfiles, sizeof(tfiles), "%s/files", tbase);
	snprintf(tinfo, sizeof(tinfo), "%s/info", tbase);
	mkdir(tfiles, 0700);
	mkdir(tinfo, 0700);

	const char *slash = strrchr(src_path, '/');
	const char *bname = slash ? slash + 1 : src_path;
	if (!bname[0]) return false;

	char dest_name[320];
	snprintf(dest_name, sizeof(dest_name), "%s", bname);
	char dest_file[1088], dest_info[1088];
	for (int n = 1; n < 1000; n++) {
		if (n == 1) {
			snprintf(dest_name, sizeof(dest_name), "%s", bname);
		} else {
			snprintf(dest_name, sizeof(dest_name), "%s_%d", bname, n);
		}
		snprintf(dest_file, sizeof(dest_file), "%s/%s", tfiles, dest_name);
		snprintf(dest_info, sizeof(dest_info), "%s/%s.trashinfo", tinfo, dest_name);
		struct stat st;
		if (lstat(dest_file, &st) != 0 && lstat(dest_info, &st) != 0) break;
	}

	FILE *fi = fopen(dest_info, "w");
	if (fi) {
		time_t now = time(NULL);
		struct tm tm_now;
		localtime_r(&now, &tm_now);
		char dt[32];
		strftime(dt, sizeof(dt), "%Y-%m-%dT%H:%M:%S", &tm_now);
		fputs("[Trash Info]\nPath=", fi);
		for (const unsigned char *p = (const unsigned char *)src_path; *p; p++) {
			if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
			    (*p >= '0' && *p <= '9') || *p == '/' || *p == '-' || *p == '_' || *p == '.' || *p == '~') {
				fputc(*p, fi);
			} else {
				fprintf(fi, "%%%02X", *p);
			}
		}
		fprintf(fi, "\nDeletionDate=%s\n", dt);
		fclose(fi);
	}

	if (rename(src_path, dest_file) == 0) return true;
	char qs[1200], qd[1200], cmd[2600];
	desktop_shell_quote(src_path, qs, sizeof(qs));
	desktop_shell_quote(dest_file, qd, sizeof(qd));
	snprintf(cmd, sizeof(cmd), "mv -f -- '%s' '%s'", qs, qd);
	if (system(cmd) == 0) return true;
	unlink(dest_info);
	return false;
}

static void desktop_empty_trash(struct wm_server *server) {
	const char *xdg_d = getenv("XDG_DATA_HOME");
	char tbase[640], qbase[1000], cmd[3200];
	if (xdg_d && xdg_d[0]) snprintf(tbase, sizeof(tbase), "%s/Trash", xdg_d);
	else {
		const char *hm = getenv("HOME");
		snprintf(tbase, sizeof(tbase), "%s/.local/share/Trash", hm ? hm : "/tmp");
	}
	desktop_shell_quote(tbase, qbase, sizeof(qbase));
	snprintf(cmd, sizeof(cmd), "rm -rf -- '%s/files/'* '%s/files/'.[!.]* '%s/info/'* 2>/dev/null", qbase, qbase, qbase);
	struct wm_task *dt = calloc(1, sizeof(*dt));
	if (dt) {
		dt->type = TASK_DESKTOP_CMD;
		dt->payload = strdup(cmd);
		enqueue_worker_task(server, dt);
	} else {
		(void)!system(cmd);
		desktop_rescan_and_render(server);
	}
}

static void desktop_delete_selected(struct wm_server *server) {
	bool any = false;
	for (int i = 0; i < server->desktop_item_count; i++) {
		if (!server->desktop_items[i].selected || server->desktop_items[i].is_trash) continue;
		if (desktop_trash_path(server->desktop_items[i].full_path)) any = true;
	}
	if (any) desktop_rescan_and_render(server);
}

static void hide_desktop_menu(struct wm_server *server) {
	server->desktop_menu_active = false;
	server->desktop_menu_sel = -1;
	if (server->desktop_menu_tree) {
		wlr_scene_node_destroy(&server->desktop_menu_tree->node);
		server->desktop_menu_tree = NULL;
	}
}

static void render_desktop_menu_ui(struct wm_server *server) {
	if (!server->desktop_menu_active) return;
	if (server->desktop_menu_tree) {
		wlr_scene_node_destroy(&server->desktop_menu_tree->node);
		server->desktop_menu_tree = NULL;
	}
	int row_h = 32;
	int pad = 8;
	int w = 204;
	int h = pad * 2 + server->desktop_menu_count * row_h;
	server->desktop_menu_w = w;
	server->desktop_menu_h = h;
	server->desktop_menu_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_node_set_position(&server->desktop_menu_tree->node, server->desktop_menu_x, server->desktop_menu_y);
	wlr_scene_node_raise_to_top(&server->desktop_menu_tree->node);

	struct wlr_buffer *buf = NULL;
	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (raw) {
		uint32_t *px = (uint32_t *)raw;
		draw_rounded_panel_bg(px, w, h, server->cfg.canvas_color, server->cfg.accent_color, server->cfg.corner_radius);
		for (int i = 0; i < server->desktop_menu_count; i++) {
			int ry = pad + i * row_h;
			bool sel = (i == server->desktop_menu_sel && server->desktop_menu_enabled[i]);
			uint32_t fill_c = 0xFF282522;
			uint32_t bdr_c = 0x12FFFFFF;
			if (sel) {
				int r0 = ((fill_c >> 16) & 0xFF) + 20, g0 = ((fill_c >> 8) & 0xFF) + 20, b0 = (fill_c & 0xFF) + 20;
				fill_c = (0xF5u << 24) | ((uint32_t)(r0 > 255 ? 255 : r0) << 16) | ((uint32_t)(g0 > 255 ? 255 : g0) << 8) | (uint32_t)(b0 > 255 ? 255 : b0);
				bdr_c = 0x36FFFFFF;
			}
			ui_fill_rounded_rect(px, w, h, 8, ry + 2, w - 16, row_h - 4, 7, fill_c);
			ui_stroke_rounded_rect(px, w, h, 8, ry + 2, w - 16, row_h - 4, 7, bdr_c);
#ifndef HAVE_PANGO
			uint32_t tc = server->desktop_menu_enabled[i] ? (sel ? 0xFFFFFFFF : 0xFFE6E4E0) : 0xFF777470;
			fb_draw_text(px, w, w - 16, h, 18, ry + 9, 2, tc, server->desktop_menu_labels[i]);
#endif
		}
#ifdef HAVE_PANGO
		cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
		cairo_t *cr = cairo_create(surf);
		PangoLayout *layout = pango_cairo_create_layout(cr);
		PangoFontDescription *desc = wm_pango_font_px(15.5, false);
		pango_layout_set_font_description(layout, desc);
		pango_layout_set_width(layout, (w - 36) * PANGO_SCALE);
		pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
		pango_layout_set_single_paragraph_mode(layout, TRUE);
		for (int i = 0; i < server->desktop_menu_count; i++) {
			int ry = pad + i * row_h;
			bool sel = (i == server->desktop_menu_sel && server->desktop_menu_enabled[i]);
			if (server->desktop_menu_enabled[i]) {
				if (sel) cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 1.0);
				else cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);
			} else {
				cairo_set_source_rgba(cr, 0.50, 0.49, 0.47, 1.0);
			}
			pango_layout_set_text(layout, server->desktop_menu_labels[i], -1);
			int tw = 0, th = 0;
			pango_layout_get_pixel_size(layout, &tw, &th);
			cairo_move_to(cr, 18, ry + (row_h - th) / 2.0);
			pango_cairo_show_layout(cr, layout);
		}
		pango_font_description_free(desc);
		g_object_unref(layout);
		cairo_surface_flush(surf);
		cairo_destroy(cr);
		cairo_surface_destroy(surf);
#endif
		struct wm_pixel_buffer *pbuf = calloc(1, sizeof(*pbuf));
		if (pbuf) {
			wlr_buffer_init(&pbuf->base, &pixel_buffer_impl, w, h);
			pbuf->data = raw;
			pbuf->width = w;
			pbuf->height = h;
			pbuf->stride = stride;
			buf = &pbuf->base;
		} else {
			free(raw);
		}
	}
	if (buf) {
		wlr_scene_buffer_create(server->desktop_menu_tree, buf);
		wlr_buffer_drop(buf);
	}
}

static void show_desktop_menu(struct wm_server *server, int mx, int my, bool on_item) {
	server->desktop_menu_active = true;
	server->desktop_menu_on_item = on_item;
	server->desktop_menu_sel = -1;
	bool on_trash = false;
	if (on_item) {
		for (int i = 0; i < server->desktop_item_count; i++) {
			if (server->desktop_items[i].selected && server->desktop_items[i].is_trash) {
				on_trash = true;
				break;
			}
		}
	}
	if (on_item && on_trash) {
		server->desktop_menu_count = 2;
		snprintf(server->desktop_menu_labels[0], 32, "Open");
		server->desktop_menu_actions[0] = DMENU_OPEN;
		server->desktop_menu_enabled[0] = true;
		snprintf(server->desktop_menu_labels[1], 32, "Empty Trash");
		server->desktop_menu_actions[1] = DMENU_EMPTY_TRASH;
		server->desktop_menu_enabled[1] = true;
	} else if (on_item) {
		server->desktop_menu_count = 5;
		snprintf(server->desktop_menu_labels[0], 32, "Open");
		server->desktop_menu_actions[0] = DMENU_OPEN;
		server->desktop_menu_enabled[0] = true;
		snprintf(server->desktop_menu_labels[1], 32, "Copy");
		server->desktop_menu_actions[1] = DMENU_COPY;
		server->desktop_menu_enabled[1] = true;
		snprintf(server->desktop_menu_labels[2], 32, "Cut");
		server->desktop_menu_actions[2] = DMENU_CUT;
		server->desktop_menu_enabled[2] = true;
		snprintf(server->desktop_menu_labels[3], 32, "Rename");
		server->desktop_menu_actions[3] = DMENU_RENAME;
		server->desktop_menu_enabled[3] = true;
		snprintf(server->desktop_menu_labels[4], 32, "Delete");
		server->desktop_menu_actions[4] = DMENU_DELETE;
		server->desktop_menu_enabled[4] = true;
	} else {
		server->desktop_menu_count = 4;
		snprintf(server->desktop_menu_labels[0], 32, "New Folder");
		server->desktop_menu_actions[0] = DMENU_NEW_FOLDER;
		server->desktop_menu_enabled[0] = true;
		snprintf(server->desktop_menu_labels[1], 32, "New File");
		server->desktop_menu_actions[1] = DMENU_NEW_FILE;
		server->desktop_menu_enabled[1] = true;
		snprintf(server->desktop_menu_labels[2], 32, "Paste");
		server->desktop_menu_actions[2] = DMENU_PASTE;
		server->desktop_menu_enabled[2] = (server->desktop_clip_count > 0 || desktop_selection_has_files(server, NULL, NULL));
		snprintf(server->desktop_menu_labels[3], 32, "Refresh");
		server->desktop_menu_actions[3] = DMENU_REFRESH;
		server->desktop_menu_enabled[3] = true;
	}
	int mh = 16 + server->desktop_menu_count * 32;
	int mw = 204;
	struct wlr_output *co = wlr_output_layout_output_at(server->output_layout, mx, my);
	if (!co) {
		struct wm_output *fb = current_cursor_output(server);
		if (fb) co = fb->wlr_output;
	}
	if (co) {
		struct wlr_box ob;
		wlr_output_layout_get_box(server->output_layout, co, &ob);
		if (mx + mw > ob.x + ob.width - 4) mx = ob.x + ob.width - mw - 4;
		if (my + mh > ob.y + ob.height - 4) my = ob.y + ob.height - mh - 4;
		if (mx < ob.x + 4) mx = ob.x + 4;
		if (my < ob.y + BAR_H + 4) my = ob.y + BAR_H + 4;
	}
	server->desktop_menu_x = mx;
	server->desktop_menu_y = my;
	render_desktop_menu_ui(server);
}

static void hide_desktop_rename(struct wm_server *server) {
	server->desktop_rename_active = false;
	server->desktop_rename_sel_all = false;
	server->desktop_rename_idx = -1;
	server->desktop_rename_pos = 0;
	server->ln_repeat_kb = NULL;
	if (server->ln_repeat_timer) wl_event_source_timer_update(server->ln_repeat_timer, 0);
	if (server->desktop_rename_tree) {
		wlr_scene_node_destroy(&server->desktop_rename_tree->node);
		server->desktop_rename_tree = NULL;
	}
}

static void render_desktop_rename_ui(struct wm_server *server) {
	if (!server->desktop_rename_active) return;
	if (server->desktop_rename_tree) {
		wlr_scene_node_destroy(&server->desktop_rename_tree->node);
		server->desktop_rename_tree = NULL;
	}
	int w = server->desktop_rename_w;
	int h = server->desktop_rename_h;
	server->desktop_rename_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_node_set_position(&server->desktop_rename_tree->node, server->desktop_rename_x, server->desktop_rename_y);
	wlr_scene_node_raise_to_top(&server->desktop_rename_tree->node);

	struct wlr_buffer *buf = NULL;
	char txt[260];
	if (server->desktop_rename_sel_all) {
		snprintf(txt, sizeof(txt), "%s", server->desktop_rename_buf);
	} else {
		int rlen_r = (int)strlen(server->desktop_rename_buf);
		int rpos_r = server->desktop_rename_pos;
		if (rpos_r < 0) rpos_r = 0;
		if (rpos_r > rlen_r) rpos_r = rlen_r;
		snprintf(txt, sizeof(txt), "%.*s|%s", rpos_r, server->desktop_rename_buf, server->desktop_rename_buf + rpos_r);
	}
#ifdef HAVE_PANGO
	int text_max_w = w - 16;
	if (text_max_w < 24) text_max_w = 24;
	int tw = 0, th = 0;
	cairo_surface_t *msurf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
	cairo_t *mcr = cairo_create(msurf);
	PangoLayout *mlayout = pango_cairo_create_layout(mcr);
	PangoFontDescription *desc = wm_pango_font_px(16.5, false);
	pango_layout_set_font_description(mlayout, desc);
	pango_layout_set_width(mlayout, text_max_w * PANGO_SCALE);
	pango_layout_set_wrap(mlayout, PANGO_WRAP_WORD_CHAR);
	pango_layout_set_text(mlayout, txt, -1);
	pango_layout_get_pixel_size(mlayout, &tw, &th);
	g_object_unref(mlayout);
	cairo_destroy(mcr);
	cairo_surface_destroy(msurf);
	int box_h = th + 16;
	if (box_h < h) box_h = h;
	if (box_h > 320) box_h = 320;
	int stride_dr = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, w);
	uint8_t *raw_dr = (stride_dr > 0 && box_h > 0) ? calloc((size_t)box_h, (size_t)stride_dr) : NULL;
	if (raw_dr) {
	uint32_t *px_dr = (uint32_t *)raw_dr;
	draw_rounded_panel_bg(px_dr, w, box_h, server->cfg.canvas_color, server->cfg.accent_color, server->cfg.corner_radius);
	ui_fill_rounded_rect(px_dr, w, box_h, 4, 4, w - 8, box_h - 8, 6, 0xFF282522);
	ui_stroke_rounded_rect(px_dr, w, box_h, 4, 4, w - 8, box_h - 8, 6, 0x1CFFFFFF);
	if (server->desktop_rename_sel_all && txt[0]) {
		int sw = tw;
		if (sw > text_max_w) sw = text_max_w;
		int sh = th;
		if (sh > box_h - 14) sh = box_h - 14;
		uint32_t sel_fill = ((uint32_t)0x55u << 24) |
			((uint32_t)llround(server->cfg.accent_color[0] * 255.0f) << 16) |
			((uint32_t)llround(server->cfg.accent_color[1] * 255.0f) << 8) |
			(uint32_t)llround(server->cfg.accent_color[2] * 255.0f);
		ui_fill_rounded_rect(px_dr, w, box_h, 7, 7, sw + 4, sh + 2, 4, sel_fill);
	}
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw_dr, CAIRO_FORMAT_ARGB32, w, box_h, stride_dr);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	pango_layout_set_font_description(layout, desc);
	pango_layout_set_width(layout, text_max_w * PANGO_SCALE);
	pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
	pango_layout_set_text(layout, txt, -1);
	cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
	cairo_move_to(cr, 9, 8);
	pango_cairo_show_layout(cr, layout);
	g_object_unref(layout);
	cairo_surface_flush(surf);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
	struct wm_raw_pixels rp_dr = { raw_dr, w, box_h, (size_t)stride_dr };
	buf = wrap_raw_pixels(&rp_dr);
	}
	pango_font_description_free(desc);
#else
	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (raw) {
		uint32_t *px = (uint32_t *)raw;
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				bool bdr = (x == 0 || y == 0 || x == w - 1 || y == h - 1);
				px[y * w + x] = bdr ? 0xFFDB6D6D : 0xF81E2024;
			}
		}
		if (server->desktop_rename_sel_all && txt[0]) {
			int sw = (int)strlen(txt) * 12;
			if (sw > w - 16) sw = w - 16;
			uint8_t sr = (uint8_t)(0x1E * 0.72 + server->cfg.accent_color[0] * 255.0 * 0.28);
			uint8_t sg = (uint8_t)(0x20 * 0.72 + server->cfg.accent_color[1] * 255.0 * 0.28);
			uint8_t sb = (uint8_t)(0x24 * 0.72 + server->cfg.accent_color[2] * 255.0 * 0.28);
			uint32_t sel_col = 0xFF000000U | ((uint32_t)sr << 16) | ((uint32_t)sg << 8) | (uint32_t)sb;
			for (int sy = 5; sy < h - 5; sy++) {
				for (int sx = 7; sx < 7 + sw + 2 && sx < w - 2; sx++) {
					px[sy * w + sx] = sel_col;
				}
			}
		}
		fb_draw_text(px, w, w, h, 8, 7, 2, 0xFFF5F6F8, txt);
		struct wm_pixel_buffer *pbuf = calloc(1, sizeof(*pbuf));
		if (pbuf) {
			wlr_buffer_init(&pbuf->base, &pixel_buffer_impl, w, h);
			pbuf->data = raw;
			pbuf->width = w;
			pbuf->height = h;
			pbuf->stride = stride;
			buf = &pbuf->base;
		} else {
			free(raw);
		}
	}
#endif
	if (buf) {
		wlr_scene_buffer_create(server->desktop_rename_tree, buf);
		wlr_buffer_drop(buf);
	}
}

static void desktop_start_rename(struct wm_server *server, int idx) {
	if (idx < 0 || idx >= server->desktop_item_count) return;
	hide_desktop_menu(server);
	server->desktop_rename_active = true;
	server->desktop_rename_sel_all = false;
	server->desktop_rename_idx = idx;
	snprintf(server->desktop_rename_buf, sizeof(server->desktop_rename_buf), "%s", server->desktop_items[idx].name);
	server->desktop_rename_pos = (int)strlen(server->desktop_rename_buf);
	struct wm_output *out = server->desktop_items[idx].output;
	if (!out) {
		out = desktop_output_for_point(server,
			server->desktop_items[idx].x + server->desktop_items[idx].cell_w / 2.0,
			server->desktop_items[idx].y + server->desktop_items[idx].cell_h / 2.0);
	}
	struct wlr_box ob = {0, 0, 1280, 720};
	if (out && out->wlr_output) {
		wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	} else if (!wl_list_empty(&server->outputs)) {
		struct wm_output *first = wl_container_of(server->outputs.next, first, link);
		if (first->wlr_output) wlr_output_layout_get_box(server->output_layout, first->wlr_output, &ob);
	}
	int w = 220;
	if (ob.width > 32 && w > ob.width - 16) w = ob.width - 16;
	int h = 30;
	int x = server->desktop_items[idx].x + (server->desktop_items[idx].cell_w - w) / 2;
	int y = server->desktop_items[idx].y + server->desktop_items[idx].cell_h - 24;
	if (x < ob.x + 8) x = ob.x + 8;
	if (x > ob.x + ob.width - w - 8) x = ob.x + ob.width - w - 8;
	if (y < ob.y + BAR_H + 8) y = ob.y + BAR_H + 8;
	if (y > ob.y + ob.height - h - 8) y = ob.y + ob.height - h - 8;
	server->desktop_rename_w = w;
	server->desktop_rename_h = h;
	server->desktop_rename_x = x;
	server->desktop_rename_y = y;
	render_desktop_rename_ui(server);
}

static bool desktop_grid_cell_occupied(struct wm_server *server, struct wm_output *out, int ws, int ignore_idx, int x, int y) {
	for (int k = 0; k < server->desktop_item_count; k++) {
		if (k == ignore_idx) continue;
		if (server->desktop_items[k].ws != ws) continue;
		if (server->desktop_items[k].output != out) continue;
		if (server->desktop_items[k].x == x && server->desktop_items[k].y == y) {
			return true;
		}
	}
	return false;
}

static bool desktop_snap_to_free_grid(struct wm_server *server, struct wm_output *out, int ws, int ignore_idx,
                                      int cw, int ch, int *x, int *y,
                                      const int *extra_xs, const int *extra_ys, int extra_cnt) {
	struct wlr_box ob = {0, 0, 1280, 720};
	if (out && out->wlr_output) {
		wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	} else if (!wl_list_empty(&server->outputs)) {
		struct wm_output *first = wl_container_of(server->outputs.next, first, link);
		if (first->wlr_output) wlr_output_layout_get_box(server->output_layout, first->wlr_output, &ob);
	}
	int start_x = ob.x + 24;
	int start_y = ob.y + BAR_H + 24;
	int step_x = cw + 16;
	int step_y = ch + 12;
	int max_col = (ob.width - 24 - cw + 12) / step_x;
	int max_row = (ob.height - BAR_H - 24 - ch + 8) / step_y;
	if (max_col < 0) max_col = 0;
	if (max_row < 0) max_row = 0;
	int col = (int)llround((double)(*x - start_x) / (double)step_x);
	int row = (int)llround((double)(*y - start_y) / (double)step_y);
	if (col < 0) col = 0;
	if (col > max_col) col = max_col;
	if (row < 0) row = 0;
	if (row > max_row) row = max_row;
	double req_x = (double)*x;
	double req_y = (double)*y;
	int best_x = start_x + col * step_x;
	int best_y = start_y + row * step_y;
	int best_dist = -1;
	double best_pdist = -1.0;
	bool found = false;
	for (int c = 0; c <= max_col; c++) {
		for (int r = 0; r <= max_row; r++) {
			int cx = start_x + c * step_x;
			int cy = start_y + r * step_y;
			bool busy = false;
			if (ws >= 0 && desktop_grid_cell_occupied(server, out, ws, ignore_idx, cx, cy)) {
				busy = true;
			}
			if (!busy && extra_xs && extra_ys) {
				for (int e = 0; e < extra_cnt; e++) {
					if (extra_xs[e] == cx && extra_ys[e] == cy) {
						busy = true;
						break;
					}
				}
			}
			if (busy) continue;
			int dc = c - col;
			int dr = r - row;
			int dist = dc * dc + dr * dr;
			double dx = (double)cx - req_x;
			double dy = (double)cy - req_y;
			double pdist = dx * dx + dy * dy;
			if (!found || dist < best_dist || (dist == best_dist && pdist < best_pdist)) {
				found = true;
				best_dist = dist;
				best_pdist = pdist;
				best_x = cx;
				best_y = cy;
				if (dist == 0) break;
			}
		}
		if (found && best_dist == 0) break;
	}
	if (found) {
		*x = best_x;
		*y = best_y;
		return true;
	}
	*x = start_x + col * step_x;
	*y = start_y + row * step_y;
	return false;
}

static void desktop_commit_rename(struct wm_server *server) {
	int idx = server->desktop_rename_idx;
	if (!server->desktop_rename_active || idx < 0 || idx >= server->desktop_item_count) {
		hide_desktop_rename(server);
		return;
	}
	char *new_name = trim_str(server->desktop_rename_buf);
	if (new_name[0] && strchr(new_name, '/') == NULL && strcmp(new_name, ".") != 0 && strcmp(new_name, "..") != 0 &&
	    strcmp(new_name, server->desktop_items[idx].name) != 0) {
		int item_ws = server->desktop_items[idx].ws;
		char dir_path[512];
		desktop_get_ws_dir_for(server, item_ws, dir_path, sizeof(dir_path));
		char new_path[768];
		snprintf(new_path, sizeof(new_path), "%s/%s", dir_path, new_name);
		if (access(new_path, F_OK) != 0) {
			int old_x = server->desktop_items[idx].x;
			int old_y = server->desktop_items[idx].y;
			if (server->cfg.desktop_grid) {
				struct wm_output *io = server->desktop_items[idx].output;
				if (!io) io = desktop_output_for_point(server, old_x + server->desktop_items[idx].cell_w / 2.0, old_y + server->desktop_items[idx].cell_h / 2.0);
				desktop_snap_to_free_grid(server, io, item_ws, idx, server->desktop_items[idx].cell_w, server->desktop_items[idx].cell_h, &old_x, &old_y, NULL, NULL, 0);
			}
			if (rename(server->desktop_items[idx].full_path, new_path) == 0) {
				snprintf(server->desktop_items[idx].name, sizeof(server->desktop_items[idx].name), "%s", new_name);
				snprintf(server->desktop_items[idx].full_path, sizeof(server->desktop_items[idx].full_path), "%s", new_path);
				server->desktop_items[idx].x = old_x;
				server->desktop_items[idx].y = old_y;
				desktop_save_positions_ws(server, item_ws);
			}
		}
	}
	hide_desktop_rename(server);
	desktop_rescan_and_render(server);
}

static void desktop_create_new_at(struct wm_server *server, bool is_dir, int cx, int cy) {
	char dir_path[512];
	desktop_get_ws_dir(server, dir_path, sizeof(dir_path));
	mkdir(dir_path, 0755);
	char new_path[768];
	desktop_make_unique_path(dir_path, is_dir ? "New Folder" : "New File.txt", is_dir, new_path, sizeof(new_path));
	if (is_dir) {
		if (mkdir(new_path, 0755) != 0) return;
	} else {
		FILE *f = fopen(new_path, "w");
		if (!f) return;
		fclose(f);
	}
	desktop_rescan_and_render(server);
	int target_idx = -1;
	for (int i = 0; i < server->desktop_item_count; i++) {
		bool match = (strcmp(server->desktop_items[i].full_path, new_path) == 0);
		server->desktop_items[i].selected = match;
		desktop_update_item_selection(server, i);
		if (match) target_idx = i;
	}
	if (target_idx >= 0) {
		int cw = server->desktop_items[target_idx].cell_w;
		int ch = server->desktop_items[target_idx].cell_h;
		int nx = cx - cw / 2;
		int ny = cy - ch / 2;
		struct wlr_box ob = {0, 0, 1280, 720};
		struct wlr_output *target_wlr = wlr_output_layout_output_at(server->output_layout, cx, cy);
		if (target_wlr) {
			wlr_output_layout_get_box(server->output_layout, target_wlr, &ob);
		} else if (!wl_list_empty(&server->outputs)) {
			struct wm_output *first = wl_container_of(server->outputs.next, first, link);
			if (first->wlr_output) wlr_output_layout_get_box(server->output_layout, first->wlr_output, &ob);
		}
		struct wm_output *new_out = desktop_output_for_point(server, cx, cy);
		if (server->cfg.desktop_grid) {
			desktop_snap_to_free_grid(server, new_out, server->desktop_items[target_idx].ws, target_idx, cw, ch, &nx, &ny, NULL, NULL, 0);
		} else {
			if (nx < ob.x) nx = ob.x;
			if (ny < ob.y + BAR_H) ny = ob.y + BAR_H;
		}
		if (new_out) server->desktop_items[target_idx].output = new_out;
		server->desktop_items[target_idx].x = nx;
		server->desktop_items[target_idx].y = ny;
		if (server->desktop_items[target_idx].tree) {
			wlr_scene_node_set_position(&server->desktop_items[target_idx].tree->node, nx, ny);
		}
		desktop_save_positions(server);
		desktop_start_rename(server, target_idx);
	}
}

static void desktop_create_new(struct wm_server *server, bool is_dir) {
	int cx = server->cursor ? (int)llround(server->cursor->x) : 100;
	int cy = server->cursor ? (int)llround(server->cursor->y) : 100;
	desktop_create_new_at(server, is_dir, cx, cy);
}

static void desktop_execute_menu_action(struct wm_server *server, int act) {
	hide_desktop_menu(server);
	switch (act) {
	case DMENU_OPEN:
		for (int i = 0; i < server->desktop_item_count; i++) {
			if (server->desktop_items[i].selected) {
				desktop_open_item(server, server->desktop_items[i].full_path);
				break;
			}
		}
		break;
	case DMENU_COPY:
		desktop_copy_selected(server, false);
		break;
	case DMENU_CUT:
		desktop_copy_selected(server, true);
		break;
	case DMENU_RENAME:
		for (int i = 0; i < server->desktop_item_count; i++) {
			if (server->desktop_items[i].selected) {
				desktop_start_rename(server, i);
				break;
			}
		}
		break;
	case DMENU_DELETE:
		desktop_delete_selected(server);
		break;
	case DMENU_NEW_FOLDER:
		desktop_create_new_at(server, true, server->desktop_menu_x, server->desktop_menu_y);
		break;
	case DMENU_NEW_FILE:
		desktop_create_new_at(server, false, server->desktop_menu_x, server->desktop_menu_y);
		break;
	case DMENU_PASTE:
		desktop_paste(server);
		break;
	case DMENU_REFRESH:
		desktop_rescan_and_render(server);
		break;
	case DMENU_EMPTY_TRASH:
		desktop_empty_trash(server);
		break;
	default:
		break;
	}
}

static void apply_output_wallpaper(struct wm_output *output) {
	struct wm_server *server = output->server;
	struct wlr_box out_box;
	wlr_output_layout_get_box(server->output_layout, output->wlr_output, &out_box);
	if (out_box.width <= 0 || out_box.height <= 0) return;

	const char *wp_path = server->cfg.wallpaper;
	for (int i = 0; i < server->cfg.output_cfg_count; i++) {
		if (strcmp(server->cfg.output_cfgs[i].name, output->wlr_output->name) == 0 &&
		    server->cfg.output_cfgs[i].wallpaper[0] != '\0') {
			wp_path = server->cfg.output_cfgs[i].wallpaper;
			break;
		}
	}
	if (output->wp_buf != NULL &&
	    (strcmp(output->cur_wp_path, wp_path) != 0 || output->cur_wp_blur != server->cfg.blur_wallpaper)) {
		wlr_buffer_unlock(output->wp_buf);
		output->wp_buf = NULL;
	}
	if (output->wp_buf == NULL && wp_path[0] != '\0') {
		struct wm_output *other_out;
		wl_list_for_each(other_out, &server->outputs, link) {
			if (other_out != output && other_out->wp_buf != NULL &&
			    strcmp(other_out->cur_wp_path, wp_path) == 0 &&
			    other_out->cur_wp_blur == server->cfg.blur_wallpaper) {
				output->wp_buf = wlr_buffer_lock(other_out->wp_buf);
				output->wp_loading = false;
				snprintf(output->cur_wp_path, sizeof(output->cur_wp_path), "%s", wp_path);
				output->cur_wp_blur = server->cfg.blur_wallpaper;
				break;
			}
		}
	}
	if (output->wp_buf == NULL && wp_path[0] != '\0') {
		if (!output->wp_loading || strcmp(output->loading_wp_path, wp_path) != 0 || output->loading_wp_blur != server->cfg.blur_wallpaper) {
			output->wp_loading = true;
			snprintf(output->loading_wp_path, sizeof(output->loading_wp_path), "%s", wp_path);
			output->loading_wp_blur = server->cfg.blur_wallpaper;
			struct wm_task *wtask = calloc(1, sizeof(*wtask));
			if (wtask) {
				wtask->type = TASK_LOAD_WALLPAPER;
				snprintf(wtask->cmd, sizeof(wtask->cmd), "%s", wp_path);
				wtask->arg_bool = server->cfg.blur_wallpaper;
				pthread_mutex_lock(&server->queue_mutex);
				if (server->task_tail) server->task_tail->next = wtask;
				else server->task_head = wtask;
				server->task_tail = wtask;
				pthread_cond_signal(&server->queue_cond);
				pthread_mutex_unlock(&server->queue_mutex);
			} else {
				output->wp_loading = false;
			}
		}
	} else if (wp_path[0] == '\0') {
		output->wp_loading = false;
		output->cur_wp_path[0] = '\0';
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
				double sx = (bw - src_w) / 2.0;
				double sy = (bh - src_h) / 2.0;
				if (sx < 0.0) sx = 0.0;
				if (sy < 0.0) sy = 0.0;
				if (sx + src_w > bw) src_w = bw - sx;
				if (sy + src_h > bh) src_h = bh - sy;
				struct wlr_fbox src_box = {
					.x = sx,
					.y = sy,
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

struct ov_scale_ctx {
	struct wm_toplevel *toplevel;
	double scale;
};

static void scale_buffer_iter(
	struct wlr_scene_buffer *buffer,
	int sx,
	int sy,
	void *data
) {
	(void)sx;
	(void)sy;
	struct ov_scale_ctx *ctx = data;
	double sc = ctx->scale;
	if (!buffer) return;
	struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(buffer);
	struct wm_toplevel *t = ctx->toplevel;
	struct wlr_subsurface *sub = (ss && ss->surface) ? wlr_subsurface_try_from_wlr_surface(ss->surface) : NULL;
	if (sc >= 0.99) {
		if (sub && buffer->node.parent) {
			wlr_scene_node_set_position(&buffer->node.parent->node, sub->current.x, sub->current.y);
		}
		if (buffer->src_box.width > 0 || buffer->src_box.height > 0) {
			wlr_scene_buffer_set_source_box(buffer, NULL);
		}
		if (buffer->dst_width != 0 || buffer->dst_height != 0) {
			wlr_scene_buffer_set_dest_size(buffer, 0, 0);
		}
	} else {
		struct wlr_box geo = (t && t->xdg_toplevel && t->xdg_toplevel->base) ? t->xdg_toplevel->base->geometry : (struct wlr_box){0};
		struct wlr_box out_fb = {0};
		bool has_fb = false;
		if (t && t->server && t->scene_tree && !t->cross_output_anim && !t->animating_pos && !(t == t->server->grabbed_toplevel && t->server->cursor_mode == CURSOR_MOVE)) {
			struct wm_output *tout = output_for_toplevel(t);
			if (tout && tout->wlr_output) {
				wlr_output_layout_get_box(t->server->output_layout, tout->wlr_output, &out_fb);
				if (out_fb.width > 0 && out_fb.height > 0) has_fb = true;
			}
		}
		if (ss && ss->surface && t && t->xdg_toplevel && t->xdg_toplevel->base &&
		    ss->surface == t->xdg_toplevel->base->surface &&
		    geo.width > 0 && geo.height > 0) {
			int sw_s = ss->surface->current.width;
			int sh_s = ss->surface->current.height;
			int cw_use = geo.width > 0 ? geo.width : sw_s;
			int ch_use = geo.height > 0 ? geo.height : sh_s;
			if (sw_s > 0 && geo.x >= 0 && geo.x < sw_s && cw_use > sw_s - geo.x) cw_use = sw_s - geo.x;
			if (sh_s > 0 && geo.y >= 0 && geo.y < sh_s && ch_use > sh_s - geo.y) ch_use = sh_s - geo.y;
			if (cw_use < 1) cw_use = 1;
			if (ch_use < 1) ch_use = 1;
			if (t->server && t->server->overview_mode &&
			    toplevel_is_tiled(t) && !t->is_fullscreen && !t->maximized) {
				struct wm_output *tout = output_for_toplevel(t);
				if (tout) {
					int tile_cw = 0, tile_ch = 0;
					get_tile_content_size(t, tout, &tile_cw, &tile_ch);
					if (tile_cw > 0 && cw_use > tile_cw) cw_use = tile_cw;
					if (tile_ch > 0 && ch_use > tile_ch) ch_use = tile_ch;
				}
			}
			int buf_w = buffer->buffer ? buffer->buffer->width : 0;
			int buf_h = buffer->buffer ? buffer->buffer->height : 0;
			struct wlr_fbox crop = {0};
			bool has_crop = false;
			if (geo.x <= 0 && geo.y <= 0 && cw_use >= sw_s && ch_use >= sh_s && !ss->surface->current.viewport.has_src) {
				has_crop = false;
			} else if (ss->surface->current.viewport.has_src && sw_s > 0 && sh_s > 0) {
				struct wlr_fbox vsrc = ss->surface->current.viewport.src;
				double vx_scale = vsrc.width / (double)sw_s;
				double vy_scale = vsrc.height / (double)sh_s;
				crop = (struct wlr_fbox){
					.x = vsrc.x + (geo.x >= 0 ? (double)geo.x : 0.0) * vx_scale,
					.y = vsrc.y + (geo.y >= 0 ? (double)geo.y : 0.0) * vy_scale,
					.width = (double)cw_use * vx_scale,
					.height = (double)ch_use * vy_scale
				};
				has_crop = (crop.width > 0.0 && crop.height > 0.0);
			} else if (sw_s > 0 && sh_s > 0 && buf_w > 0 && buf_h > 0) {
				double sx_scale = (double)buf_w / (double)sw_s;
				double sy_scale = (double)buf_h / (double)sh_s;
				double cx = (geo.x >= 0 ? (double)geo.x : 0.0) * sx_scale;
				double cy = (geo.y >= 0 ? (double)geo.y : 0.0) * sy_scale;
				double cw_c = (double)cw_use * sx_scale;
				double ch_c = (double)ch_use * sy_scale;
				if (cx >= buf_w) cx = 0.0;
				if (cy >= buf_h) cy = 0.0;
				if (cx + cw_c > buf_w) cw_c = buf_w - cx;
				if (cy + ch_c > buf_h) ch_c = buf_h - cy;
				if (cw_c > 0.0 && ch_c > 0.0) {
					crop = (struct wlr_fbox){ .x = cx, .y = cy, .width = cw_c, .height = ch_c };
					has_crop = true;
				}
			}
			int dw = (int)llround(cw_use * sc);
			int dh = (int)llround(ch_use * sc);
			if (dw < 1) dw = 1;
			if (dh < 1) dh = 1;
			if (has_fb && t->scene_tree->node.x + dw > out_fb.x + out_fb.width) {
				int max_dw = (out_fb.x + out_fb.width) - t->scene_tree->node.x;
				if (max_dw < 1) max_dw = 1;
				if (max_dw < dw) {
					double ratio = (double)max_dw / (double)dw;
					dw = max_dw;
					if (has_crop) {
						crop.width *= ratio;
					} else if (buf_w > 0 && buf_h > 0) {
						crop = (struct wlr_fbox){ .x = 0.0, .y = 0.0, .width = buf_w * ratio, .height = (double)buf_h };
						has_crop = true;
					}
				}
			}
			if (has_crop) {
				if (fabs(buffer->src_box.x - crop.x) > 1e-4 || fabs(buffer->src_box.y - crop.y) > 1e-4 ||
				    fabs(buffer->src_box.width - crop.width) > 1e-4 || fabs(buffer->src_box.height - crop.height) > 1e-4) {
					wlr_scene_buffer_set_source_box(buffer, &crop);
				}
			} else if (buffer->src_box.width > 0 || buffer->src_box.height > 0) {
				wlr_scene_buffer_set_source_box(buffer, NULL);
			}
			if (buffer->dst_width != dw || buffer->dst_height != dh) {
				wlr_scene_buffer_set_dest_size(buffer, dw, dh);
			}
			return;
		}
		int sub_nx = 0;
		if (sub && buffer->node.parent) {
			int ox = (t && t->xdg_toplevel && t->xdg_toplevel->base && sub->parent == t->xdg_toplevel->base->surface) ? geo.x : 0;
			int oy = (t && t->xdg_toplevel && t->xdg_toplevel->base && sub->parent == t->xdg_toplevel->base->surface) ? geo.y : 0;
			int nx = (int)llround((sub->current.x - ox) * sc);
			int ny = (int)llround((sub->current.y - oy) * sc);
			sub_nx = nx;
			if (buffer->node.parent->node.x != nx || buffer->node.parent->node.y != ny) {
				wlr_scene_node_set_position(&buffer->node.parent->node, nx, ny);
			}
		}
		double bw = 0.0, bh = 0.0;
		if (ss) {
			bw = ss->surface->current.width;
			bh = ss->surface->current.height;
		} else if (buffer->buffer) {
			bw = buffer->buffer->width;
			bh = buffer->buffer->height;
		}
		if (bw > 0.0 && bh > 0.0) {
			double vis_bw = bw, vis_bh = bh;
			if (sub && t && t->server && t->server->overview_mode && toplevel_is_tiled(t) && !t->is_fullscreen && !t->maximized) {
				struct wm_output *tout = output_for_toplevel(t);
				if (tout) {
					int tile_cw = 0, tile_ch = 0;
					get_tile_content_size(t, tout, &tile_cw, &tile_ch);
					bool resizing_this = (t == t->server->grabbed_toplevel && t->server->cursor_mode == CURSOR_RESIZE);
					int ox = (t->xdg_toplevel && t->xdg_toplevel->base && sub->parent == t->xdg_toplevel->base->surface) ? geo.x : 0;
					int oy = (t->xdg_toplevel && t->xdg_toplevel->base && sub->parent == t->xdg_toplevel->base->surface) ? geo.y : 0;
					int rx = sub->current.x - ox;
					int ry = sub->current.y - oy;
					if (!resizing_this && tile_cw > 0 && rx + vis_bw > tile_cw) vis_bw = tile_cw - rx;
					if (tile_ch > 0 && ry + vis_bh > tile_ch) vis_bh = tile_ch - ry;
					if (vis_bw < 1.0) vis_bw = 1.0;
					if (vis_bh < 1.0) vis_bh = 1.0;
				}
			}
			int dw = (int)llround(vis_bw * sc);
			int dh = (int)llround(vis_bh * sc);
			if (dw < 1) dw = 1;
			if (dh < 1) dh = 1;
			struct wlr_fbox scrop = {0};
			bool has_scrop = false;
			if (ss && ss->surface->current.viewport.has_src) {
				struct wlr_fbox vsrc = ss->surface->current.viewport.src;
				scrop = (struct wlr_fbox){
					.x = vsrc.x,
					.y = vsrc.y,
					.width = vsrc.width * (vis_bw / bw),
					.height = vsrc.height * (vis_bh / bh)
				};
				has_scrop = (vis_bw < bw || vis_bh < bh || vsrc.width > 0.0);
			} else if ((vis_bw < bw || vis_bh < bh) && buffer->buffer) {
				double sx_s = (double)buffer->buffer->width / bw;
				double sy_s = (double)buffer->buffer->height / bh;
				scrop = (struct wlr_fbox){ .x = 0.0, .y = 0.0, .width = vis_bw * sx_s, .height = vis_bh * sy_s };
				has_scrop = true;
			}
			if (has_fb && sub && t && t->xdg_toplevel && t->xdg_toplevel->base &&
			    sub->parent == t->xdg_toplevel->base->surface &&
			    t->scene_tree->node.x + sub_nx + dw > out_fb.x + out_fb.width) {
				int max_dw = (out_fb.x + out_fb.width) - (t->scene_tree->node.x + sub_nx);
				if (max_dw < 1) max_dw = 1;
				if (max_dw < dw) {
					double ratio = (double)max_dw / (double)dw;
					dw = max_dw;
					if (has_scrop) {
						scrop.width *= ratio;
					} else if (buffer->buffer && buffer->buffer->width > 0 && buffer->buffer->height > 0) {
						scrop = (struct wlr_fbox){ .x = 0.0, .y = 0.0, .width = buffer->buffer->width * ratio, .height = (double)buffer->buffer->height };
						has_scrop = true;
					}
				}
			}
			if (has_scrop) {
				if (fabs(buffer->src_box.x - scrop.x) > 1e-4 || fabs(buffer->src_box.y - scrop.y) > 1e-4 ||
				    fabs(buffer->src_box.width - scrop.width) > 1e-4 || fabs(buffer->src_box.height - scrop.height) > 1e-4) {
					wlr_scene_buffer_set_source_box(buffer, &scrop);
				}
			} else if (buffer->src_box.width > 0 || buffer->src_box.height > 0) {
				wlr_scene_buffer_set_source_box(buffer, NULL);
			}
			if (buffer->dst_width != dw || buffer->dst_height != dh) {
				wlr_scene_buffer_set_dest_size(buffer, dw, dh);
			}
		}
	}
}

static void apply_overview_scale(struct wm_toplevel *t, double scale) {
	struct ov_scale_ctx ctx = { .toplevel = t, .scale = scale };
	wlr_scene_node_for_each_buffer(&t->content_tree->node, scale_buffer_iter, &ctx);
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

static void apply_toplevel_opacity(struct wm_toplevel *t) {
	if (!t || !t->content_tree) return;
	float a = (float)t->anim_alpha;
	if (a < 0.0f) a = 0.0f;
	if (a > 1.0f) a = 1.0f;
	wlr_scene_node_for_each_buffer(&t->content_tree->node, opacity_iter, &a);

	const float *base_bcol = t->active
		? (t->server->overview_mode ? t->server->cfg.accent_color : t->server->cfg.border_color)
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
	bool old_blur = server->cfg.blur_wallpaper;
	float old_canvas[4];
	memcpy(old_canvas, server->cfg.canvas_color, sizeof(old_canvas));
	int old_ct = server->cfg.color_temp;
	load_config(server);
	bool canvas_changed = memcmp(old_canvas, server->cfg.canvas_color, sizeof(old_canvas)) != 0;
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		update_toplevel_decorations(t);
		if (t->animating_alpha || t->anim_alpha < 0.999) apply_toplevel_opacity(t);
	}
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		bool prev_bar = out->bar_enabled;
		out->bar_enabled = server->cfg.output_bar;
		for (int i = 0; i < server->cfg.output_cfg_count; i++) {
			if (strcmp(server->cfg.output_cfgs[i].name, out->wlr_output->name) == 0 && server->cfg.output_cfgs[i].bar) {
				out->bar_enabled = true;
				break;
			}
		}
		apply_output_config_mode(server, out->wlr_output);
		const char *wp_path = server->cfg.wallpaper;
		for (int i = 0; i < server->cfg.output_cfg_count; i++) {
			if (strcmp(server->cfg.output_cfgs[i].name, out->wlr_output->name) == 0 &&
			    server->cfg.output_cfgs[i].wallpaper[0] != '\0') {
				wp_path = server->cfg.output_cfgs[i].wallpaper;
				break;
			}
		}
		if (!out->ws_canvas_tree || old_blur != server->cfg.blur_wallpaper ||
		    strcmp(out->cur_wp_path, wp_path) != 0 || (canvas_changed && !wp_path[0])) {
			apply_output_wallpaper(out);
		}
		if (prev_bar != out->bar_enabled || canvas_changed) {
			update_output_bar(server, out);
		}
		if (old_ct != server->cfg.color_temp) {
			apply_output_warmth(server, out);
		}
	}
	update_output_manager_config(server);
	desktop_rescan_and_render(server);
	struct wm_keyboard *kb;
	wl_list_for_each(kb, &server->keyboards, link) {
		wlr_keyboard_set_repeat_info(kb->wlr_keyboard, server->cfg.repeat_rate, server->cfg.repeat_delay);
	}
	{
		const char *lwp = server->cfg.lock_wallpaper[0] ? server->cfg.lock_wallpaper : server->cfg.wallpaper;
		if (strcmp(server->cur_lock_wp_path, lwp) != 0) {
			if (server->lock_wp_buf) { wlr_buffer_unlock(server->lock_wp_buf); server->lock_wp_buf = NULL; }
			if (server->lock_active) render_lock_screen(server);
			else preload_lock_wallpaper(server);
		}
	}
	if (server->overview_mode) layout_overview(server);
	else layout_tiling(server, focused_wm_toplevel(server));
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
	inotify_add_watch(server->inotify_fd, dir, IN_CLOSE_WRITE | IN_MOVED_TO);
	server->inotify_source = wl_event_loop_add_fd(
		wl_display_get_event_loop(server->wl_display),
		server->inotify_fd,
		WL_EVENT_READABLE,
		handle_config_inotify,
		server
	);
}

static void ss_freeze_apply_idle(void *data);

static int ss_freeze_timeout_cb(void *data) {
	struct wm_server *server = data;
	if (!server->screenshot_mode) return 0;
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		out->ss_freeze_pending = false;
	}
	ss_freeze_apply_idle(server);
	return 0;
}

static void update_pointer_constraint(struct wm_server *server);
static void process_cursor_motion(struct wm_server *server, uint32_t time);
static void clear_window_focus(struct wm_server *server);
static void focus_toplevel(struct wm_toplevel *toplevel);
static struct wm_toplevel *focused_wm_toplevel(struct wm_server *server);

static void restore_cursor_after_screenshot(struct wm_server *server) {
	if (!server || !server->cursor || !server->seat) return;
	if (server->screenshot_mode || server->ss_cursor_hidden || server->color_picker_mode) return;
	if (server->cursor_mode != CURSOR_PASSTHROUGH) return;
	if (server->ss_has_saved_cursor) {
		wlr_cursor_warp(server->cursor, NULL, server->ss_saved_cursor_x, server->ss_saved_cursor_y);
		server->ss_has_saved_cursor = false;
	}
	if (server->ss_prev_focus) {
		struct wm_toplevel *prev = server->ss_prev_focus;
		server->ss_prev_focus = NULL;
		if (!prev->closing && !prev->minimized) {
			focus_toplevel(prev);
		}
	}
	update_pointer_constraint(server);
	struct wlr_surface *focused = server->seat->pointer_state.focused_surface;
	if ((server->active_constraint &&
	     server->active_constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED) ||
	    (focused && server->client_cursor_hidden)) {
		wlr_cursor_unset_image(server->cursor);
		return;
	}
	if (focused) {
		wlr_seat_pointer_notify_clear_focus(server->seat);
		process_cursor_motion(server, (uint32_t)monotonic_ms());
		wlr_seat_pointer_notify_frame(server->seat);
		wl_display_flush_clients(server->wl_display);
		return;
	}
	process_cursor_motion(server, (uint32_t)monotonic_ms());
	if (!server->seat->pointer_state.focused_surface) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
	}
	wlr_seat_pointer_notify_frame(server->seat);
	wl_display_flush_clients(server->wl_display);
}

static void hide_screenshot_ui_ex(struct wm_server *server, bool restore_cursor) {
	server->screenshot_mode = false;
	server->ss_dragging = false;
	if (server->ss_freeze_timer) {
		wl_event_source_timer_update(server->ss_freeze_timer, 0);
	}
	if (server->ss_tree) {
		wlr_scene_node_destroy(&server->ss_tree->node);
		server->ss_tree = NULL;
	}
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		out->ss_freeze_pending = false;
		if (out->ss_freeze_node) {
			wlr_scene_node_destroy(&out->ss_freeze_node->node);
			out->ss_freeze_node = NULL;
		}
		if (out->ss_freeze_buf) { wlr_buffer_drop(out->ss_freeze_buf); out->ss_freeze_buf = NULL; out->ss_freeze_raw = NULL; }
		else { free(out->ss_freeze_raw); out->ss_freeze_raw = NULL; }
		out->ss_freeze_w = 0;
		out->ss_freeze_h = 0;
	}
	memset(server->ss_dim, 0, sizeof(server->ss_dim));
	memset(server->ss_bdr, 0, sizeof(server->ss_bdr));
	server->ss_cursor_hidden = false;
	if (server->warmth_tree && server->cfg.color_temp > 0 && server->cfg.color_temp < 6500) {
		wlr_scene_node_set_enabled(&server->warmth_tree->node, true);
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
	if (restore_cursor) {
		restore_cursor_after_screenshot(server);
	}
	if (!any_output_fullscreen(server)) schedule_malloc_trim(server);
}

static void hide_screenshot_ui(struct wm_server *server) {
	hide_screenshot_ui_ex(server, true);
}

static void update_screenshot_ui(struct wm_server *server) {
	if (!server->screenshot_mode || !server->ss_tree) return;
	struct wlr_box ob = {0};
	bool have_ob = false;
	struct wm_output *it_out;
	wl_list_for_each(it_out, &server->outputs, link) {
		if (!it_out->wlr_output || !it_out->wlr_output->enabled) continue;
		struct wlr_box obox = {0};
		wlr_output_layout_get_box(server->output_layout, it_out->wlr_output, &obox);
		if (obox.width <= 0 || obox.height <= 0) continue;
		if (!have_ob) {
			ob = obox;
			have_ob = true;
		} else {
			int x1 = obox.x < ob.x ? obox.x : ob.x;
			int y1 = obox.y < ob.y ? obox.y : ob.y;
			int x2 = (obox.x + obox.width) > (ob.x + ob.width) ? (obox.x + obox.width) : (ob.x + ob.width);
			int y2 = (obox.y + obox.height) > (ob.y + ob.height) ? (obox.y + obox.height) : (ob.y + ob.height);
			ob.x = x1;
			ob.y = y1;
			ob.width = x2 - x1;
			ob.height = y2 - y1;
		}
	}
	if (!have_ob || ob.width <= 0 || ob.height <= 0) return;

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

	if (sx < ob.x) { sw -= (ob.x - sx); sx = ob.x; }
	if (sy < ob.y) { sh -= (ob.y - sy); sy = ob.y; }
	if (sx + sw > ob.x + ob.width) sw = (ob.x + ob.width) - sx;
	if (sy + sh > ob.y + ob.height) sh = (ob.y + ob.height) - sy;
	if (sw < 1) sw = 1;
	if (sh < 1) sh = 1;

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
	wlr_scene_node_set_enabled(&server->ss_tree->node, false);
	wlr_scene_node_raise_to_top(&server->ss_tree->node);
	server->ss_prev_focus = focused_wm_toplevel(server);
	server->ss_saved_cursor_x = server->cursor->x;
	server->ss_saved_cursor_y = server->cursor->y;
	server->ss_has_saved_cursor = true;
	clear_window_focus(server);
	update_pointer_constraint(server);
	server->ss_cursor_hidden = true;
	if (server->warmth_tree) wlr_scene_node_set_enabled(&server->warmth_tree->node, false);
	wlr_cursor_unset_image(server->cursor);
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (out->wlr_output && out->wlr_output->enabled) {
			out->ss_freeze_pending = true;
			wlr_output_schedule_frame(out->wlr_output);
		}
	}
	if (!server->ss_freeze_timer) {
		server->ss_freeze_timer = wl_event_loop_add_timer(
			wl_display_get_event_loop(server->wl_display),
			ss_freeze_timeout_cb, server
		);
	}
	if (server->ss_freeze_timer) {
		wl_event_source_timer_update(server->ss_freeze_timer, 120);
	}
}

static int ss_cursor_restore_cb(void *data) {
	struct wm_server *server = data;
	server->ss_cursor_hidden = false;
	if (server->warmth_tree && server->cfg.color_temp > 0 && server->cfg.color_temp < 6500) {
		wlr_scene_node_set_enabled(&server->warmth_tree->node, true);
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
	restore_cursor_after_screenshot(server);
	return 0;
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
	uint8_t *crop_px = NULL;
	int crop_w = 0, crop_h = 0;
	struct wm_output *ss_wm_out = NULL;
	struct wm_output *it_out;
	wl_list_for_each(it_out, &server->outputs, link) {
		if (it_out->wlr_output == ss_out) { ss_wm_out = it_out; break; }
	}
	if (ss_wm_out && ss_wm_out->ss_freeze_raw && ss_wm_out->ss_freeze_w > 0 && ss_wm_out->ss_freeze_h > 0 && ob.width > 0 && ob.height > 0) {
		double scx = (double)ss_wm_out->ss_freeze_w / (double)ob.width;
		double scy = (double)ss_wm_out->ss_freeze_h / (double)ob.height;
		int px_x = (int)llround((double)(sx - ob.x) * scx);
		int px_y = (int)llround((double)(sy - ob.y) * scy);
		int px_w = (int)llround((double)sw * scx);
		int px_h = (int)llround((double)sh * scy);
		if (px_x < 0) { px_w += px_x; px_x = 0; }
		if (px_y < 0) { px_h += px_y; px_y = 0; }
		if (px_x + px_w > ss_wm_out->ss_freeze_w) px_w = ss_wm_out->ss_freeze_w - px_x;
		if (px_y + px_h > ss_wm_out->ss_freeze_h) px_h = ss_wm_out->ss_freeze_h - px_y;
		if (px_w > 0 && px_h > 0) {
			crop_px = malloc((size_t)px_w * (size_t)px_h * 4);
			if (crop_px) {
				for (int r = 0; r < px_h; r++) {
					memcpy(
						crop_px + (size_t)r * (size_t)px_w * 4,
						ss_wm_out->ss_freeze_raw + ((size_t)(px_y + r) * (size_t)ss_wm_out->ss_freeze_w + (size_t)px_x) * 4,
						(size_t)px_w * 4
					);
				}
				crop_w = px_w;
				crop_h = px_h;
			}
		}
	}

	hide_screenshot_ui_ex(server, false);
	server->ss_cursor_hidden = true;
	if (!crop_px && server->warmth_tree) wlr_scene_node_set_enabled(&server->warmth_tree->node, false);
	wlr_cursor_unset_image(server->cursor);
	if (!server->ss_cursor_timer) {
		server->ss_cursor_timer = wl_event_loop_add_timer(
			wl_display_get_event_loop(server->wl_display),
			ss_cursor_restore_cb, server
		);
	}
	if (server->ss_cursor_timer) {
		wl_event_source_timer_update(server->ss_cursor_timer, 200);
	}
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) wlr_output_schedule_frame(out->wlr_output);

	struct wm_task *t = calloc(1, sizeof(*t));
	if (!t) {
		free(crop_px);
		return;
	}
	t->type = TASK_SCREENSHOT_AREA;
	t->arg_bool = copy_to_clipboard;
	t->payload = (char *)crop_px;
	t->arg_int = crop_w;
	t->arg_h = crop_h;
	snprintf(t->cmd, sizeof(t->cmd), "%d,%d %dx%d", sx, sy, sw, sh);
	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = t;
	else server->task_head = t;
	server->task_tail = t;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

static struct wm_output *current_cursor_output(struct wm_server *server);

static void take_fullscreen_screenshot(struct wm_server *server) {
	struct wm_output *co = current_cursor_output(server);
	struct wlr_box ob = {0};
	if (co) wlr_output_layout_get_box(server->output_layout, co->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;
	server->ss_cursor_hidden = true;
	if (server->warmth_tree) wlr_scene_node_set_enabled(&server->warmth_tree->node, false);
	wlr_cursor_unset_image(server->cursor);
	if (!server->ss_cursor_timer) {
		server->ss_cursor_timer = wl_event_loop_add_timer(
			wl_display_get_event_loop(server->wl_display),
			ss_cursor_restore_cb, server
		);
	}
	if (server->ss_cursor_timer) {
		wl_event_source_timer_update(server->ss_cursor_timer, 250);
	}
	if (co && co->wlr_output) wlr_output_schedule_frame(co->wlr_output);
	struct wm_task *t = calloc(1, sizeof(*t));
	if (!t) return;
	t->type = TASK_SCREENSHOT_FULL;
	snprintf(t->cmd, sizeof(t->cmd), "%d,%d %dx%d", ob.x, ob.y, ob.width, ob.height);
	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = t;
	else server->task_head = t;
	server->task_tail = t;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

struct cp_clip_source {
	struct wlr_data_source base;
	char text[32];
};

static void cp_clip_source_send(struct wlr_data_source *wlr_src, const char *mime_type, int32_t fd) {
	struct cp_clip_source *src = wl_container_of(wlr_src, src, base);
	if (mime_type && src->text[0]) {
		ssize_t w = write(fd, src->text, strlen(src->text));
		(void)w;
	}
	close(fd);
}

static void cp_clip_source_destroy(struct wlr_data_source *wlr_src) {
	struct cp_clip_source *src = wl_container_of(wlr_src, src, base);
	free(src);
}

static const struct wlr_data_source_impl cp_clip_source_impl = {
	.send = cp_clip_source_send,
	.destroy = cp_clip_source_destroy,
};

static void cp_set_clipboard_text(struct wm_server *server, const char *text) {
	if (!server || !server->seat || !server->wl_display || !text || !text[0]) return;
	struct cp_clip_source *csrc = calloc(1, sizeof(*csrc));
	if (!csrc) return;
	wlr_data_source_init(&csrc->base, &cp_clip_source_impl);
	snprintf(csrc->text, sizeof(csrc->text), "%s", text);
	const char *mimes[2] = {"text/plain;charset=utf-8", "text/plain"};
	for (int m = 0; m < 2; m++) {
		char **slot = wl_array_add(&csrc->base.mime_types, sizeof(char *));
		if (slot) *slot = strdup(mimes[m]);
	}
	wlr_seat_set_selection(server->seat, &csrc->base, wl_display_next_serial(server->wl_display));
}

static void cp_finish_capture(struct wm_server *server, int cr, int cg, int cb, bool ok) {
	if (!server) return;
	if (server->cp_timer) wl_event_source_timer_update(server->cp_timer, 0);
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		out->cp_pick_pending = false;
	}
	server->cp_capturing = false;
	server->ss_cursor_hidden = false;
	restore_cursor_after_screenshot(server);
	if (ok) {
		char hex[16];
		char body[128];
		snprintf(hex, sizeof(hex), "#%02x%02x%02x", cr, cg, cb);
		snprintf(body, sizeof(body), "#%02x%02x%02x  rgb(%d,%d,%d)", cr, cg, cb, cr, cg, cb);
		cp_set_clipboard_text(server, hex);
		push_wm_notification(server, "Color Picked", body);
	} else {
		push_wm_notification(server, "Color Picker", "Failed to read pixel");
	}
}

static int cp_timeout_cb(void *data) {
	struct wm_server *server = data;
	if (server && server->cp_capturing) {
		cp_finish_capture(server, 0, 0, 0, false);
	}
	return 0;
}

static void start_color_picker_mode(struct wm_server *server) {
	if (server->cp_capturing) return;
	if (server->color_picker_mode) {
		server->color_picker_mode = false;
		restore_cursor_after_screenshot(server);
		return;
	}
	if (server->screenshot_mode) hide_screenshot_ui(server);
	server->color_picker_mode = true;
	wlr_seat_pointer_clear_focus(server->seat);
	wlr_cursor_set_surface(server->cursor, NULL, 0, 0);
	wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "crosshair");
}

static void hide_launcher(struct wm_server *server) {
	if (server->ln_repeat_timer) wl_event_source_timer_update(server->ln_repeat_timer, 0);
	server->ln_repeat_kb = NULL;
	if (!server->launcher_active && !server->ln_closing) return;
	server->launcher_active = false;
	if (server->launcher_tree != NULL && !server->ln_closing) {
		server->ln_closing = true;
		server->ln_target_y = server->ln_anim_y - 14.0;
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
	for (int si = 0; si < LAUNCHER_MAX_VISIBLE; si++) {
		server->launcher_icon_nodes[si] = NULL;
		server->launcher_icon_app_idx[si] = -1;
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

	if (!launcher_is_emoji_mode(server)) for (int i = 0; i < count; i++) {
		int ry = 56 + i * 38;
		struct wm_app_entry *app = &server->apps[matches[i]];
		if (!app->icon_buf && !app->icon_searched && !app->icon_loading && app->icon[0]) {
			app->icon_loading = true;
			struct wm_task *itask = calloc(1, sizeof(*itask));
			if (itask) {
				itask->type = TASK_LOAD_APP_ICON;
				itask->arg_int = matches[i];
				snprintf(itask->cmd, sizeof(itask->cmd), "%s", app->icon);
				pthread_mutex_lock(&server->queue_mutex);
				if (server->task_tail) server->task_tail->next = itask;
				else server->task_head = itask;
				server->task_tail = itask;
				pthread_cond_signal(&server->queue_cond);
				pthread_mutex_unlock(&server->queue_mutex);
			} else {
				app->icon_loading = false;
			}
		}
		if (app->icon_buf) {
			struct wlr_scene_buffer *sb = wlr_scene_buffer_create(server->launcher_tree, app->icon_buf);
			wlr_scene_buffer_set_dest_size(sb, 26, 26);
			wlr_scene_node_set_position(&sb->node, 18, ry + 4);
			server->launcher_icon_nodes[i] = sb;
			server->launcher_icon_app_idx[i] = matches[i];
		} else {
			struct wlr_buffer *pbuf = create_placeholder_app_icon_buffer(26);
			if (pbuf) {
				struct wlr_scene_buffer *sb = wlr_scene_buffer_create(server->launcher_tree, pbuf);
				wlr_scene_buffer_set_dest_size(sb, 26, 26);
				wlr_scene_node_set_position(&sb->node, 18, ry + 4);
				wlr_buffer_drop(pbuf);
				server->launcher_icon_nodes[i] = sb;
				server->launcher_icon_app_idx[i] = matches[i];
			} else {
				struct wlr_scene_rect *fb = wlr_scene_rect_create(server->launcher_tree, 26, 26, COL_SW_FALLBACK);
				wlr_scene_node_set_position(&fb->node, 18, ry + 4);
			}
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

static void rescan_desktop_apps_if_needed(struct wm_server *server) {
	const char *home = getenv("HOME");
	char user_apps[512] = "";
	if (home && home[0]) snprintf(user_apps, sizeof(user_apps), "%s/.local/share/applications", home);
	const char *dirs[] = {"/usr/share/applications", user_apps, "/usr/local/share/applications"};
	bool changed = !server->apps_loaded;
	if (!changed) {
		for (size_t d = 0; d < 3; d++) {
			if (!dirs[d][0]) continue;
			struct stat dst;
			time_t mt = (stat(dirs[d], &dst) == 0) ? dst.st_mtime : 0;
			if (mt != server->apps_dir_mtime[d]) {
				changed = true;
				break;
			}
		}
	}
	if (changed) {
		__atomic_store_n(&server->apps_scanned, false, __ATOMIC_RELEASE);
		server->apps_loaded = false;
	}
	scan_desktop_apps(server);
}

static void toggle_launcher(struct wm_server *server) {
	if (server->launcher_active) {
		hide_launcher(server);
		return;
	}
	rescan_desktop_apps_if_needed(server);
	server->launcher_query[0] = '\0';
	server->launcher_cursor_pos = 0;
	server->launcher_sel = 0;
	server->launcher_scroll = 0;
	update_launcher_ui(server);
}

static void hide_switcher(struct wm_server *server) {
	if (!server->switcher_active && !server->sw_closing) return;
	server->switcher_active = false;
	update_pointer_constraint(server);
	if (server->switcher_tree != NULL && !server->sw_closing) {
		server->sw_closing = true;
		server->sw_target_y = server->sw_anim_y - 14.0;
		server->sw_vel_y = 0.0;
		server->sw_animating = true;
		server->sw_vel_alpha = 0.0;
		server->sw_animating_alpha = true;
		start_anim_loop(server);
	}
}

static void raise_overlays(struct wm_server *server) {
	if (server->resize_outline && server->resize_outline->node.enabled) wlr_scene_node_raise_to_top(&server->resize_outline->node);
	if (server->launcher_tree) wlr_scene_node_raise_to_top(&server->launcher_tree->node);
	if (server->switcher_tree) wlr_scene_node_raise_to_top(&server->switcher_tree->node);
	if (server->tray_menu_tree) wlr_scene_node_raise_to_top(&server->tray_menu_tree->node);
	if (server->cc_tree) wlr_scene_node_raise_to_top(&server->cc_tree->node);
	if (server->wifi_pw_tree) wlr_scene_node_raise_to_top(&server->wifi_pw_tree->node);
	if (server->pm_tree) wlr_scene_node_raise_to_top(&server->pm_tree->node);
	if (server->vol_tree) wlr_scene_node_raise_to_top(&server->vol_tree->node);
	if (server->cal_tree) wlr_scene_node_raise_to_top(&server->cal_tree->node);
	if (server->sys_tree) wlr_scene_node_raise_to_top(&server->sys_tree->node);
	if (server->min_tree) wlr_scene_node_raise_to_top(&server->min_tree->node);
	if (server->pk_tree) wlr_scene_node_raise_to_top(&server->pk_tree->node);
	if (server->notif_tree) wlr_scene_node_raise_to_top(&server->notif_tree->node);
	if (server->ss_tree) wlr_scene_node_raise_to_top(&server->ss_tree->node);
	if (server->drag_icon_tree && server->seat && server->seat->drag) wlr_scene_node_raise_to_top(&server->drag_icon_tree->node);
	if (server->show_desktop_star_tree) wlr_scene_node_raise_to_top(&server->show_desktop_star_tree->node);
	if (server->lock_tree) wlr_scene_node_raise_to_top(&server->lock_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) wlr_scene_node_raise_to_top(&server->warmth_tree->node);
}

static void set_toplevel_deco_active(struct wm_toplevel *toplevel, bool active);
static void layout_overview(struct wm_server *server);
static void switch_workspace(struct wm_server *server, struct wm_output *out, int new_ws);

static void show_switcher(struct wm_server *server) {
	if (server->switcher_tree != NULL) {
		wlr_scene_node_destroy(&server->switcher_tree->node);
		server->switcher_tree = NULL;
	}

	int count = 0;
	struct wm_toplevel *ct;
	wl_list_for_each(ct, &server->toplevels, link) {
		if (!ct->closing) count++;
	}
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
	server->sw_bdr_rect = NULL;
	server->sw_bg_rect = NULL;
	server->sw_hl_rect = NULL;
	server->sw_min_dot_count = 0;
	memset(server->sw_min_dots, 0, sizeof(server->sw_min_dots));
	struct wlr_buffer *sw_box_buf = render_rounded_box_buf(box_w, box_h, server->cfg.corner_radius, 2, sw_bg_c, sw_bdr_c);
	if (sw_box_buf) {
		wlr_scene_buffer_create(server->switcher_tree, sw_box_buf);
		wlr_buffer_drop(sw_box_buf);
	} else {
		server->sw_bdr_rect = wlr_scene_rect_create(server->switcher_tree, box_w, box_h, sw_bdr_c);
		server->sw_bg_rect = wlr_scene_rect_create(server->switcher_tree, box_w - 2, box_h - 2, sw_bg_c);
		wlr_scene_node_set_position(&server->sw_bg_rect->node, 1, 1);
	}

	struct wm_toplevel *items[MAX_SWITCHER_ITEMS];
	int nitems = 0;
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->closing) continue;
		if (nitems >= count) break;
		items[nitems++] = t;
	}
	for (int idx = 0; idx < nitems; idx++) {
		t = items[idx];
		int sx = pad + idx * (slot + gap);
		int sy = pad;

		bool is_sel = (idx == server->switcher_index);
		set_toplevel_deco_active(t, is_sel);
		if (is_sel) {
			float sw_hl_a = first_sw ? 0.0f : 0.35f;
			float sw_hl_c[4] = {
				server->cfg.accent_color[0] * sw_hl_a,
				server->cfg.accent_color[1] * sw_hl_a,
				server->cfg.accent_color[2] * sw_hl_a,
				sw_hl_a
			};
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
			t->icon_searched = false;
		}
		if (!t->icon_buf && !t->icon_searched && app_id && app_id[0]) {
			t->icon_buf = load_app_icon_buffer(app_id);
			t->icon_searched = true;
		}

		if (t->icon_buf) {
			struct wlr_scene_buffer *sb =
				wlr_scene_buffer_create(server->switcher_tree, t->icon_buf);
			wlr_scene_buffer_set_dest_size(sb, ICON_SIZE, ICON_SIZE);
			wlr_scene_node_set_position(&sb->node, sx + 4, sy + 4);
		} else {
			struct wlr_buffer *pbuf = create_placeholder_app_icon_buffer(ICON_SIZE);
			if (pbuf) {
				struct wlr_scene_buffer *sb = wlr_scene_buffer_create(server->switcher_tree, pbuf);
				wlr_scene_buffer_set_dest_size(sb, ICON_SIZE, ICON_SIZE);
				wlr_scene_node_set_position(&sb->node, sx + 4, sy + 4);
				wlr_buffer_drop(pbuf);
			} else {
				struct wlr_scene_rect *fb = wlr_scene_rect_create(
					server->switcher_tree,
					ICON_SIZE,
					ICON_SIZE,
					COL_SW_FALLBACK
				);
				wlr_scene_node_set_position(&fb->node, sx + 4, sy + 4);
			}
		}

		if (t->minimized) {
			float da0 = first_sw ? 0.0f : 1.0f;
			float dc0[4] = {
				COL_SW_MIN_DOT[0] * da0,
				COL_SW_MIN_DOT[1] * da0,
				COL_SW_MIN_DOT[2] * da0,
				COL_SW_MIN_DOT[3] * da0
			};
			struct wlr_scene_rect *dot = wlr_scene_rect_create(
				server->switcher_tree,
				8,
				4,
				dc0
			);
			wlr_scene_node_set_position(&dot->node, sx + (slot - 8) / 2, sy + slot - 5);
			wlr_scene_node_raise_to_top(&dot->node);
			if (server->sw_min_dot_count < MAX_SWITCHER_ITEMS) {
				server->sw_min_dots[server->sw_min_dot_count++] = dot;
			}
		}
	}

	if (first_sw) {
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->switcher_tree->node, opacity_iter, &a0);
	}
	server->switcher_active = true;
	if (server->switcher_index >= 0 && server->switcher_index < nitems) {
		struct wm_toplevel *sel = items[server->switcher_index];
		if (!sel->minimized) {
			struct wm_output *tout = output_for_toplevel(sel);
			if (tout && sel->workspace != tout->active_ws) {
				int old_ws = tout->active_ws;
				int new_ws = sel->workspace;
				if (old_ws >= 0 && old_ws < MAX_WORKSPACES) tout->ws_scroll_x[old_ws] = tout->target_scroll_x;
				tout->active_ws = new_ws;
				tout->scroll_x = tout->ws_scroll_x[new_ws];
				tout->target_scroll_x = tout->ws_scroll_x[new_ws];
				struct wlr_box fb;
				wlr_output_layout_get_box(server->output_layout, tout->wlr_output, &fb);
				tout->target_ws_scroll_y = (double)new_ws * (fb.height + WS_DIVIDER_PX);
				tout->ws_scroll_animating = true;
				struct wm_toplevel *wt;
				wl_list_for_each(wt, &server->toplevels, link) {
					if (output_for_toplevel(wt) == tout && !wt->minimized && !wt->closing) {
						wt->hiding_after_anim = false;
						wt->animating_pos = false;
						wlr_scene_node_set_enabled(&wt->scene_tree->node, wt->workspace == new_ws && !server->show_desktop_active && !wt->hidden_by_show_desktop);
					}
				}
				server->desktop_ws = new_ws;
				desktop_rescan_ws(server, new_ws);
				update_output_bar(server, tout);
			}
			sel->hiding_after_anim = false;
			sel->animating_alpha = false;
			sel->anim_alpha = 1.0;
			sel->target_alpha = 1.0;
			wlr_scene_node_set_enabled(&sel->scene_tree->node, true);
			wlr_scene_node_set_enabled(&sel->content_tree->node, true);
			apply_toplevel_opacity(sel);
			wlr_scene_node_raise_to_top(&sel->scene_tree->node);
			if (server->overview_mode) layout_overview(server);
			else layout_tiling(server, sel);
		}
	}
	raise_overlays(server);
}

static void effective_deco_insets(struct wm_server *server, struct wm_toplevel *toplevel, int *bpx_out, int *tbh_out) {
	bool is_tiled = toplevel ? toplevel_is_tiled(toplevel) : false;
	if ((toplevel && (toplevel->is_fullscreen || toplevel->maximized)) ||
	    (server->overview_mode && (!server->ov_output || !toplevel || output_for_toplevel(toplevel) == server->ov_output))) {
		*bpx_out = 0;
		*tbh_out = 0;
	} else if (is_tiled) {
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

	toplevel->btn_min_bar = wlr_scene_rect_create(parent, 8, 1, COL_ICON);
	for (int i = 0; i < 4; i++) {
		toplevel->btn_max_edges[i] = wlr_scene_rect_create(parent, 1, 1, COL_ICON);
	}
	for (int i = 0; i < 10; i++) {
		toplevel->btn_close_dots[i] =
			wlr_scene_rect_create(parent, 1, 1, COL_ICON_CLOSE);
	}

	int bpx, tbh;
	effective_deco_insets(server, toplevel, &bpx, &tbh);
	wlr_scene_node_set_position(&toplevel->content_tree->node, bpx, tbh);
}

static void update_toplevel_decorations(struct wm_toplevel *toplevel) {
	struct wm_server *server = toplevel->server;
	if (server->overview_mode) {
		const float *obcol = toplevel->active ? server->cfg.accent_color : server->cfg.inactive_border_color;
		set_rect_color_premul(toplevel->border_top, obcol);
		set_rect_color_premul(toplevel->border_bottom, obcol);
		set_rect_color_premul(toplevel->border_left, obcol);
		set_rect_color_premul(toplevel->border_right, obcol);
		return;
	}
	bool tiling = toplevel_is_tiled(toplevel);

	struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
	int cw = geo.width > 0 ? geo.width : 640;
	int ch = geo.height > 0 ? geo.height : 400;
	if (tiling && !toplevel->is_fullscreen && !toplevel->maximized) {
		struct wm_output *tout = output_for_toplevel(toplevel);
		if (tout) {
			int tile_cw, tile_ch;
			get_tile_content_size(toplevel, tout, &tile_cw, &tile_ch);
			if (cw > tile_cw) cw = tile_cw;
			if (ch > tile_ch) ch = tile_ch;
		}
	}

	int bpx, tbh;
	effective_deco_insets(server, toplevel, &bpx, &tbh);
	int fw = cw + 2 * bpx;
	int fh = ch + tbh + bpx;
	toplevel->frame_w = fw;
	toplevel->frame_h = fh;

	wlr_scene_node_set_position(&toplevel->content_tree->node, bpx, tbh);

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
	wlr_scene_node_set_enabled(&toplevel->btn_min_bar->node, show_tb);
	for (int i = 0; i < 4; i++) wlr_scene_node_set_enabled(&toplevel->btn_max_edges[i]->node, show_tb);
	for (int i = 0; i < 10; i++) wlr_scene_node_set_enabled(&toplevel->btn_close_dots[i]->node, show_tb);

	if (tiling && !(toplevel == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE)) {
		struct wm_output *tout = output_for_toplevel(toplevel);
		if (tout) {
			struct wlr_box ob;
			effective_output_box(server, tout, &ob);
			clip_toplevel_to_output(toplevel, tout, &ob);
		}
	}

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
	if (!toplevel) return;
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
	if (!server->overview_mode && toplevel_is_tiled(server->grabbed_toplevel)) {
		server->grabbed_toplevel->tile_width = server->last_sent_w;
	}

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

static void send_offws_frame_done_iter(struct wlr_surface *surface, int sx, int sy, void *data);

static int post_resize_timer_cb(void *data) {
	struct wm_server *server = data;
	struct wm_toplevel *t = server->post_resize_toplevel;
	server->post_resize_toplevel = NULL;
	if (!t || t->closing || !t->xdg_toplevel || !t->xdg_toplevel->base) return 0;
	wlr_xdg_surface_schedule_configure(t->xdg_toplevel->base);
	if (t->xdg_toplevel->base->surface) {
		struct timespec ts;
		clock_gettime(CLOCK_MONOTONIC, &ts);
		wlr_surface_for_each_surface(t->xdg_toplevel->base->surface, send_offws_frame_done_iter, &ts);
	}
	wl_display_flush_clients(server->wl_display);
	if (server->overview_mode) {
		double sc = (t->ov_win_scale > 0.05) ? t->ov_win_scale : 0.44;
		apply_overview_scale(t, sc);
		layout_overview(server);
	} else if (toplevel_is_tiled(t)) {
		layout_tiling(server, t);
	}
	struct wm_output *out = output_for_toplevel(t);
	if (out && out->wlr_output) wlr_output_schedule_frame(out->wlr_output);
	return 0;
}

static int64_t monotonic_ms(void);
static struct wm_toplevel *desktop_toplevel_at(
	struct wm_server *server,
	double lx,
	double ly,
	struct wlr_surface **surface,
	double *sx,
	double *sy
);
static void sync_pointer_to_focused(struct wm_server *server, struct wm_toplevel *focused);

static void focus_toplevel_ex(struct wm_toplevel *toplevel, bool scroll_tiling) {
	if (toplevel == NULL) return;
	struct wm_server *server = toplevel->server;
	if (toplevel->minimized) {
		toplevel->minimized = false;
		toplevel->hiding_after_anim = false;
		toplevel->anim_alpha = 1.0;
		toplevel->target_alpha = 1.0;
		toplevel->vel_alpha = 0.0;
		toplevel->animating_alpha = false;
		apply_toplevel_opacity(toplevel);
		if (toplevel_is_tiled(toplevel) && !server->overview_mode) {
			layout_tiling(server, scroll_tiling ? toplevel : NULL);
		} else {
			wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
		}
		tray_redraw_bars(server);
	}

	if (!toplevel->closing && !toplevel->minimized && toplevel->scene_tree) {
		toplevel->hiding_after_anim = false;
		toplevel->animating_alpha = false;
		toplevel->anim_alpha = 1.0;
		toplevel->target_alpha = 1.0;
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
		if (toplevel->content_tree) wlr_scene_node_set_enabled(&toplevel->content_tree->node, true);
		apply_toplevel_opacity(toplevel);
	}

	struct wlr_seat *seat = server->seat;
	struct wlr_surface *prev_surface = seat->keyboard_state.focused_surface;
	struct wlr_surface *surface = toplevel->xdg_toplevel->base->surface;

	if (prev_surface == surface) {
		if (!toplevel->active) set_toplevel_deco_active(toplevel, true);
		struct wm_toplevel *ot;
		wl_list_for_each(ot, &server->toplevels, link) {
			if (ot != toplevel) {
				if (ot->active) {
					if (ot->xdg_toplevel) wlr_xdg_toplevel_set_activated(ot->xdg_toplevel, false);
					set_toplevel_deco_active(ot, false);
				}
			}
		}
		wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
		if (server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE && server->grabbed_toplevel->scene_tree) {
			wlr_scene_node_raise_to_top(&server->grabbed_toplevel->scene_tree->node);
			raise_overlays(server);
		}
		if (scroll_tiling && toplevel_is_tiled(toplevel)) layout_tiling(server, toplevel);
		sync_pointer_to_focused(server, toplevel);
		update_pointer_constraint(server);
		return;
	}
	if (prev_surface != NULL) {
		struct wlr_xdg_toplevel *prev_toplevel =
			wlr_xdg_toplevel_try_from_wlr_surface(prev_surface);
		if (prev_toplevel != NULL) {
			struct wm_toplevel *prev_wm = NULL;
			struct wm_toplevel *it;
			wl_list_for_each(it, &server->toplevels, link) {
				if (it->xdg_toplevel == prev_toplevel) { prev_wm = it; break; }
			}
			if (!prev_wm || !prev_wm->closing) {
				wlr_xdg_toplevel_set_activated(prev_toplevel, false);
			}
		}
	}
	struct wm_toplevel *ot;
	wl_list_for_each(ot, &server->toplevels, link) {
		if (ot != toplevel && ot->center_locked && output_for_toplevel(ot) == output_for_toplevel(toplevel) && ot->workspace == toplevel->workspace) {
			ot->center_locked = false;
		}
		if (ot != toplevel && ot->active) {
			if (!ot->closing && ot->xdg_toplevel) wlr_xdg_toplevel_set_activated(ot->xdg_toplevel, false);
			set_toplevel_deco_active(ot, false);
			struct wm_output *oout = output_for_toplevel(ot);
			if (oout && oout->wlr_output) wlr_output_schedule_frame(oout->wlr_output);
		}
	}

	wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
	if (server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE && server->grabbed_toplevel->scene_tree) {
		wlr_scene_node_raise_to_top(&server->grabbed_toplevel->scene_tree->node);
	}
	raise_overlays(server);
	if (server->show_desktop_active) {
		server->show_desktop_active = false;
		hide_show_desktop_star(server);
		struct wm_toplevel *ht;
		wl_list_for_each(ht, &server->toplevels, link) {
			if (ht->hidden_by_show_desktop) {
				ht->hidden_by_show_desktop = false;
				ht->hiding_after_anim = false;
				ht->anim_alpha = 1.0;
				ht->target_alpha = 1.0;
				ht->vel_alpha = 0.0;
				ht->animating_alpha = false;
				if (!ht->minimized && !ht->closing && ht->scene_tree) {
					apply_toplevel_opacity(ht);
					struct wm_output *hout = output_for_toplevel(ht);
					bool hvis = server->overview_mode || (hout && ht->workspace == hout->active_ws);
					wlr_scene_node_set_enabled(&ht->scene_tree->node, hvis);
				}
			}
		}
	}

	wl_list_remove(&toplevel->link);
	wl_list_insert(&server->toplevels, &toplevel->link);
	wlr_xdg_toplevel_set_activated(toplevel->xdg_toplevel, true);
	set_toplevel_deco_active(toplevel, true);

	if (scroll_tiling && toplevel_is_tiled(toplevel)) layout_tiling(server, toplevel);

	struct wm_output *fout = output_for_toplevel(toplevel);
	if (fout && (toplevel->is_fullscreen || output_has_fullscreen(server, fout))) {
		sync_fullscreen_bar_nodes(server);
		wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
		raise_overlays(server);
	}
	if (fout && fout->wlr_output) wlr_output_schedule_frame(fout->wlr_output);

	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	if (keyboard != NULL) {
		struct wm_keyboard *wk = NULL, *wk_it;
		wl_list_for_each(wk_it, &server->keyboards, link) {
			if (wk_it->wlr_keyboard == keyboard) {
				wk = wk_it;
				break;
			}
		}
		if (wk) {
			uint32_t filtered[64];
			size_t nfiltered = 0;
			for (size_t ki = 0; ki < keyboard->num_keycodes && nfiltered < 64; ki++) {
				uint32_t kc = keyboard->keycodes[ki];
				if (wk->has_pending_swallow && wk->pending_swallow_key == kc) continue;
				bool sw = false;
				for (int si = 0; si < wk->swallowed_count; si++) {
					if (wk->swallowed_keys[si] == kc) { sw = true; break; }
				}
				if (!sw) filtered[nfiltered++] = kc;
			}
			wlr_seat_keyboard_notify_enter(seat, surface, filtered, nfiltered, &keyboard->modifiers);
		} else {
			wlr_seat_keyboard_notify_enter(
				seat,
				surface,
				keyboard->keycodes,
				keyboard->num_keycodes,
				&keyboard->modifiers
			);
		}
	}
	sync_pointer_to_focused(server, toplevel);
	update_pointer_constraint(server);
}

static void focus_toplevel(struct wm_toplevel *toplevel) {
	focus_toplevel_ex(toplevel, true);
}

static void sync_pointer_to_focused(struct wm_server *server, struct wm_toplevel *focused) {
	if (!server || !server->seat || !server->cursor) return;
	if (server->overview_mode || server->switcher_active || server->lock_active ||
	    server->cursor_mode != CURSOR_PASSTHROUGH || server->desktop_dragging || server->desktop_rubber_banding ||
	    server->seat->drag != NULL) {
		return;
	}
	double hsx = 0.0, hsy = 0.0;
	struct wlr_surface *hit_surf = NULL;
	struct wm_toplevel *hit_tl = desktop_toplevel_at(
		server, server->cursor->x, server->cursor->y, &hit_surf, &hsx, &hsy);
	if (focused && hit_tl == focused && hit_surf) {
		if (server->seat->pointer_state.focused_surface != hit_surf) {
			server->client_cursor_hidden = false;
			wlr_seat_pointer_notify_enter(server->seat, hit_surf, hsx, hsy);
			wlr_seat_pointer_notify_motion(server->seat, (uint32_t)monotonic_ms(), hsx, hsy);
			wlr_seat_pointer_notify_frame(server->seat);
			wl_display_flush_clients(server->wl_display);
		}
	} else if (server->seat->pointer_state.focused_surface != NULL) {
		server->client_cursor_hidden = false;
		wlr_seat_pointer_notify_clear_focus(server->seat);
		if (server->cursor_mode == CURSOR_PASSTHROUGH && !server->color_picker_mode && !server->screenshot_mode) {
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		}
		wlr_seat_pointer_notify_frame(server->seat);
		wl_display_flush_clients(server->wl_display);
	}
	server->last_hover_toplevel = hit_tl;
}

static void clear_window_focus(struct wm_server *server) {
	if (!server) return;
	struct wm_toplevel *at;
	wl_list_for_each(at, &server->toplevels, link) {
		if (at->active) {
			if (at->xdg_toplevel) wlr_xdg_toplevel_set_activated(at->xdg_toplevel, false);
			set_toplevel_deco_active(at, false);
		}
	}
	server->client_cursor_hidden = false;
	wlr_seat_keyboard_notify_clear_focus(server->seat);
	wlr_seat_pointer_notify_clear_focus(server->seat);
	update_pointer_constraint(server);
	if (server->cursor_mode == CURSOR_PASSTHROUGH && !server->color_picker_mode && !server->screenshot_mode && !server->seat->drag) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
	}
	wlr_seat_pointer_notify_frame(server->seat);
	wl_display_flush_clients(server->wl_display);
}

static struct wm_toplevel *find_prev_in_strip(struct wm_toplevel *t);

static struct wm_toplevel *find_last_focused_on_active_ws(
	struct wm_server *server,
	struct wm_output *out,
	struct wm_toplevel *exclude
) {
	if (!server) return NULL;
	if (!out) out = current_cursor_output(server);
	if (!out) return NULL;
	int active_ws = out->active_ws;
	struct wm_toplevel *cand;
	wl_list_for_each(cand, &server->toplevels, link) {
		if (cand == exclude) continue;
		if (!cand->minimized && !cand->closing && !cand->hidden_by_show_desktop &&
		    output_for_toplevel(cand) == out && cand->workspace == active_ws) {
			return cand;
		}
	}
	return NULL;
}

static void minimize_toplevel(struct wm_toplevel *toplevel) {
	if (toplevel == NULL || toplevel->minimized) return;
	struct wm_server *server = toplevel->server;
	struct wm_output *out = output_for_toplevel(toplevel);
	if (!out) out = current_cursor_output(server);
	bool was_focused = (server->seat->keyboard_state.focused_surface ==
	    toplevel->xdg_toplevel->base->surface);
	struct wm_toplevel *next = find_last_focused_on_active_ws(server, out, toplevel);
	toplevel->minimized = true;
	toplevel->hiding_after_anim = true;
	toplevel->animating_pos = false;
	toplevel->animating_alpha = false;
	toplevel->anim_alpha = 1.0;
	if (toplevel->scene_tree) wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
	set_toplevel_deco_active(toplevel, false);

	if (was_focused) {
		struct wm_toplevel *at;
		wl_list_for_each(at, &server->toplevels, link) {
			if (at->active) {
				if (at->xdg_toplevel) wlr_xdg_toplevel_set_activated(at->xdg_toplevel, false);
				set_toplevel_deco_active(at, false);
			}
		}
		if (next) {
			wlr_seat_keyboard_notify_clear_focus(server->seat);
			focus_toplevel(next);
		} else {
			clear_window_focus(server);
		}
	}

	layout_tiling(server, was_focused ? next : focused_wm_toplevel(server));
	tray_redraw_bars(server);
}

static void toggle_maximize_toplevel(struct wm_toplevel *toplevel) {
	if (!toplevel || !toplevel->xdg_toplevel || !toplevel->xdg_toplevel->base || !toplevel->xdg_toplevel->base->initialized) return;
	struct wm_server *server = toplevel->server;
	struct wm_output *wm_out = output_for_toplevel(toplevel);
	if (!wm_out) return;
	struct wlr_box out_box = {0};
	wlr_output_layout_get_box(server->output_layout, wm_out->wlr_output, &out_box);
	if (out_box.width <= 0 || out_box.height <= 0) return;

	if (!toplevel->is_fullscreen && !toplevel->maximized) {
		struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
		toplevel->saved_geo.x = toplevel->scene_tree->node.x;
		toplevel->saved_geo.y = toplevel->scene_tree->node.y;
		toplevel->saved_geo.width = toplevel_is_tiled(toplevel) ? toplevel->tile_width : (geo.width > 0 ? geo.width : 640);
		toplevel->saved_geo.height = geo.height > 0 ? geo.height : 400;

		toplevel->is_fullscreen = true;
		toplevel->maximized = true;
		clip_fullscreen_toplevel_to_output(toplevel, wm_out);
		wlr_scene_node_set_enabled(&toplevel->content_tree->node, true);
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
		wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
		raise_overlays(server);
		toplevel->anim_x = toplevel->scene_tree->node.x;
		toplevel->anim_y = toplevel->scene_tree->node.y;
		toplevel->target_x = out_box.x;
		toplevel->target_y = out_box.y;
		toplevel->pos_anim_spec = server->cfg.anims.window_movement;
		toplevel->animating_pos = true;
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, out_box.width, out_box.height);
		update_toplevel_decorations(toplevel);
		apply_toplevel_opacity(toplevel);
		layout_tiling(server, NULL);
		start_anim_loop(server);
		sync_fullscreen_bar_nodes(server);
		wl_display_flush_clients(server->wl_display);
	} else {
		toplevel->is_fullscreen = false;
		toplevel->last_cfg_w = 0;
		toplevel->last_cfg_h = 0;
		toplevel->maximized = false;
		wlr_xdg_toplevel_set_fullscreen(toplevel->xdg_toplevel, false);
		wlr_xdg_toplevel_set_maximized(toplevel->xdg_toplevel, false);
		toplevel->anim_x = toplevel->scene_tree->node.x;
		toplevel->anim_y = toplevel->scene_tree->node.y;
		if (wm_out->tiling_mode && !toplevel->force_floating) {
			toplevel->tile_width = toplevel->saved_geo.width;
			update_toplevel_decorations(toplevel);
			apply_toplevel_opacity(toplevel);
			layout_tiling(server, toplevel);
		} else {
			toplevel->target_x = toplevel->saved_geo.x;
			toplevel->target_y = toplevel->saved_geo.y;
			toplevel->pos_anim_spec = server->cfg.anims.window_movement;
			toplevel->animating_pos = true;
			wlr_xdg_toplevel_set_size(
				toplevel->xdg_toplevel,
				toplevel->saved_geo.width > 0 ? toplevel->saved_geo.width : 640,
				toplevel->saved_geo.height > 0 ? toplevel->saved_geo.height : 400
			);
			update_toplevel_decorations(toplevel);
			apply_toplevel_opacity(toplevel);
		}
		start_anim_loop(server);
		sync_fullscreen_bar_nodes(server);
		wl_display_flush_clients(server->wl_display);
	}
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
			toplevel_is_tiled(t) ? "tiling" : "floating",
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
		if (r->app_id[0] && !wm_wildcard_match(r->app_id, aid)) continue;
		if (r->title[0] && !wm_wildcard_match(r->title, ttl)) continue;
		if (r->has_floating) {
			t->force_floating = r->floating;
			t->rule_set_floating = true;
		}
		if (r->monitor[0]) {
			struct wm_output *mo;
			wl_list_for_each(mo, &server->outputs, link) {
				if (mo->wlr_output && mo->wlr_output->name &&
				    (strchr(r->monitor, '*') || strchr(r->monitor, '?')
				     ? wm_wildcard_match(r->monitor, mo->wlr_output->name)
				     : strcasecmp(mo->wlr_output->name, r->monitor) == 0)) {
					bool changed_out = (t->output != mo);
					t->output = mo;
					if (changed_out && r->workspace < 0) t->workspace = mo->active_ws;
					break;
				}
			}
		}
		if (r->workspace >= 0 && r->workspace < MAX_WORKSPACES) t->workspace = r->workspace;
		if (r->proportion > 0.05f && r->proportion <= 1.0f) {
			struct wm_output *ro = output_for_toplevel(t);
			if (ro) {
				struct wlr_box rob = {0};
				effective_output_box(server, ro, &rob);
				if (rob.width > 0) {
					int pw = (int)llround((rob.width - 2 * TILING_GAP) * r->proportion) - 2 * TILING_ACTIVE_BORDER_PX;
					if (pw < 120) pw = 120;
					t->tile_width = pw;
				}
			}
		}
		if (r->width > 0 || r->height > 0) {
			if (r->width > 0) t->tile_width = r->width;
			if (!toplevel_is_tiled(t)) {
				struct wlr_box g = t->xdg_toplevel->base->geometry;
				int nw = r->width > 0 ? r->width : g.width;
				int nh = r->height > 0 ? r->height : g.height;
				wlr_xdg_toplevel_set_size(t->xdg_toplevel, nw, nh);
			}
		}
		if (r->fullscreen) t->pending_fullscreen = true;
	}
}

static struct wm_toplevel *find_prev_in_strip(struct wm_toplevel *t) {
	if (!t) return NULL;
	struct wm_server *server = t->server;
	struct wm_output *out = output_for_toplevel(t);
	int ws = t->workspace;
	struct wl_list *node = t->tile_link.prev;
	while (node != &server->tile_order) {
		struct wm_toplevel *cand = wl_container_of(node, cand, tile_link);
		if (!cand->minimized && !cand->closing && output_for_toplevel(cand) == out && cand->workspace == ws) {
			return cand;
		}
		node = node->prev;
	}
	node = t->tile_link.next;
	while (node != &server->tile_order) {
		struct wm_toplevel *cand = wl_container_of(node, cand, tile_link);
		if (!cand->minimized && !cand->closing && output_for_toplevel(cand) == out && cand->workspace == ws) {
			return cand;
		}
		node = node->next;
	}
	struct wm_toplevel *cand;
	wl_list_for_each(cand, &server->toplevels, link) {
		if (cand != t && !cand->minimized && !cand->closing && output_for_toplevel(cand) == out && cand->workspace == ws) {
			return cand;
		}
	}
	return NULL;
}

static void close_toplevel_animated(struct wm_toplevel *t) {
	if (!t || t->closing) return;
	struct wm_server *server = t->server;
	struct wm_toplevel *prev_t = find_prev_in_strip(t);
	t->closing = true;
	t->hiding_after_anim = true;
	if (t->anim_alpha <= 0.01) t->anim_alpha = 1.0;
	t->target_alpha = 0.0;
	t->vel_alpha = 0.0;
	t->animating_alpha = true;
	if (!t->is_fullscreen && !t->maximized && !server->overview_mode && t->scene_tree) {
		if (!t->animating_pos) {
			t->anim_x = t->scene_tree->node.x;
			t->anim_y = t->scene_tree->node.y;
			t->vel_x = 0.0;
			t->vel_y = 0.0;
		}
		t->target_x = t->anim_x;
		t->target_y = t->anim_y - 14.0;
		t->pos_anim_spec = (struct wm_anim_spec){
			.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 1520.0, .epsilon = 0.001
		};
		t->ws_y_anim = false;
		t->animating_pos = true;
	} else {
		t->animating_pos = false;
	}
	if (prev_t) {
		focus_toplevel(prev_t);
	} else {
		set_toplevel_deco_active(t, false);
		clear_window_focus(server);
	}
	layout_tiling(server, prev_t);
	if (server->overview_mode) layout_overview(server);
	sync_pointer_to_focused(server, prev_t ? prev_t : focused_wm_toplevel(server));
	if (!t->scene_tree || !t->scene_tree->node.enabled) {
		t->animating_alpha = false;
		t->animating_pos = false;
		t->anim_alpha = 0.0;
		if (t->xdg_toplevel) wlr_xdg_toplevel_send_close(t->xdg_toplevel);
	} else {
		start_anim_loop(server);
	}
	wl_display_flush_clients(server->wl_display);
}

static void layout_overview(struct wm_server *server);
static void reset_cursor_mode(struct wm_server *server);


static void switch_workspace_ex(struct wm_server *server, struct wm_output *out, int new_ws, struct wm_toplevel *carried);

static void switch_workspace(struct wm_server *server, struct wm_output *out, int new_ws) {
	switch_workspace_ex(server, out, new_ws, NULL);
}

static void switch_workspace_ex(struct wm_server *server, struct wm_output *out, int new_ws, struct wm_toplevel *carried) {
	if (!out || new_ws < 0 || new_ws >= MAX_WORKSPACES || new_ws == out->active_ws) return;
	int old_ws = out->active_ws;
	int ws_delta = new_ws - old_ws;
	if (old_ws >= 0 && old_ws < MAX_WORKSPACES) {
		out->ws_scroll_x[old_ws] = out->target_scroll_x;
	}
	out->active_ws = new_ws;
	if (server->desktop_menu_active) hide_desktop_menu(server);
	if (server->desktop_rename_active) hide_desktop_rename(server);
	if (server->desktop_dragging && !server->overview_mode) {
		char old_dir[512], new_dir[512];
		desktop_get_ws_dir_for(server, old_ws, old_dir, sizeof(old_dir));
		desktop_get_ws_dir_for(server, new_ws, new_dir, sizeof(new_dir));
		mkdir(new_dir, 0755);
		char moved_names[64][256];
		int moved_x[64], moved_y[64];
		int moved_ox[64], moved_oy[64];
		int moved_cnt = 0;
		for (int i = 0; i < server->desktop_item_count && moved_cnt < 64; i++) {
			if (!server->desktop_items[i].selected || server->desktop_items[i].is_trash) continue;
			struct wm_output *io = desktop_output_for_point(server,
				server->desktop_items[i].x + server->desktop_items[i].cell_w / 2.0,
				server->desktop_items[i].y + server->desktop_items[i].cell_h / 2.0);
			if (server->desktop_items[i].output != out && io != out) continue;
			char np[1024];
			snprintf(np, sizeof(np), "%s/%s", new_dir, server->desktop_items[i].name);
			if (rename(server->desktop_items[i].full_path, np) == 0) {
				moved_x[moved_cnt] = server->desktop_items[i].x;
				moved_y[moved_cnt] = server->desktop_items[i].y;
				moved_ox[moved_cnt] = server->desktop_drag_orig_x[i];
				moved_oy[moved_cnt] = server->desktop_drag_orig_y[i];
				snprintf(moved_names[moved_cnt], 256, "%s", server->desktop_items[i].name);
				moved_cnt++;
			}
		}
		desktop_save_moved_positions_ws(new_ws, (out->wlr_output && out->wlr_output->name) ? out->wlr_output->name : "", moved_names, moved_x, moved_y, moved_cnt);
		server->desktop_ws = new_ws;
		server->desktop_output = out;
		desktop_rescan_ws(server, old_ws);
		desktop_rescan_ws(server, new_ws);
		int ws_off = new_ws * out->desktop_ws_stride - (int)llround(out->ws_scroll_y);
		for (int i = 0; i < server->desktop_item_count; i++) {
			if (server->desktop_items[i].output != out || server->desktop_items[i].ws != new_ws) continue;
			for (int m = 0; m < moved_cnt; m++) {
				if (!server->desktop_items[i].is_trash && strcmp(server->desktop_items[i].name, moved_names[m]) == 0) {
					server->desktop_items[i].selected = true;
					server->desktop_items[i].x = moved_x[m];
					server->desktop_items[i].y = moved_y[m];
					server->desktop_drag_orig_x[i] = moved_ox[m];
					server->desktop_drag_orig_y[i] = moved_oy[m];
					if (server->desktop_items[i].tree) {
						wlr_scene_node_set_position(&server->desktop_items[i].tree->node,
							moved_x[m], moved_y[m] - ws_off);
						wlr_scene_node_raise_to_top(&server->desktop_items[i].tree->node);
					}
					desktop_update_item_selection(server, i);
				}
			}
		}
		desktop_rebuild_drag_previews(server);
	} else {
		server->desktop_ws = new_ws;
		server->desktop_output = out;
		desktop_rescan_ws(server, old_ws);
		desktop_rescan_ws(server, new_ws);
	}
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
		struct wlr_box full_box;
		wlr_output_layout_get_box(server->output_layout, out->wlr_output, &full_box);
		int ws_stride = full_box.height + WS_DIVIDER_PX;
		out->target_ws_scroll_y = (double)new_ws * ws_stride;
		out->ws_scroll_y = out->target_ws_scroll_y;
		out->ws_scroll_vy = 0.0;
		out->ws_scroll_animating = false;
		if (out->ws_canvas_tree) {
			wlr_scene_node_set_position(&out->ws_canvas_tree->node, full_box.x, full_box.y - (int)llround(out->ws_scroll_y));
		}
		if (out->desktop_tree) {
			wlr_scene_node_set_position(&out->desktop_tree->node, 0, -(int)llround(out->ws_scroll_y));
		}
		if (new_focus && !server->show_desktop_active) focus_toplevel(new_focus);
		else {
		struct wm_toplevel *at;
		wl_list_for_each(at, &server->toplevels, link) {
			if (at->active) {
				if (at->xdg_toplevel) wlr_xdg_toplevel_set_activated(at->xdg_toplevel, false);
				set_toplevel_deco_active(at, false);
			}
		}
		wlr_seat_keyboard_notify_clear_focus(server->seat);
	}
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
		if (output_for_toplevel(t) != out || t->minimized || t->closing || t == dragged) continue;
		if (!t->output) t->output = out;
		bool is_tiled = toplevel_is_tiled(t);
		if (t->workspace == old_ws) {
			if (!is_tiled && !t->hiding_after_anim && !t->ws_y_anim && !t->is_fullscreen && !t->maximized) {
				struct wlr_box g = t->xdg_toplevel->base->geometry;
				t->pre_tile_geo.x = t->animating_pos ? (int)llround(t->target_x) : t->scene_tree->node.x;
				t->pre_tile_geo.y = t->animating_pos ? (int)llround(t->target_y) : t->scene_tree->node.y;
				t->pre_tile_geo.width = g.width > 0 ? g.width : 640;
				t->pre_tile_geo.height = g.height > 0 ? g.height : 400;
				t->has_pre_tile_geo = true;
			}
			int base_x = (!is_tiled && t->has_pre_tile_geo && !t->is_fullscreen && !t->maximized)
				? t->pre_tile_geo.x
				: (t->animating_pos ? (int)llround(t->target_x) : t->scene_tree->node.x);
			int base_y = (!is_tiled && t->has_pre_tile_geo && !t->is_fullscreen && !t->maximized)
				? t->pre_tile_geo.y
				: (t->animating_pos ? (int)llround(t->target_y) : t->scene_tree->node.y);
			t->hiding_after_anim = true;
			t->anim_x = t->scene_tree->node.x;
			t->anim_y = t->scene_tree->node.y;
			t->vel_x = 0.0;
			t->vel_y = 0.0;
			t->target_x = base_x;
			t->target_y = base_y - ws_delta * ws_stride;
			t->pos_anim_spec = server->cfg.anims.workspace_switch;
			t->ws_y_anim = true;
			t->animating_pos = true;
		} else if (t->workspace == new_ws) {
			t->hiding_after_anim = false;
			if (server->show_desktop_active || t->hidden_by_show_desktop) {
				t->hidden_by_show_desktop = true;
				t->animating_pos = false;
				t->ws_y_anim = false;
				wlr_scene_node_set_enabled(&t->scene_tree->node, false);
				continue;
			}
			wlr_scene_node_set_enabled(&t->scene_tree->node, true);
			int rest_x = (t->is_fullscreen || t->maximized) ? full_box.x : ((!is_tiled && t->has_pre_tile_geo) ? t->pre_tile_geo.x : t->scene_tree->node.x);
			int rest_y = (t->is_fullscreen || t->maximized) ? full_box.y : (is_tiled ? (out_box.y + TILING_GAP) : (t->has_pre_tile_geo ? t->pre_tile_geo.y : t->scene_tree->node.y));
			if (t == carried && !server->overview_mode) {
				t->anim_x = t->scene_tree->node.x;
				t->anim_y = t->scene_tree->node.y;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
				t->target_x = rest_x;
				t->target_y = rest_y;
				t->pos_anim_spec = server->cfg.anims.window_movement;
				t->ws_y_anim = false;
				t->animating_pos = (fabs(t->anim_x - t->target_x) > 0.5 || fabs(t->anim_y - t->target_y) > 0.5 || is_tiled);
			} else {
				t->anim_x = rest_x;
				t->anim_y = rest_y + ws_delta * ws_stride;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
				t->target_x = rest_x;
				t->target_y = rest_y;
				t->pos_anim_spec = server->cfg.anims.workspace_switch;
				t->ws_y_anim = true;
				t->animating_pos = true;
				wlr_scene_node_set_position(&t->scene_tree->node, (int)llround(t->anim_x), (int)llround(t->anim_y));
			}
		} else if (t->scene_tree) {
			t->hiding_after_anim = false;
			t->animating_pos = false;
			t->ws_y_anim = false;
			wlr_scene_node_set_enabled(&t->scene_tree->node, false);
		}
	}
	if (new_focus && !server->show_desktop_active) focus_toplevel(new_focus);
	else clear_window_focus(server);
	if (out->tiling_mode) {
		layout_tiling(server, new_focus);
		out->scroll_x = out->target_scroll_x;
		out->scroll_vx = 0.0;
		out->scroll_animating = false;
		layout_tiling(server, new_focus);
		wl_list_for_each(t, &server->toplevels, link) {
			if (output_for_toplevel(t) == out && !t->minimized && t != dragged && t != carried && t->workspace == new_ws && !server->show_desktop_active && !t->hidden_by_show_desktop && toplevel_is_tiled(t)) {
				t->anim_x = t->target_x;
				t->anim_y = t->target_y + ws_delta * ws_stride;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
				t->pos_anim_spec = server->cfg.anims.workspace_switch;
				t->ws_y_anim = true;
				t->animating_pos = true;
				wlr_scene_node_set_position(&t->scene_tree->node, (int)llround(t->anim_x), (int)llround(t->anim_y));
			}
		}
		if (carried && !server->overview_mode && !server->show_desktop_active && !carried->hidden_by_show_desktop && output_for_toplevel(carried) == out && carried->workspace == new_ws) {
			carried->pos_anim_spec = server->cfg.anims.window_movement;
			carried->ws_y_anim = false;
			if (fabs(carried->anim_x - carried->target_x) > 0.5 || fabs(carried->anim_y - carried->target_y) > 0.5) {
				carried->animating_pos = true;
			} else {
				carried->animating_pos = false;
				carried->vel_x = 0.0;
				carried->vel_y = 0.0;
				carried->anim_x = carried->target_x;
				carried->anim_y = carried->target_y;
				wlr_scene_node_set_position(&carried->scene_tree->node, (int)llround(carried->target_x), (int)llround(carried->target_y));
			}
		}
	}
	update_output_bar(server, out);
	sync_fullscreen_bar_nodes(server);
	update_pointer_constraint(server);
	start_anim_loop(server);
}

static int wm_toplevel_tile_idx_on(struct wm_server *server, struct wm_toplevel *t, struct wm_output *out, int ws) {
	int idx = 0;
	struct wm_toplevel *it;
	wl_list_for_each(it, &server->tile_order, tile_link) {
		if (it == t) return idx;
		if (it->minimized || it->closing || !toplevel_is_tiled(it)) continue;
		if (output_for_toplevel(it) != out || it->workspace != ws) continue;
		idx++;
	}
	return idx;
}

static void wm_save_tile_slot(struct wm_server *server, struct wm_toplevel *t, struct wm_output *out, int ws) {
	if (!t || !out || ws < 0) return;
	int idx = wm_toplevel_tile_idx_on(server, t, out, ws);
	for (int i = 0; i < t->tile_slot_count; i++) {
		if (t->tile_slots[i].out == out && t->tile_slots[i].ws == ws) {
			t->tile_slots[i].idx = idx;
			return;
		}
	}
	if (t->tile_slot_count < 16) {
		int pos = t->tile_slot_count++;
		t->tile_slots[pos].out = out;
		t->tile_slots[pos].ws = ws;
		t->tile_slots[pos].idx = idx;
	} else {
		memmove(&t->tile_slots[0], &t->tile_slots[1], 15 * sizeof(t->tile_slots[0]));
		t->tile_slots[15].out = out;
		t->tile_slots[15].ws = ws;
		t->tile_slots[15].idx = idx;
	}
}

static int wm_find_tile_slot(const struct wm_toplevel *t, struct wm_output *out, int ws) {
	if (!t || !out || ws < 0) return -1;
	for (int i = 0; i < t->tile_slot_count; i++) {
		if (t->tile_slots[i].out == out && t->tile_slots[i].ws == ws) {
			return t->tile_slots[i].idx;
		}
	}
	return -1;
}

static void wm_place_tile_at_slot(struct wm_server *server, struct wm_toplevel *t, struct wm_output *out, int ws, int target_idx) {
	if (!t || !out) return;
	wl_list_remove(&t->tile_link);
	if (target_idx < 0) {
		wl_list_insert(server->tile_order.prev, &t->tile_link);
		return;
	}
	int idx = 0;
	struct wl_list *ins_before = &server->tile_order;
	struct wm_toplevel *other;
	wl_list_for_each(other, &server->tile_order, tile_link) {
		if (other->minimized || other->closing || !toplevel_is_tiled(other)) continue;
		if (output_for_toplevel(other) != out || other->workspace != ws) continue;
		if (idx == target_idx) {
			ins_before = &other->tile_link;
			break;
		}
		idx++;
	}
	wl_list_insert(ins_before->prev, &t->tile_link);
}

static void move_focused_to_workspace(struct wm_server *server, int delta) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t) return;
	struct wm_output *out = output_for_toplevel(t);
	if (!out) return;
	int old_ws = t->workspace;
	int new_ws = out->active_ws + delta;
	if (new_ws < 0 || new_ws >= MAX_WORKSPACES) return;
	if (!toplevel_is_tiled(t) && !t->is_fullscreen && !t->maximized && !t->hiding_after_anim && !t->ws_y_anim) {
		struct wlr_box g = t->xdg_toplevel->base->geometry;
		t->pre_tile_geo.x = t->animating_pos ? (int)llround(t->target_x) : t->scene_tree->node.x;
		t->pre_tile_geo.y = t->animating_pos ? (int)llround(t->target_y) : t->scene_tree->node.y;
		t->pre_tile_geo.width = g.width > 0 ? g.width : 640;
		t->pre_tile_geo.height = g.height > 0 ? g.height : 400;
		t->has_pre_tile_geo = true;
	}
	if (toplevel_is_tiled(t)) {
		wm_save_tile_slot(server, t, out, old_ws);
		int saved_idx = wm_find_tile_slot(t, out, new_ws);
		t->workspace = new_ws;
		wm_place_tile_at_slot(server, t, out, new_ws, saved_idx);
	} else {
		t->workspace = new_ws;
	}
	switch_workspace_ex(server, out, new_ws, t);
}

static void focus_tile_direction(struct wm_server *server, int dir) {
	struct wm_output *co = current_cursor_output(server);
	struct wm_toplevel *cur = focused_wm_toplevel(server);
	struct wm_toplevel *dragged = (server->cursor_mode == CURSOR_MOVE) ? server->grabbed_toplevel : NULL;
	if (!cur || (co && (output_for_toplevel(cur) != co || cur->workspace != co->active_ws))) {
		if (!co) return;
		struct wm_toplevel *it;
		wl_list_for_each(it, &server->tile_order, tile_link) {
			if (it != dragged && !it->minimized && !it->closing && output_for_toplevel(it) == co && it->workspace == co->active_ws) {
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
		if (cand != dragged && !cand->minimized && !cand->closing && output_for_toplevel(cand) == output_for_toplevel(cur) && cand->workspace == cur->workspace) {
			focus_toplevel(cand);
			if (server->overview_mode) layout_overview(server);
			return;
		}
		node = (dir < 0) ? node->prev : node->next;
	}
}

static void move_tile_direction(struct wm_server *server, int dir) {
	struct wm_toplevel *cur = focused_wm_toplevel(server);
	if (!cur || !toplevel_is_tiled(cur)) return;

	struct wl_list *target = (dir < 0) ? cur->tile_link.prev : cur->tile_link.next;
	while (target != &server->tile_order) {
		struct wm_toplevel *other = wl_container_of(target, other, tile_link);
		if (!other->minimized && !other->closing && toplevel_is_tiled(other) && output_for_toplevel(other) == output_for_toplevel(cur) && other->workspace == cur->workspace) {
			if (!cur->animating_pos) {
				cur->anim_x = cur->scene_tree->node.x;
				cur->anim_y = cur->scene_tree->node.y;
				cur->vel_x = 0.0;
				cur->vel_y = 0.0;
			}
			cur->ws_y_anim = false;
			cur->pos_anim_spec = server->cfg.anims.window_movement;
			cur->animating_pos = true;
			if (!other->animating_pos) {
				other->anim_x = other->scene_tree->node.x;
				other->anim_y = other->scene_tree->node.y;
				other->vel_x = 0.0;
				other->vel_y = 0.0;
			}
			other->ws_y_anim = false;
			other->pos_anim_spec = server->cfg.anims.window_movement;
			other->animating_pos = true;
			wl_list_remove(&cur->tile_link);
			if (dir < 0) {
				wl_list_insert(other->tile_link.prev, &cur->tile_link);
			} else {
				wl_list_insert(&other->tile_link, &cur->tile_link);
			}
			{
				struct wm_output *co = output_for_toplevel(cur);
				wm_save_tile_slot(server, cur, co, cur->workspace);
				wm_save_tile_slot(server, other, co, other->workspace);
			}
			if (server->overview_mode) layout_overview(server);
			else layout_tiling(server, cur);
			start_anim_loop(server);
			return;
		}
		target = (dir < 0) ? target->prev : target->next;
	}
}

static void layout_overview(struct wm_server *server) {
	if (!server->overview_mode) return;

	if (server->overview_tree) {
		wlr_scene_node_destroy(&server->overview_tree->node);
		server->overview_tree = NULL;
	}
	server->overview_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_node_place_above(&server->overview_tree->node, &server->bg_tree->node);
	struct wlr_scene_tree *ov_icons_tree = wlr_scene_tree_create(server->overview_tree);

	float COL_OV_BG[4] = {server->cfg.canvas_color[0] * 0.7f, server->cfg.canvas_color[1] * 0.7f, server->cfg.canvas_color[2] * 0.7f, 0.94f};
	float COL_OV_WS_BORDER[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.80f};
	float COL_OV_WS_BG[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.95f};
	float oa = (float)server->ov_alpha;
	if (oa < 0.0f) oa = 0.0f;
	if (oa > 1.0f) oa = 1.0f;

	struct wm_output *cur_wm_out;
	wl_list_for_each(cur_wm_out, &server->outputs, link) {
		cur_wm_out->ov_bg_rect = NULL;
		cur_wm_out->ov_ws_bdr_rect = NULL;
		memset(cur_wm_out->ov_ws_bg_rects, 0, sizeof(cur_wm_out->ov_ws_bg_rects));

		struct wlr_box full_box, out_box;
		wlr_output_layout_get_box(server->output_layout, cur_wm_out->wlr_output, &full_box);
		effective_output_box(server, cur_wm_out, &out_box);
		if (full_box.width <= 0 || full_box.height <= 0 || out_box.width <= 0 || out_box.height <= 0) continue;

		cur_wm_out->ov_bg_rect = wlr_scene_rect_create(
			server->overview_tree, full_box.width, full_box.height, COL_OV_BG
		);
		wlr_scene_node_set_position(&cur_wm_out->ov_bg_rect->node, full_box.x, full_box.y);

		int max_ws = 0;
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (!t->minimized && output_for_toplevel(t) == cur_wm_out && t->workspace > max_ws) max_ws = t->workspace;
		}
		if (cur_wm_out->active_ws > max_ws) max_ws = cur_wm_out->active_ws;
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
		cur_wm_out->ov_scale = scale;
		cur_wm_out->ov_start_x = start_x;
		cur_wm_out->ov_start_y = start_y;
		cur_wm_out->ov_ws_w = ws_w;
		cur_wm_out->ov_ws_h = ws_h;
		cur_wm_out->ov_ws_gap = ws_gap;
		cur_wm_out->ov_ws_count = ws_count;

		bool ov_tiling = cur_wm_out->tiling_mode;

		for (int ws = 0; ws < ws_count; ws++) {
			int wy = start_y + ws * (ws_h + ws_gap);
			bool is_cur_ws = (ws == cur_wm_out->active_ws);

			if (is_cur_ws) {
				cur_wm_out->ov_ws_bdr_rect = wlr_scene_rect_create(
					server->overview_tree, ws_w + 4, ws_h + 4, COL_OV_WS_BORDER
				);
				wlr_scene_node_set_position(&cur_wm_out->ov_ws_bdr_rect->node, start_x - 2, wy - 2);
			}

			if (cur_wm_out->wp_buf) {
				struct wlr_scene_buffer *wp = wlr_scene_buffer_create(server->overview_tree, cur_wm_out->wp_buf);
				wlr_scene_buffer_set_dest_size(wp, ws_w, ws_h);
				wlr_scene_node_set_position(&wp->node, start_x, wy);
			} else {
				cur_wm_out->ov_ws_bg_rects[ws] = wlr_scene_rect_create(
					server->overview_tree, ws_w, ws_h, COL_OV_WS_BG
				);
				wlr_scene_node_set_position(&cur_wm_out->ov_ws_bg_rects[ws]->node, start_x, wy);
			}

			if (ws >= 0 && ws < MAX_WORKSPACES) {
				if (server->desktop_tree && !cur_wm_out->desktop_ws_trees[ws]) {
					desktop_rescan_ws(server, ws);
				}
				if (cur_wm_out->desktop_ws_trees[ws]) {
					struct wlr_scene_node *dn;
					wl_list_for_each(dn, &cur_wm_out->desktop_ws_trees[ws]->children, link) {
						if (dn->type != WLR_SCENE_NODE_TREE) continue;
						struct wlr_scene_tree *itree = wlr_scene_tree_from_node(dn);
						struct wlr_scene_node *cn;
						wl_list_for_each(cn, &itree->children, link) {
							if (cn->type != WLR_SCENE_NODE_BUFFER) continue;
							struct wlr_scene_buffer *sb = wlr_scene_buffer_from_node(cn);
							if (!sb->buffer || sb->buffer->width <= 0 || sb->buffer->height <= 0) continue;
							int dw = (int)llround((double)sb->buffer->width * scale);
							int dh = (int)llround((double)sb->buffer->height * scale);
							if (dw < 4) dw = 4;
							if (dh < 4) dh = 4;
							if (dw > ws_w) dw = ws_w;
							if (dh > ws_h) dh = ws_h;
							int dx = start_x + (int)llround((double)(dn->x - out_box.x) * scale);
							int dy = wy + (int)llround((double)(dn->y - out_box.y) * scale);
							if (dx < start_x) dx = start_x;
							if (dy < wy) dy = wy;
							if (dx + dw > start_x + ws_w) dx = start_x + ws_w - dw;
							if (dy + dh > wy + ws_h) dy = wy + ws_h - dh;
							struct wlr_scene_buffer *ov_sb = wlr_scene_buffer_create(ov_icons_tree, sb->buffer);
							if (ov_sb) {
								wlr_scene_buffer_set_dest_size(ov_sb, dw, dh);
								wlr_scene_node_set_position(&ov_sb->node, dx, dy);
								wlr_scene_node_set_enabled(&ov_sb->node, true);
							}
						}
					}
				}
			}

			int gap_s = (int)llround(TILING_GAP * scale);
			if (gap_s < 4) gap_s = 4;
			double row_scale = scale;
			int total_tile_w = 0;
			int ws_win_cnt = 0;
			struct wm_toplevel *ov_drag = (server->cursor_mode == CURSOR_MOVE) ? server->grabbed_toplevel : NULL;
			bool has_drag_slot = (ov_tiling && ov_drag && server->ov_preview_out == cur_wm_out && server->ov_preview_ws == ws && server->ov_preview_idx >= 0);
			int drag_full_w = 0;
			int drag_slot_sw = 0;
			if (has_drag_slot && ov_drag->xdg_toplevel && ov_drag->xdg_toplevel->base) {
				struct wlr_box dgeo = ov_drag->xdg_toplevel->base->geometry;
				drag_full_w = dgeo.width > 0 ? dgeo.width : 640;
				if (!ov_drag->force_floating && !ov_drag->is_fullscreen && !ov_drag->maximized) {
					int dtcw, dtch;
					get_tile_content_size(ov_drag, cur_wm_out, &dtcw, &dtch);
					drag_full_w = dtcw;
				}
			}
			if (ov_tiling) {
				int raw_w_sum = has_drag_slot ? drag_full_w : 0;
				int ws_win_cnt_init = has_drag_slot ? 1 : 0;
				ws_win_cnt = ws_win_cnt_init;
				wl_list_for_each(t, &server->tile_order, tile_link) {
					if (t->minimized || t->closing || (ov_drag && t == ov_drag) || output_for_toplevel(t) != cur_wm_out || t->workspace != ws) continue;
					struct wlr_box geo = t->xdg_toplevel->base->geometry;
					int full_w = geo.width > 0 ? geo.width : 640;
					if (!(t == server->grabbed_toplevel && server->cursor_mode == CURSOR_RESIZE) &&
					    !t->force_floating && !t->is_fullscreen && !t->maximized) {
						int tile_cw, tile_ch;
						get_tile_content_size(t, cur_wm_out, &tile_cw, &tile_ch);
						full_w = tile_cw;
					}
					raw_w_sum += full_w;
					ws_win_cnt++;
				}
				int gaps_w = (ws_win_cnt > 1) ? (ws_win_cnt - 1) * gap_s : 0;
				if (raw_w_sum > 0 && (int)llround(raw_w_sum * scale) + gaps_w + 2 * gap_s > ws_w) {
					int avail = ws_w - gaps_w - 2 * gap_s;
					if (avail < 60) avail = 60;
					row_scale = (double)avail / (double)raw_w_sum;
					if (row_scale > scale) row_scale = scale;
				}
				if (has_drag_slot) {
					drag_slot_sw = (int)llround(drag_full_w * row_scale);
					total_tile_w += drag_slot_sw + gap_s;
				}
				wl_list_for_each(t, &server->tile_order, tile_link) {
					if (t->minimized || t->closing || (ov_drag && t == ov_drag) || output_for_toplevel(t) != cur_wm_out || t->workspace != ws) continue;
					struct wlr_box geo = t->xdg_toplevel->base->geometry;
					int full_w = geo.width > 0 ? geo.width : 640;
					if (!(t == server->grabbed_toplevel && server->cursor_mode == CURSOR_RESIZE) &&
					    !t->force_floating && !t->is_fullscreen && !t->maximized) {
						int tile_cw, tile_ch;
						get_tile_content_size(t, cur_wm_out, &tile_cw, &tile_ch);
						full_w = tile_cw;
					}
					total_tile_w += (int)llround(full_w * row_scale) + gap_s;
				}
				if (total_tile_w > gap_s) total_tile_w -= gap_s;
			}
			int cur_x = (total_tile_w > 0 && total_tile_w <= ws_w)
				? (ws_w - total_tile_w) / 2
				: gap_s;
			int slot_idx = 0;
			wl_list_for_each(t, &server->tile_order, tile_link) {
				if (t->minimized || t->closing || !t->xdg_toplevel || !t->xdg_toplevel->base || !t->content_tree || !t->scene_tree || output_for_toplevel(t) != cur_wm_out || t->workspace != ws) continue;
				if (ov_drag && t == ov_drag) continue;
				if (has_drag_slot && slot_idx == server->ov_preview_idx) {
					cur_x += drag_slot_sw + gap_s;
				}
				slot_idx++;
				if (server->show_desktop_active || t->hidden_by_show_desktop) {
					wlr_scene_node_set_enabled(&t->scene_tree->node, false);
					continue;
				}
				struct wlr_box geo = t->xdg_toplevel->base->geometry;
				int def_w = ov_tiling ? ((out_box.width - 3 * TILING_GAP) / 2 - 2 * TILING_ACTIVE_BORDER_PX) : 640;
				int def_h = ov_tiling ? (out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX) : 400;
				struct wlr_surface *surf = t->xdg_toplevel->base->surface;
				int surf_w = surf ? surf->current.width : 0;
				int surf_h = surf ? surf->current.height : 0;
				int full_w = geo.width > 0 ? geo.width : (surf_w > 0 ? surf_w : def_w);
				int full_h = geo.height > 0 ? geo.height : (surf_h > 0 ? surf_h : def_h);
				if (surf_w > 0 && geo.x >= 0 && geo.x < surf_w && full_w > surf_w - geo.x) full_w = surf_w - geo.x;
				if (surf_h > 0 && geo.y >= 0 && geo.y < surf_h && full_h > surf_h - geo.y) full_h = surf_h - geo.y;
				if (full_w < 1) full_w = 1;
				if (full_h < 1) full_h = 1;
				if (ov_tiling && !t->force_floating && !t->is_fullscreen && !t->maximized) {
					int tile_cw, tile_ch;
					get_tile_content_size(t, cur_wm_out, &tile_cw, &tile_ch);
					if (full_w > tile_cw) full_w = tile_cw;
					if (full_h > tile_ch) full_h = tile_ch;
				}

				double ws_sc = ov_tiling ? row_scale : scale;
				int max_sh = ws_h - 2 * gap_s;
				if (max_sh < 24) max_sh = ws_h;
				if (full_h > 0 && full_h * ws_sc > max_sh) {
					ws_sc = (double)max_sh / (double)full_h;
				}
				t->ov_win_scale = ws_sc;
				int sw = (int)llround(full_w * ws_sc);
				int sh = (int)llround(full_h * ws_sc);
				if (sw < 1) sw = 1;
				if (sh < 1) sh = 1;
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
				int tx = ov_tiling ? (start_x + cur_x) : (start_x + (int)llround(rel_x * ws_sc));
				int ty = ov_tiling ? (wy + (ws_h - sh) / 2) : (wy + (int)llround(rel_y * ws_sc));

				bool no_clip = t->cross_output_anim || t->animating_pos;
				bool ov_vis = !t->closing && (no_clip || !(tx + sw <= out_box.x || tx >= out_box.x + out_box.width));
				wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
				int sn_x = 0, sn_y = 0;
				if (!wl_list_empty(&t->content_tree->children)) {
					struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
					sn_x = sn->x;
					sn_y = sn->y;
					wlr_scene_subsurface_tree_set_clip(sn, NULL);
				}
				wlr_scene_node_set_enabled(&t->content_tree->node, ov_vis);
				wlr_scene_node_set_enabled(&t->scene_tree->node, ov_vis);
				wlr_scene_node_raise_to_top(&t->scene_tree->node);
				apply_overview_scale(t, ws_sc);

				const float *obcol = t->active ? server->cfg.accent_color : server->cfg.inactive_border_color;
				int bth = t->active ? 2 : 1;
				set_rect_color_premul(t->border_top, obcol);
				set_rect_color_premul(t->border_bottom, obcol);
				set_rect_color_premul(t->border_left, obcol);
				set_rect_color_premul(t->border_right, obcol);
				int b_l = no_clip ? 0 : (out_box.x - tx); if (b_l < 0) b_l = 0;
				int b_r = no_clip ? sw : ((out_box.x + out_box.width) - tx); if (b_r > sw) b_r = sw;
				int b_w = b_r > b_l ? b_r - b_l : 1;
				wlr_scene_node_set_enabled(&t->border_top->node, no_clip || b_r > b_l);
				wlr_scene_node_set_enabled(&t->border_bottom->node, no_clip || b_r > b_l);
				wlr_scene_node_set_enabled(&t->border_left->node, no_clip || tx >= out_box.x);
				wlr_scene_node_set_enabled(&t->border_right->node, no_clip || tx + sw <= out_box.x + out_box.width);
				wlr_scene_node_set_position(&t->border_top->node, b_l, 0);
				wlr_scene_rect_set_size(t->border_top, b_w, bth);
				wlr_scene_node_set_position(&t->border_bottom->node, b_l, sh > bth ? sh - bth : 0);
				wlr_scene_rect_set_size(t->border_bottom, b_w, bth);
				wlr_scene_node_set_position(&t->border_left->node, 0, 0);
				wlr_scene_rect_set_size(t->border_left, bth, sh > 0 ? sh : 1);
				wlr_scene_node_set_position(&t->border_right->node, sw > bth ? sw - bth : 0, 0);
				wlr_scene_rect_set_size(t->border_right, bth, sh > 0 ? sh : 1);
				for (int i = 0; i < 4; i++) wlr_scene_node_set_enabled(&t->border_corners[i]->node, false);
				wlr_scene_node_set_enabled(&t->titlebar_bg->node, false);
				wlr_scene_node_set_enabled(&t->btn_min_bar->node, false);
				for (int i = 0; i < 4; i++) wlr_scene_node_set_enabled(&t->btn_max_edges[i]->node, false);
				for (int i = 0; i < 10; i++) wlr_scene_node_set_enabled(&t->btn_close_dots[i]->node, false);
				wlr_scene_node_set_position(&t->content_tree->node, -sn_x, -sn_y);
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
					t->pos_anim_spec = t->cross_output_anim ? server->cfg.anims.window_movement : server->cfg.anims.overview_open_close;
					if (abs(t->scene_tree->node.x - tx) > 1 || abs(t->scene_tree->node.y - ty) > 1) {
						t->animating_pos = true;
					} else if (!t->animating_pos && (t->scene_tree->node.x != tx || t->scene_tree->node.y != ty)) {
						wlr_scene_node_set_position(&t->scene_tree->node, tx, ty);
					}
				}
				cur_x += sw + gap_s;
			}
		}

		if (cur_wm_out->ov_bg_rect) {
			float bgc[4] = {server->cfg.canvas_color[0] * 0.7f, server->cfg.canvas_color[1] * 0.7f, server->cfg.canvas_color[2] * 0.7f, 0.94f * oa};
			float bgp[4] = {bgc[0]*bgc[3], bgc[1]*bgc[3], bgc[2]*bgc[3], bgc[3]};
			wlr_scene_rect_set_color(cur_wm_out->ov_bg_rect, bgp);
		}
		if (cur_wm_out->ov_ws_bdr_rect) {
			float bc[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.80f * oa};
			float bp[4] = {bc[0]*bc[3], bc[1]*bc[3], bc[2]*bc[3], bc[3]};
			wlr_scene_rect_set_color(cur_wm_out->ov_ws_bdr_rect, bp);
		}
		for (int wi = 0; wi < MAX_WORKSPACES; wi++) {
			if (cur_wm_out->ov_ws_bg_rects[wi]) {
				float wc[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.95f * oa};
				float wp[4] = {wc[0]*wc[3], wc[1]*wc[3], wc[2]*wc[3], wc[3]};
				wlr_scene_rect_set_color(cur_wm_out->ov_ws_bg_rects[wi], wp);
			}
		}
	}
	if (server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE) {
		wlr_scene_node_raise_to_top(&server->grabbed_toplevel->scene_tree->node);
	}
	raise_overlays(server);
	if (ov_icons_tree) {
		wlr_scene_node_raise_to_top(&ov_icons_tree->node);
	}
	if (server->overview_tree) {
		wlr_scene_node_for_each_buffer(&server->overview_tree->node, opacity_iter, &oa);
	}
	wl_list_for_each(cur_wm_out, &server->outputs, link) {
		if (cur_wm_out->wlr_output) wlr_output_schedule_frame(cur_wm_out->wlr_output);
	}
	start_anim_loop(server);
}

static void rescale_grab_after_resize(struct wm_server *server, struct wm_toplevel *t, int old_fw, int old_fh) {
	if (!server || !t || old_fw <= 0 || old_fh <= 0 || t->frame_w <= 0 || t->frame_h <= 0) return;
	if (server->grab_x > 0 && server->grab_x < old_fw) {
		server->grab_x = server->grab_x * ((double)t->frame_w / (double)old_fw);
	} else if (server->grab_x >= old_fw) {
		server->grab_x = t->frame_w - 16;
	}
	if (server->grab_y > 0 && server->grab_y < old_fh) {
		server->grab_y = server->grab_y * ((double)t->frame_h / (double)old_fh);
	} else if (server->grab_y >= old_fh) {
		server->grab_y = t->frame_h - 16;
	}
	if (server->grab_x < 0) server->grab_x = 0;
	if (server->grab_y < 0) server->grab_y = 0;
}

static double wm_overview_ws_scale_for_toplevel(
	struct wm_server *server,
	struct wm_output *out,
	int ws,
	struct wm_toplevel *dragged,
	int drag_full_w,
	int drag_full_h
);

static void apply_overview_window_geometry(
	struct wm_server *server,
	struct wm_toplevel *t,
	double sc,
	int full_w,
	int full_h,
	bool active_border
) {
	if (!server || !t || !t->content_tree || !t->scene_tree) return;
	if (sc < 0.05) sc = 0.05;
	int sw = (int)llround(full_w * sc);
	int sh = (int)llround(full_h * sc);
	if (sw < 16) sw = 16;
	if (sh < 16) sh = 16;
	t->ov_win_scale = sc;
	wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
	int sn_x = 0, sn_y = 0;
	if (!wl_list_empty(&t->content_tree->children)) {
		struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
		sn_x = sn->x;
		sn_y = sn->y;
		wlr_scene_subsurface_tree_set_clip(sn, NULL);
	}
	wlr_scene_node_set_position(&t->content_tree->node, -sn_x, -sn_y);
	apply_overview_scale(t, sc);
	const float *obcol = active_border ? server->cfg.accent_color : server->cfg.inactive_border_color;
	int bth = active_border ? 2 : 1;
	if (t->border_top) {
		set_rect_color_premul(t->border_top, obcol);
		wlr_scene_node_set_enabled(&t->border_top->node, true);
		wlr_scene_node_set_position(&t->border_top->node, 0, 0);
		wlr_scene_rect_set_size(t->border_top, sw, bth);
	}
	if (t->border_bottom) {
		set_rect_color_premul(t->border_bottom, obcol);
		wlr_scene_node_set_enabled(&t->border_bottom->node, true);
		wlr_scene_node_set_position(&t->border_bottom->node, 0, sh > bth ? sh - bth : 0);
		wlr_scene_rect_set_size(t->border_bottom, sw, bth);
	}
	if (t->border_left) {
		set_rect_color_premul(t->border_left, obcol);
		wlr_scene_node_set_enabled(&t->border_left->node, true);
		wlr_scene_node_set_position(&t->border_left->node, 0, 0);
		wlr_scene_rect_set_size(t->border_left, bth, sh);
	}
	if (t->border_right) {
		set_rect_color_premul(t->border_right, obcol);
		wlr_scene_node_set_enabled(&t->border_right->node, true);
		wlr_scene_node_set_position(&t->border_right->node, sw > bth ? sw - bth : 0, 0);
		wlr_scene_rect_set_size(t->border_right, bth, sh);
	}
	for (int i = 0; i < 4; i++) {
		if (t->border_corners[i]) wlr_scene_node_set_enabled(&t->border_corners[i]->node, false);
	}
	if (t->titlebar_bg) wlr_scene_node_set_enabled(&t->titlebar_bg->node, false);
	if (t->btn_min_bar) wlr_scene_node_set_enabled(&t->btn_min_bar->node, false);
	for (int i = 0; i < 4; i++) {
		if (t->btn_max_edges[i]) wlr_scene_node_set_enabled(&t->btn_max_edges[i]->node, false);
	}
	for (int i = 0; i < 10; i++) {
		if (t->btn_close_dots[i]) wlr_scene_node_set_enabled(&t->btn_close_dots[i]->node, false);
	}
	t->frame_w = sw;
	t->frame_h = sh;
}

static void toggle_overview(struct wm_server *server) {
	struct wm_toplevel *grabbed = (server->cursor_mode == CURSOR_MOVE) ? server->grabbed_toplevel : NULL;
	if (server->cursor_mode != CURSOR_PASSTHROUGH && !grabbed) reset_cursor_mode(server);
	int old_grab_fw = grabbed ? grabbed->frame_w : 0;
	int old_grab_fh = grabbed ? grabbed->frame_h : 0;
	if (server->overview_mode) {
		server->overview_mode = false;
		server->ov_preview_out = NULL;
		server->ov_preview_ws = -1;
		server->ov_preview_idx = -1;
		server->ov_closing = true;
		server->ov_animating_scale = true;
		server->ov_vel_scale = 0.0;
		server->ov_vel_alpha = 0.0;
		struct wm_output *ov_out = server->ov_output;
		server->ov_output = NULL;
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (ov_out && output_for_toplevel(t) != ov_out) continue;
			t->ov_win_scale = 0.0;
			wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
			if (!wl_list_empty(&t->content_tree->children)) {
				struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
				wlr_scene_subsurface_tree_set_clip(sn, NULL);
			}
			apply_overview_scale(t, 1.0);
			update_toplevel_decorations(t);
			struct wm_output *out = output_for_toplevel(t);
			bool vis = (!t->minimized && !t->closing && !t->hidden_by_show_desktop && !server->show_desktop_active && out && t->workspace == out->active_ws);
			wlr_scene_node_set_enabled(&t->content_tree->node, true);
			wlr_scene_node_set_enabled(&t->scene_tree->node, vis);
			t->anim_alpha = 1.0;
			t->target_alpha = 1.0;
			t->vel_alpha = 0.0;
			t->animating_alpha = false;
			apply_toplevel_opacity(t);
			if (!toplevel_is_tiled(t) && t->has_pre_tile_geo) {
				wlr_xdg_toplevel_set_size(
					t->xdg_toplevel,
					t->pre_tile_geo.width,
					t->pre_tile_geo.height
				);
				if (t != grabbed) {
					t->target_x = t->pre_tile_geo.x;
					t->target_y = t->pre_tile_geo.y;
					t->pos_anim_spec = server->cfg.anims.overview_open_close;
					t->anim_x = t->pre_tile_geo.x;
					t->anim_y = t->pre_tile_geo.y + 14;
					wlr_scene_node_set_position(&t->scene_tree->node, (int)llround(t->anim_x), (int)llround(t->anim_y));
					t->animating_pos = true;
				} else {
					t->animating_pos = false;
				}
			} else if (toplevel_is_tiled(t) || t == grabbed) {
				t->animating_pos = false;
			}
		}
		layout_tiling(server, focused_wm_toplevel(server));
		struct wm_output *out_it;
		wl_list_for_each(out_it, &server->outputs, link) {
			if (out_it->tiling_mode) {
				out_it->scroll_x = out_it->target_scroll_x;
				out_it->scroll_vx = 0.0;
				out_it->scroll_animating = false;
			}
		}
		layout_tiling(server, focused_wm_toplevel(server));
		wl_list_for_each(t, &server->toplevels, link) {
			if (ov_out && output_for_toplevel(t) != ov_out) continue;
			if (t == grabbed || t->minimized || t->closing) continue;
			struct wm_output *out = output_for_toplevel(t);
			if (!out || t->workspace != out->active_ws) continue;
			if (t->is_fullscreen || t->maximized) {
				struct wlr_box box = {0};
				if (t->is_fullscreen) wlr_output_layout_get_box(server->output_layout, out->wlr_output, &box);
				else effective_output_box(server, out, &box);
				wlr_xdg_toplevel_set_size(t->xdg_toplevel, box.width, box.height);
				t->target_x = box.x;
				t->target_y = box.y;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
				t->pos_anim_spec = server->cfg.anims.overview_open_close;
				t->anim_x = t->target_x;
				t->anim_y = t->target_y + 14;
				wlr_scene_node_set_position(&t->scene_tree->node, (int)llround(t->anim_x), (int)llround(t->anim_y));
				t->animating_pos = true;
			} else if (toplevel_is_tiled(t)) {
				t->vel_x = 0.0;
				t->vel_y = 0.0;
				t->pos_anim_spec = server->cfg.anims.overview_open_close;
				t->anim_x = t->target_x;
				t->anim_y = t->target_y + 14;
				wlr_scene_node_set_position(&t->scene_tree->node, (int)llround(t->anim_x), (int)llround(t->anim_y));
				t->animating_pos = true;
				struct wlr_box ob = {0};
				effective_output_box(server, out, &ob);
				clip_toplevel_to_output(t, out, &ob);
			}
		}
		if (grabbed) {
			rescale_grab_after_resize(server, grabbed, old_grab_fw, old_grab_fh);
			int gnx = (int)(server->cursor->x - server->grab_x);
			int gny = (int)(server->cursor->y - server->grab_y);
			grabbed->animating_pos = false;
			grabbed->vel_x = 0.0;
			grabbed->vel_y = 0.0;
			grabbed->target_x = gnx;
			grabbed->target_y = gny;
			grabbed->anim_x = gnx;
			grabbed->anim_y = gny;
			wlr_scene_node_set_enabled(&grabbed->scene_tree->node, true);
			wlr_scene_node_set_enabled(&grabbed->content_tree->node, true);
			wlr_scene_node_set_position(&grabbed->scene_tree->node, gnx, gny);
			wlr_scene_node_raise_to_top(&grabbed->scene_tree->node);
			raise_overlays(server);
		}
		struct wm_output *oo;
		wl_list_for_each(oo, &server->outputs, link) {
			if (!oo->ws_scroll_animating) {
				struct wlr_box fb = {0};
				if (oo->wlr_output) wlr_output_layout_get_box(server->output_layout, oo->wlr_output, &fb);
				int ws_stride = fb.height + WS_DIVIDER_PX;
				oo->target_ws_scroll_y = (double)oo->active_ws * ws_stride;
				oo->ws_scroll_y = oo->target_ws_scroll_y;
				oo->ws_scroll_vy = 0.0;
				if (oo->ws_canvas_tree) {
					wlr_scene_node_set_position(&oo->ws_canvas_tree->node, fb.x, fb.y - (int)llround(oo->ws_scroll_y));
				}
				if (oo->desktop_tree) {
					wlr_scene_node_set_position(&oo->desktop_tree->node, 0, -(int)llround(oo->ws_scroll_y));
				}
			}
			if (!oo->desktop_ws_trees[oo->active_ws]) {
				desktop_rescan_ws(server, oo->active_ws);
			}
		}
		desktop_sync_visibility(server);
		wl_display_flush_clients(server->wl_display);
		start_anim_loop(server);
		schedule_malloc_trim(server);
		return;
	}

	server->ov_output = NULL;
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (!toplevel_is_tiled(t)) {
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
	server->ov_preview_out = NULL;
	server->ov_preview_ws = -1;
	server->ov_preview_idx = -1;
	server->ov_closing = false;
	server->ov_cur_scale = 1.0;
	server->ov_last_scale = 1.0;
	server->ov_vel_scale = 0.0;
	server->ov_alpha = 1.0;
	server->ov_vel_alpha = 0.0;
	server->ov_animating_scale = false;
	wlr_seat_pointer_clear_focus(server->seat);
	desktop_sync_visibility(server);
	if (server->desktop_tree) {
		for (int ws = 0; ws < MAX_WORKSPACES; ws++) {
			desktop_rescan_ws(server, ws);
		}
	}
	layout_overview(server);
	wl_list_for_each(t, &server->toplevels, link) {
		if ((!server->ov_output || output_for_toplevel(t) == server->ov_output) && !t->minimized && !t->closing && !server->show_desktop_active && !t->hidden_by_show_desktop) {
			if (t != grabbed) {
				t->anim_x = t->target_x;
				t->anim_y = t->target_y - 14;
				wlr_scene_node_set_position(&t->scene_tree->node, (int)llround(t->anim_x), (int)llround(t->anim_y));
				t->animating_pos = true;
			} else {
				t->animating_pos = false;
			}
			t->anim_alpha = 1.0;
			t->target_alpha = 1.0;
			t->vel_alpha = 0.0;
			t->animating_alpha = false;
			apply_toplevel_opacity(t);
		}
	}
	if (grabbed) {
		struct wm_output *gov_out = output_for_toplevel(grabbed);
		if (grabbed->xdg_toplevel && grabbed->xdg_toplevel->base) {
			struct wlr_box geo = grabbed->xdg_toplevel->base->geometry;
			struct wlr_surface *surf = grabbed->xdg_toplevel->base->surface;
			int surf_w = surf ? surf->current.width : 0;
			int surf_h = surf ? surf->current.height : 0;
			int full_w = geo.width > 0 ? geo.width : (surf_w > 0 ? surf_w : 640);
			int full_h = geo.height > 0 ? geo.height : (surf_h > 0 ? surf_h : 400);
			if (surf_w > 0 && geo.x >= 0 && geo.x < surf_w && full_w > surf_w - geo.x) full_w = surf_w - geo.x;
			if (surf_h > 0 && geo.y >= 0 && geo.y < surf_h && full_h > surf_h - geo.y) full_h = surf_h - geo.y;
			if (gov_out && gov_out->tiling_mode && !grabbed->force_floating && !grabbed->is_fullscreen && !grabbed->maximized) {
				int tile_cw, tile_ch;
				get_tile_content_size(grabbed, gov_out, &tile_cw, &tile_ch);
				if (full_w > tile_cw) full_w = tile_cw;
				if (full_h > tile_ch) full_h = tile_ch;
			}
			double desired_sc = gov_out
				? wm_overview_ws_scale_for_toplevel(server, gov_out, grabbed->workspace, grabbed, full_w, full_h)
				: 0.44;
			apply_overview_window_geometry(server, grabbed, desired_sc, full_w, full_h, true);
		}
		rescale_grab_after_resize(server, grabbed, old_grab_fw, old_grab_fh);
		int gnx = (int)(server->cursor->x - server->grab_x);
		int gny = (int)(server->cursor->y - server->grab_y);
		grabbed->animating_pos = false;
		grabbed->vel_x = 0.0;
		grabbed->vel_y = 0.0;
		grabbed->target_x = gnx;
		grabbed->target_y = gny;
		grabbed->anim_x = gnx;
		grabbed->anim_y = gny;
		wlr_scene_node_set_enabled(&grabbed->scene_tree->node, true);
		wlr_scene_node_set_enabled(&grabbed->content_tree->node, true);
		wlr_scene_node_set_position(&grabbed->scene_tree->node, gnx, gny);
		wlr_scene_node_raise_to_top(&grabbed->scene_tree->node);
		raise_overlays(server);
	}
	struct wm_output *oo_f;
	wl_list_for_each(oo_f, &server->outputs, link) {
		if (oo_f->wlr_output) wlr_output_schedule_frame(oo_f->wlr_output);
	}
	wl_display_flush_clients(server->wl_display);
}

static void toggle_tiling_mode(struct wm_server *server) {
	struct wm_output *cur_out = current_cursor_output(server);
	if (!cur_out) return;
	cur_out->tiling_mode = !cur_out->tiling_mode;
	bool now_tiling = cur_out->tiling_mode;
	struct wm_toplevel *t;

	if (server->overview_mode) {
		if (now_tiling) {
			struct wlr_box out_box;
			effective_output_box(server, cur_out, &out_box);
			if (out_box.width > 0 && out_box.height > 0) {
				for (int ws = 0; ws < MAX_WORKSPACES; ws++) {
					int count = 0;
					wl_list_for_each(t, &server->tile_order, tile_link) {
						if (!t->minimized && !t->force_floating && output_for_toplevel(t) == cur_out && t->workspace == ws) count++;
					}
					if (count == 0) continue;
					int col_w = (int)llround((out_box.width - 2 * TILING_GAP) * server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
					int col_h = out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
					if (col_w < 120) col_w = 120;
					if (col_h < 120) col_h = 120;
					int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
					wl_list_for_each(t, &server->tile_order, tile_link) {
						if (t->minimized || t->force_floating || output_for_toplevel(t) != cur_out || t->workspace != ws) continue;
						int w = (t->tile_width > 0) ? t->tile_width : col_w;
						if (w < 120) w = 120;
						if (w > max_w) w = max_w;
						wlr_xdg_toplevel_set_size(t->xdg_toplevel, w, col_h);
					}
				}
			}
		} else {
			wl_list_for_each(t, &server->toplevels, link) {
				if (output_for_toplevel(t) != cur_out) continue;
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

	if (now_tiling) {
		wl_list_for_each(t, &server->toplevels, link) {
			struct wm_output *out = output_for_toplevel(t);
			if (out != cur_out || t->is_fullscreen || t->maximized) continue;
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
			if (output_for_toplevel(t) != cur_out || t->is_fullscreen || t->maximized) continue;
			wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
			if (!wl_list_empty(&t->content_tree->children)) {
				struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
				wlr_scene_subsurface_tree_set_clip(sn, NULL);
			}
			wlr_xdg_toplevel_set_tiled(t->xdg_toplevel, 0);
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
	bool warmth_was_enabled = server->warmth_tree && server->warmth_tree->node.enabled;
	if (warmth_was_enabled) {
		server->warmth_tree->node.enabled = false;
	}
	bool drag_was_enabled = server->drag_icon_tree && server->drag_icon_tree->node.enabled;
	if (drag_was_enabled) {
		server->drag_icon_tree->node.enabled = false;
	}
	struct wlr_scene_tree *disabled_popups[8];
	int disabled_popup_cnt = 0;
	struct wlr_scene_node *node =
		wlr_scene_node_at(&server->scene->tree.node, lx, ly, sx, sy);
	bool dragging_or_pressed = server->seat &&
		(server->seat->drag != NULL || server->seat->pointer_state.button_count > 0);
	struct wlr_surface *held_root = (server->seat && server->seat->pointer_state.focused_surface)
		? wlr_surface_get_root_surface(server->seat->pointer_state.focused_surface) : NULL;
	while (dragging_or_pressed && node &&
	       node->type == WLR_SCENE_NODE_BUFFER && disabled_popup_cnt < 8) {
		struct wlr_scene_buffer *sb = wlr_scene_buffer_from_node(node);
		struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(sb);
		if (!ss) break;
		struct wlr_surface *root_s = wlr_surface_get_root_surface(ss->surface);
		struct wlr_surface *eff_s = root_s ? root_s : ss->surface;
		if (!server->seat->drag && held_root && eff_s == held_root) break;
		struct wlr_xdg_surface *xs = wlr_xdg_surface_try_from_wlr_surface(eff_s);
		if (xs && xs->role == WLR_XDG_SURFACE_ROLE_POPUP && xs->data) {
			struct wlr_scene_tree *ptree = xs->data;
			if (!ptree->node.enabled) break;
			ptree->node.enabled = false;
			disabled_popups[disabled_popup_cnt++] = ptree;
			node = wlr_scene_node_at(&server->scene->tree.node, lx, ly, sx, sy);
		} else {
			break;
		}
	}
	for (int pi = 0; pi < disabled_popup_cnt; pi++) {
		disabled_popups[pi]->node.enabled = true;
	}
	if (drag_was_enabled) {
		server->drag_icon_tree->node.enabled = true;
	}
	if (warmth_was_enabled) {
		server->warmth_tree->node.enabled = true;
	}
	if (node == NULL) return NULL;

	if (node->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_buffer *scene_buffer = wlr_scene_buffer_from_node(node);
		struct wlr_scene_surface *scene_surface =
			wlr_scene_surface_try_from_buffer(scene_buffer);
		if (!scene_surface) return NULL;
		if (surface) *surface = scene_surface->surface;
	} else if (node->type == WLR_SCENE_NODE_RECT) {
		if (surface) *surface = NULL;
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
		struct wm_output *out = current_cursor_output(server);
		if (!out) out = output_for_toplevel(t);
		struct wlr_box out_box = {0};
		if (out) {
			t->output = out;
			wlr_output_layout_get_box(server->output_layout, out->wlr_output, &out_box);
		}
		int stride = out ? (out->ov_ws_h + out->ov_ws_gap) : 0;
		int drop_ws = t->workspace;
		if (out && stride > 0) {
			int rel_y = (int)server->cursor->y - out->ov_start_y;
			drop_ws = (rel_y < 0) ? 0 : (rel_y / stride);
		}
		if (drop_ws < 0) drop_ws = 0;
		if (drop_ws >= MAX_WORKSPACES) drop_ws = MAX_WORKSPACES - 1;
		int old_ws = out ? out->active_ws : t->workspace;
		t->workspace = drop_ws;
		if (out) {
			if (old_ws >= 0 && old_ws < MAX_WORKSPACES) out->ws_scroll_x[old_ws] = out->target_scroll_x;
			out->active_ws = drop_ws;
			out->scroll_x = out->ws_scroll_x[drop_ws];
			out->target_scroll_x = out->ws_scroll_x[drop_ws];
			out->scroll_vx = 0.0;
			out->scroll_animating = false;
			int ws_stride = out_box.height + WS_DIVIDER_PX;
			out->target_ws_scroll_y = (double)drop_ws * ws_stride;
			out->ws_scroll_y = out->target_ws_scroll_y;
			out->ws_scroll_vy = 0.0;
			out->ws_scroll_animating = false;
			if (out->ws_canvas_tree) {
				wlr_scene_node_set_position(&out->ws_canvas_tree->node, out_box.x, out_box.y - (int)llround(out->ws_scroll_y));
			}
			if (server->desktop_tree && !out->desktop_ws_trees[drop_ws]) {
				desktop_rescan_ws(server, drop_ws);
			}
			update_output_bar(server, out);
		}
		if (out && out->tiling_mode) {
			int drop_cx = t->scene_tree->node.x + t->frame_w / 2;
			wl_list_remove(&t->tile_link);
			struct wl_list *ins_before = &server->tile_order;
			struct wm_toplevel *other;
			wl_list_for_each(other, &server->tile_order, tile_link) {
				if (other->minimized || output_for_toplevel(other) != out || other->workspace != drop_ws) continue;
				int ocx = other->scene_tree->node.x + other->frame_w / 2;
				if (drop_cx < ocx) {
					ins_before = &other->tile_link;
					break;
				}
			}
			wl_list_insert(ins_before->prev, &t->tile_link);
		} else if (out && out->ov_scale > 0.05) {
			int wy = out->ov_start_y + drop_ws * stride;
			t->pre_tile_geo.x = out_box.x + (int)llround((t->scene_tree->node.x - out->ov_start_x) / out->ov_scale);
			t->pre_tile_geo.y = out_box.y + (int)llround((t->scene_tree->node.y - wy) / out->ov_scale);
			t->has_pre_tile_geo = true;
		}
		server->ov_preview_out = NULL;
		server->ov_preview_ws = -1;
		server->ov_preview_idx = -1;
		t->cross_output_anim = true;
		server->cursor_mode = CURSOR_PASSTHROUGH;
		server->grabbed_toplevel = NULL;
		focus_toplevel(t);
		layout_overview(server);
		if (!t->animating_pos) t->cross_output_anim = false;
	} else if (server->cursor_mode == CURSOR_MOVE && server->grabbed_toplevel != NULL) {
		struct wm_toplevel *t = server->grabbed_toplevel;
		struct wlr_output *drop_wo = wlr_output_layout_output_at(server->output_layout, server->cursor->x, server->cursor->y);
		if (!drop_wo) {
			drop_wo = wlr_output_layout_output_at(server->output_layout,
				t->scene_tree->node.x + t->frame_w / 2.0,
				t->scene_tree->node.y + t->frame_h / 2.0);
		}
		if (drop_wo) {
			struct wm_output *do_it;
			wl_list_for_each(do_it, &server->outputs, link) {
				if (do_it->wlr_output == drop_wo) {
					if (t->output != do_it) {
						if (toplevel_is_tiled(t) && t->output) wm_save_tile_slot(server, t, t->output, t->workspace);
						t->output = do_it;
						t->workspace = do_it->active_ws;
					}
					break;
				}
			}
		}
		if (toplevel_is_tiled(t)) {
			int drop_cx = t->scene_tree->node.x + t->frame_w / 2;
			wl_list_remove(&t->tile_link);
			struct wl_list *ins_before = &server->tile_order;
			struct wm_toplevel *other;
			wl_list_for_each(other, &server->tile_order, tile_link) {
				if (other->minimized || other->force_floating || output_for_toplevel(other) != t->output || other->workspace != t->workspace) continue;
				int ocx = other->scene_tree->node.x + other->frame_w / 2;
				if (drop_cx < ocx) {
					ins_before = &other->tile_link;
					break;
				}
			}
			wl_list_insert(ins_before->prev, &t->tile_link);
			wm_save_tile_slot(server, t, t->output, t->workspace);
			t->anim_x = t->scene_tree->node.x;
			t->anim_y = t->scene_tree->node.y;
			t->vel_x = 0.0;
			t->vel_y = 0.0;
			t->animating_pos = false;
			t->cross_output_anim = true;
			server->cursor_mode = CURSOR_PASSTHROUGH;
			server->grabbed_toplevel = NULL;
			wlr_scene_node_set_enabled(&t->scene_tree->node, true);
			wlr_scene_node_set_enabled(&t->content_tree->node, true);
			layout_tiling(server, t);
			if (!t->animating_pos) t->cross_output_anim = false;
		} else {
			int fx = t->scene_tree->node.x;
			int fy = t->scene_tree->node.y;
			struct wm_output *out = output_for_toplevel(t);
			if (out) {
				struct wlr_box ob;
				effective_output_box(server, out, &ob);
				if (t->frame_w <= ob.width) {
					if (fx < ob.x) fx = ob.x;
					if (fx + t->frame_w > ob.x + ob.width) fx = ob.x + ob.width - t->frame_w;
				} else {
					fx = ob.x;
				}
				if (t->frame_h <= ob.height) {
					if (fy < ob.y) fy = ob.y;
					if (fy + t->frame_h > ob.y + ob.height) fy = ob.y + ob.height - t->frame_h;
				} else {
					fy = ob.y;
				}
				if (fx != t->scene_tree->node.x || fy != t->scene_tree->node.y) {
					t->cross_output_anim = true;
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
			t->pre_tile_geo.x = fx;
			t->pre_tile_geo.y = fy;
			t->has_pre_tile_geo = true;
		}
	}
	if (server->cursor_mode == CURSOR_RESIZE && server->grabbed_toplevel != NULL) {
		struct wm_toplevel *resized = server->grabbed_toplevel;
		flush_pending_resize(server);
		wlr_xdg_toplevel_set_resizing(resized->xdg_toplevel, false);
		if (server->post_resize_timer) {
			server->post_resize_toplevel = resized;
			wl_event_source_timer_update(server->post_resize_timer, 80);
		}
		wlr_scene_node_set_enabled(&server->resize_outline->node, false);
		if (server->resize_timer_armed) {
			wl_event_source_timer_update(server->resize_timer, 0);
			server->resize_timer_armed = false;
		}
		bool was_tiled = toplevel_is_tiled(resized);
		if (was_tiled) {
			resized->tile_width = server->last_sent_w;
		} else if (server->overview_mode) {
			struct wm_output *out = output_for_toplevel(resized);
			double sc = (resized->ov_win_scale > 0.05) ? resized->ov_win_scale : ((out && out->ov_scale > 0.05) ? out->ov_scale : 0.44);
			if (server->resize_edges & WLR_EDGE_LEFT) {
				wlr_scene_node_set_position(&resized->scene_tree->node,
					server->resize_anchor_right - (int)llround(server->last_sent_w * sc),
					resized->scene_tree->node.y);
			}
			if (server->resize_edges & WLR_EDGE_TOP) {
				wlr_scene_node_set_position(&resized->scene_tree->node,
					resized->scene_tree->node.x,
					server->resize_anchor_bottom - (int)llround(server->last_sent_h * sc));
			}
			resized->pre_tile_geo.width = server->last_sent_w;
			resized->pre_tile_geo.height = server->last_sent_h;
			if (out && out->ov_scale > 0.05) {
				struct wlr_box out_box;
				effective_output_box(server, out, &out_box);
				int stride = out->ov_ws_h + out->ov_ws_gap;
				int wy = out->ov_start_y + resized->workspace * stride;
				resized->pre_tile_geo.x = out_box.x + (int)llround((resized->scene_tree->node.x - out->ov_start_x) / out->ov_scale);
				resized->pre_tile_geo.y = out_box.y + (int)llround((resized->scene_tree->node.y - wy) / out->ov_scale);
			}
			resized->has_pre_tile_geo = true;
		} else {
			int bpx, tbh;
			effective_deco_insets(server, resized, &bpx, &tbh);
			if (server->resize_edges & WLR_EDGE_LEFT) {
				wlr_scene_node_set_position(&resized->scene_tree->node,
					server->resize_anchor_right - server->last_sent_w - bpx,
					resized->scene_tree->node.y);
			}
			if (server->resize_edges & WLR_EDGE_TOP) {
				wlr_scene_node_set_position(&resized->scene_tree->node,
					resized->scene_tree->node.x,
					server->resize_anchor_bottom - server->last_sent_h - tbh);
			}
		}
		server->cursor_mode = CURSOR_PASSTHROUGH;
		server->grabbed_toplevel = NULL;
		server->resize_pending = false;
		if (server->overview_mode) layout_overview(server);
		else if (was_tiled) layout_tiling(server, resized);
	} else {
		server->cursor_mode = CURSOR_PASSTHROUGH;
		server->grabbed_toplevel = NULL;
		server->resize_pending = false;
	}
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
		wlr_scene_subsurface_tree_set_clip(&toplevel->content_tree->node, NULL);
		if (!wl_list_empty(&toplevel->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(toplevel->content_tree->children.next, sn, link);
			wlr_scene_subsurface_tree_set_clip(sn, NULL);
		}
		wlr_scene_node_set_enabled(&toplevel->content_tree->node, true);
		wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
		layout_tiling(server, NULL);
		wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
		raise_overlays(server);
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "fleur");
	} else {
		bool tiled_resize = toplevel_is_tiled(toplevel);
		if (tiled_resize) {
			edges &= ~(WLR_EDGE_TOP | WLR_EDGE_BOTTOM);
			if (!(edges & (WLR_EDGE_LEFT | WLR_EDGE_RIGHT))) edges |= WLR_EDGE_RIGHT;
		}
		struct wlr_box geo_box = toplevel->xdg_toplevel->base->geometry;
		struct wm_output *tout = output_for_toplevel(toplevel);
		double sc = 1.0;
		if (server->overview_mode) {
			if (toplevel->ov_win_scale > 0.05) sc = toplevel->ov_win_scale;
			else if (tout && tout->ov_scale > 0.05) sc = tout->ov_scale;
			else sc = 0.44;
		}
		int bpx, tbh;
		effective_deco_insets(server, toplevel, &bpx, &tbh);
		int content_x = toplevel->scene_tree->node.x + bpx;
		int content_y = toplevel->scene_tree->node.y + tbh;
		int raw_cw = geo_box.width > 0 ? geo_box.width : 640;
		int raw_ch = geo_box.height > 0 ? geo_box.height : 400;
		if (tiled_resize && tout) {
			int tile_cw = 0, tile_ch = 0;
			get_tile_content_size(toplevel, tout, &tile_cw, &tile_ch);
			if (tile_cw > 0) raw_cw = tile_cw;
			if (tile_ch > 0) raw_ch = tile_ch;
		}
		int cw = (int)llround(raw_cw * sc);
		int ch = (int)llround(raw_ch * sc);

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
		server->last_sent_w = raw_cw;
		server->last_sent_h = raw_ch;
		server->pending_resize_w = raw_cw;
		server->pending_resize_h = raw_ch;
		server->resize_pending = false;

		wlr_xdg_toplevel_set_resizing(toplevel->xdg_toplevel, true);
		if (server->overview_mode) {
			wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
			raise_overlays(server);
		}
		update_resize_outline(
			server,
			toplevel->scene_tree->node.x,
			toplevel->scene_tree->node.y,
			cw + 2 * bpx,
			ch + tbh + bpx
		);
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, tiled_resize ? "ew-resize" : "se-resize");
	}
}

static double wm_overview_ws_scale_for_toplevel(
	struct wm_server *server,
	struct wm_output *out,
	int ws,
	struct wm_toplevel *dragged,
	int drag_full_w,
	int drag_full_h
) {
	if (!server || !out) return 0.44;
	double base_sc = (out->ov_scale > 0.05) ? out->ov_scale : 0.44;
	int ws_w = out->ov_ws_w > 0 ? out->ov_ws_w : 640;
	int ws_h = out->ov_ws_h > 0 ? out->ov_ws_h : 360;
	int gap_s = (int)llround(TILING_GAP * base_sc);
	if (gap_s < 4) gap_s = 4;
	double sc = base_sc;
	if (out->tiling_mode) {
		int raw_w_sum = drag_full_w > 0 ? drag_full_w : 640;
		int ws_win_cnt = 1;
		struct wm_toplevel *it;
		wl_list_for_each(it, &server->tile_order, tile_link) {
			if (it == dragged || it->minimized || it->closing || output_for_toplevel(it) != out || it->workspace != ws) continue;
			struct wlr_box g = it->xdg_toplevel->base->geometry;
			int fw = g.width > 0 ? g.width : 640;
			if (!(it == server->grabbed_toplevel && server->cursor_mode == CURSOR_RESIZE) &&
			    !it->force_floating && !it->is_fullscreen && !it->maximized) {
				int tile_cw, tile_ch;
				get_tile_content_size(it, out, &tile_cw, &tile_ch);
				fw = tile_cw;
			}
			raw_w_sum += fw;
			ws_win_cnt++;
		}
		int gaps_w = (ws_win_cnt > 1) ? (ws_win_cnt - 1) * gap_s : 0;
		if (raw_w_sum > 0 && (int)llround(raw_w_sum * base_sc) + gaps_w + 2 * gap_s > ws_w) {
			int avail = ws_w - gaps_w - 2 * gap_s;
			if (avail < 60) avail = 60;
			double row_sc = (double)avail / (double)raw_w_sum;
			if (row_sc > base_sc) row_sc = base_sc;
			sc = row_sc;
		}
	}
	int max_sh = ws_h - 2 * gap_s;
	if (max_sh < 24) max_sh = ws_h;
	if (drag_full_h > 0 && drag_full_h * sc > max_sh) {
		sc = (double)max_sh / (double)drag_full_h;
	}
	if (sc < 0.08) sc = 0.08;
	return sc;
}

static double wm_overview_output_ws_scale(
	struct wm_server *server,
	struct wm_output *out,
	struct wm_toplevel *toplevel,
	int full_w,
	int full_h,
	double cursor_y
) {
	int stride = out->ov_ws_h + out->ov_ws_gap;
	int max_ws_idx = out->ov_ws_count;
	if (max_ws_idx >= MAX_WORKSPACES) max_ws_idx = MAX_WORKSPACES - 1;
	double ws_f = (stride > 0)
		? ((cursor_y - (out->ov_start_y + out->ov_ws_h / 2.0)) / (double)stride)
		: (double)toplevel->workspace;
	if (ws_f < 0.0) ws_f = 0.0;
	if (ws_f > (double)max_ws_idx) ws_f = (double)max_ws_idx;
	int ws0 = (int)floor(ws_f);
	int ws1 = (ws0 < max_ws_idx) ? (ws0 + 1) : ws0;
	double frac = ws_f - (double)ws0;
	double sc0 = wm_overview_ws_scale_for_toplevel(server, out, ws0, toplevel, full_w, full_h);
	double sc1 = wm_overview_ws_scale_for_toplevel(server, out, ws1, toplevel, full_w, full_h);
	return sc0 * (1.0 - frac) + sc1 * frac;
}

static double wm_overview_desired_scale_at_cursor(
	struct wm_server *server,
	struct wm_output *primary_out,
	struct wm_toplevel *toplevel,
	int full_w,
	int full_h,
	double cursor_x,
	double cursor_y
) {
	double base_sc = wm_overview_output_ws_scale(server, primary_out, toplevel, full_w, full_h, cursor_y);
	double blend_px = 180.0;
	double best_dist = blend_px;
	struct wm_output *neighbor = NULL;
	struct wm_output *o;
	wl_list_for_each(o, &server->outputs, link) {
		if (o == primary_out || !o->wlr_output || o->ov_ws_h <= 0 || o->ov_ws_count <= 0) continue;
		struct wlr_box ob = {0};
		wlr_output_layout_get_box(server->output_layout, o->wlr_output, &ob);
		if (ob.width <= 0 || ob.height <= 0) continue;
		double dx = 0.0, dy = 0.0;
		if (cursor_x < ob.x) dx = (double)ob.x - cursor_x;
		else if (cursor_x > ob.x + ob.width) dx = cursor_x - (double)(ob.x + ob.width);
		if (cursor_y < ob.y) dy = (double)ob.y - cursor_y;
		else if (cursor_y > ob.y + ob.height) dy = cursor_y - (double)(ob.y + ob.height);
		double dist = hypot(dx, dy);
		if (dist < best_dist) {
			best_dist = dist;
			neighbor = o;
		}
	}
	if (neighbor) {
		double nb_sc = wm_overview_output_ws_scale(server, neighbor, toplevel, full_w, full_h, cursor_y);
		double w = 0.5 * (1.0 - best_dist / blend_px);
		if (w < 0.0) w = 0.0;
		if (w > 0.5) w = 0.5;
		return base_sc * (1.0 - w) + nb_sc * w;
	}
	return base_sc;
}

static void process_cursor_move(struct wm_server *server) {
	struct wm_toplevel *toplevel = server->grabbed_toplevel;
	int nx = (int)(server->cursor->x - server->grab_x);
	int ny = (int)(server->cursor->y - server->grab_y);

	struct wlr_output *cur_wo = wlr_output_layout_output_at(server->output_layout, server->cursor->x, server->cursor->y);
	if (cur_wo) {
		struct wm_output *cur_out = NULL, *o;
		wl_list_for_each(o, &server->outputs, link) {
			if (o->wlr_output == cur_wo) { cur_out = o; break; }
		}
		if (cur_out && cur_out != toplevel->output) {
			struct wm_output *old_out = toplevel->output;
			bool was_tiled = toplevel_is_tiled(toplevel);
			int old_fw = toplevel->frame_w;
			int old_fh = toplevel->frame_h;
			if (!server->overview_mode && !was_tiled && !toplevel->has_pre_tile_geo &&
			    cur_out->tiling_mode && !toplevel->force_floating &&
			    !toplevel->is_fullscreen && !toplevel->maximized) {
				struct wlr_box g = toplevel->xdg_toplevel->base->geometry;
				toplevel->pre_tile_geo.x = toplevel->scene_tree->node.x;
				toplevel->pre_tile_geo.y = toplevel->scene_tree->node.y;
				toplevel->pre_tile_geo.width = g.width > 0 ? g.width : 640;
				toplevel->pre_tile_geo.height = g.height > 0 ? g.height : 400;
				toplevel->has_pre_tile_geo = true;
			}
			toplevel->output = cur_out;
			toplevel->workspace = cur_out->active_ws;
			wlr_scene_subsurface_tree_set_clip(&toplevel->content_tree->node, NULL);
			if (!wl_list_empty(&toplevel->content_tree->children)) {
				struct wlr_scene_node *sn = wl_container_of(toplevel->content_tree->children.next, sn, link);
				wlr_scene_subsurface_tree_set_clip(sn, NULL);
			}
			if (!server->overview_mode) {
				bool now_tiled = toplevel_is_tiled(toplevel);
				int new_cw = 0, new_ch = 0;
				if (toplevel->is_fullscreen) {
					struct wlr_box fb = {0};
					wlr_output_layout_get_box(server->output_layout, cur_out->wlr_output, &fb);
					if (fb.width > 0 && fb.height > 0) {
						new_cw = fb.width;
						new_ch = fb.height;
						wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, new_cw, new_ch);
					}
				} else if (toplevel->maximized) {
					struct wlr_box ob = {0};
					effective_output_box(server, cur_out, &ob);
					if (ob.width > 0 && ob.height > 0) {
						new_cw = ob.width;
						new_ch = ob.height;
						wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, new_cw, new_ch);
					}
				} else if (now_tiled) {
					get_tile_content_size(toplevel, cur_out, &new_cw, &new_ch);
					if (!was_tiled) {
						wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel,
							WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
					}
					wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, new_cw, new_ch);
				} else if (was_tiled) {
					wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, 0);
					if (toplevel->has_pre_tile_geo &&
					    toplevel->pre_tile_geo.width > 0 && toplevel->pre_tile_geo.height > 0) {
						new_cw = toplevel->pre_tile_geo.width;
						new_ch = toplevel->pre_tile_geo.height;
						wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, new_cw, new_ch);
					}
				}
				if (new_cw > 0 && new_ch > 0) {
					wl_display_flush_clients(server->wl_display);
					int bpx = 0, tbh = 0;
					effective_deco_insets(server, toplevel, &bpx, &tbh);
					int new_fw = new_cw + 2 * bpx;
					int new_fh = new_ch + tbh + bpx;
					if (old_fw > 0 && old_fh > 0 && new_fw > 0 && new_fh > 0) {
						if (server->grab_x > 0 && server->grab_x < old_fw) {
							server->grab_x = server->grab_x * ((double)new_fw / (double)old_fw);
						} else if (server->grab_x >= old_fw) {
							server->grab_x = new_fw - 16;
						}
						if (server->grab_y > 0 && server->grab_y < old_fh) {
							server->grab_y = server->grab_y * ((double)new_fh / (double)old_fh);
						} else if (server->grab_y >= old_fh) {
							server->grab_y = new_fh - 16;
						}
						if (server->grab_x < 0) server->grab_x = 0;
						if (server->grab_y < 0) server->grab_y = 0;
						nx = (int)(server->cursor->x - server->grab_x);
						ny = (int)(server->cursor->y - server->grab_y);
					}
				}
			}
			update_toplevel_decorations(toplevel);
			if (server->overview_mode) {
				layout_overview(server);
				rescale_grab_after_resize(server, toplevel, old_fw, old_fh);
				nx = (int)(server->cursor->x - server->grab_x);
				ny = (int)(server->cursor->y - server->grab_y);
			} else if ((old_out && old_out->tiling_mode) || cur_out->tiling_mode) {
				layout_tiling(server, NULL);
			}
		}
	}

	if (server->overview_mode && toplevel->xdg_toplevel && toplevel->xdg_toplevel->base) {
		struct wm_output *ov_out = output_for_toplevel(toplevel);
		if (ov_out && ov_out->ov_ws_h > 0 && ov_out->ov_ws_count > 0) {
			struct wlr_box out_box = {0};
			effective_output_box(server, ov_out, &out_box);
			struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
			struct wlr_surface *surf = toplevel->xdg_toplevel->base->surface;
			int surf_w = surf ? surf->current.width : 0;
			int surf_h = surf ? surf->current.height : 0;
			int full_w = geo.width > 0 ? geo.width : (surf_w > 0 ? surf_w : 640);
			int full_h = geo.height > 0 ? geo.height : (surf_h > 0 ? surf_h : 400);
			if (surf_w > 0 && geo.x >= 0 && geo.x < surf_w && full_w > surf_w - geo.x) full_w = surf_w - geo.x;
			if (surf_h > 0 && geo.y >= 0 && geo.y < surf_h && full_h > surf_h - geo.y) full_h = surf_h - geo.y;
			if (ov_out->tiling_mode && !toplevel->force_floating && !toplevel->is_fullscreen && !toplevel->maximized) {
				int tile_cw, tile_ch;
				get_tile_content_size(toplevel, ov_out, &tile_cw, &tile_ch);
				if (full_w > tile_cw) full_w = tile_cw;
				if (full_h > tile_ch) full_h = tile_ch;
			}
			int stride = ov_out->ov_ws_h + ov_out->ov_ws_gap;
			double desired_sc = wm_overview_desired_scale_at_cursor(server, ov_out, toplevel, full_w, full_h, server->cursor->x, server->cursor->y);
			double cur_sc = (toplevel->ov_win_scale > 0.05) ? toplevel->ov_win_scale : ov_out->ov_scale;
			if (toplevel->ov_win_scale <= 0.05 || fabs(desired_sc - cur_sc) > 0.002) {
				double new_sc = (toplevel->ov_win_scale <= 0.05) ? desired_sc : (cur_sc + (desired_sc - cur_sc) * 0.35);
				int old_fw = toplevel->frame_w;
				int old_fh = toplevel->frame_h;
				apply_overview_window_geometry(server, toplevel, new_sc, full_w, full_h, true);
				rescale_grab_after_resize(server, toplevel, old_fw, old_fh);
				nx = (int)(server->cursor->x - server->grab_x);
				ny = (int)(server->cursor->y - server->grab_y);
			}
			if (ov_out->tiling_mode && stride > 0) {
				int rel_y = (int)server->cursor->y - ov_out->ov_start_y;
				int hover_ws = (rel_y < 0) ? 0 : (rel_y / stride);
				if (hover_ws < 0) hover_ws = 0;
				if (hover_ws >= MAX_WORKSPACES) hover_ws = MAX_WORKSPACES - 1;
				int hover_idx = 0;
				double drop_cx = server->cursor->x;
				struct wm_toplevel *other;
				wl_list_for_each(other, &server->tile_order, tile_link) {
					if (other == toplevel || other->minimized || other->closing || output_for_toplevel(other) != ov_out || other->workspace != hover_ws) continue;
					double ocx = other->target_x + other->frame_w / 2.0;
					if (drop_cx >= ocx) hover_idx++;
				}
				if (server->ov_preview_out != ov_out || server->ov_preview_ws != hover_ws || server->ov_preview_idx != hover_idx) {
					server->ov_preview_out = ov_out;
					server->ov_preview_ws = hover_ws;
					server->ov_preview_idx = hover_idx;
					layout_overview(server);
				}
			}
		}
	}
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
	wlr_scene_node_set_enabled(&toplevel->content_tree->node, true);
	wlr_scene_node_set_position(&toplevel->scene_tree->node, nx, ny);
	wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
	raise_overlays(server);

	if (!server->overview_mode && toplevel_is_tiled(toplevel)) {
		double cx = nx + toplevel->frame_w / 2.0;
		struct wm_output *tout = output_for_toplevel(toplevel);
		struct wm_toplevel *left = NULL;
		for (struct wl_list *it = toplevel->tile_link.prev; it != &server->tile_order; it = it->prev) {
			struct wm_toplevel *cand = wl_container_of(it, cand, tile_link);
			if (!cand->minimized && !cand->closing && !cand->force_floating && !cand->is_fullscreen && !cand->maximized &&
			    output_for_toplevel(cand) == tout && cand->workspace == toplevel->workspace) {
				left = cand;
				break;
			}
		}
		if (left && cx < left->scene_tree->node.x + left->frame_w / 2.0) {
			wl_list_remove(&toplevel->tile_link);
			wl_list_insert(left->tile_link.prev, &toplevel->tile_link);
			layout_tiling(server, toplevel);
			wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
			wlr_scene_node_set_position(&toplevel->scene_tree->node, nx, ny);
			wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
			raise_overlays(server);
			toplevel->animating_pos = false;
			return;
		}
		struct wm_toplevel *right = NULL;
		for (struct wl_list *it = toplevel->tile_link.next; it != &server->tile_order; it = it->next) {
			struct wm_toplevel *cand = wl_container_of(it, cand, tile_link);
			if (!cand->minimized && !cand->closing && !cand->force_floating && !cand->is_fullscreen && !cand->maximized &&
			    output_for_toplevel(cand) == tout && cand->workspace == toplevel->workspace) {
				right = cand;
				break;
			}
		}
		if (right && cx > right->scene_tree->node.x + right->frame_w / 2.0) {
			wl_list_remove(&toplevel->tile_link);
			wl_list_insert(&right->tile_link, &toplevel->tile_link);
			layout_tiling(server, toplevel);
			wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
			wlr_scene_node_set_position(&toplevel->scene_tree->node, nx, ny);
			wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
			raise_overlays(server);
			toplevel->animating_pos = false;
		}
	}
}

static void process_cursor_resize(struct wm_server *server) {
	int bpx, tbh;
	effective_deco_insets(server, server->grabbed_toplevel, &bpx, &tbh);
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

	struct wm_output *rtout = output_for_toplevel(server->grabbed_toplevel);
	double sc = 1.0;
	if (server->overview_mode) {
		if (server->grabbed_toplevel->ov_win_scale > 0.05) sc = server->grabbed_toplevel->ov_win_scale;
		else if (rtout && rtout->ov_scale > 0.05) sc = rtout->ov_scale;
		else sc = 0.44;
	}
	bool is_tiled = toplevel_is_tiled(server->grabbed_toplevel);
	int tiled_w_unscaled = 0;
	int tiled_h_unscaled = 0;
	if (is_tiled) {
		new_top = cur_y;
		new_bottom = cur_y + server->grab_geobox.height;
		if (rtout) {
			struct wlr_box ob;
			effective_output_box(server, rtout, &ob);
			int max_w = ob.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			if (max_w < 120) max_w = 120;
			int w = (int)llround((new_right - new_left) / sc);
			if (w < 120) w = 120;
			if (w > max_w) w = max_w;
			tiled_w_unscaled = w;
			int tile_cw = 0, tile_ch = 0;
			get_tile_content_size(server->grabbed_toplevel, rtout, &tile_cw, &tile_ch);
			tiled_h_unscaled = tile_ch > 0 ? tile_ch : (int)llround(server->grab_geobox.height / sc);
			int w_vis = (int)llround(w * sc);
			if (server->resize_edges & WLR_EDGE_LEFT) new_left = new_right - w_vis;
			else new_right = new_left + w_vis;
		}
	} else if (server->overview_mode) {
		if (rtout) {
			int wy = rtout->ov_start_y + server->grabbed_toplevel->workspace * (rtout->ov_ws_h + rtout->ov_ws_gap);
			if (new_left < rtout->ov_start_x) new_left = rtout->ov_start_x;
			if (new_right > rtout->ov_start_x + rtout->ov_ws_w) new_right = rtout->ov_start_x + rtout->ov_ws_w;
			if (new_top < wy) new_top = wy;
			if (new_bottom > wy + rtout->ov_ws_h) new_bottom = wy + rtout->ov_ws_h;
		}
	} else {
		if (rtout) {
			struct wlr_box ob;
			wlr_output_layout_get_box(server->output_layout, rtout->wlr_output, &ob);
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

	if (is_tiled && tiled_w_unscaled > 0) {
		server->pending_resize_w = tiled_w_unscaled;
		server->pending_resize_h = tiled_h_unscaled;
	} else {
		server->pending_resize_w = (int)llround(new_width / sc);
		server->pending_resize_h = (int)llround(new_height / sc);
	}
	server->resize_pending = true;

}

static void update_pointer_constraint(struct wm_server *server);

static void handle_constraint_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_server *server = wl_container_of(listener, server, constraint_commit);
	update_pointer_constraint(server);
}

static void warp_cursor_on_unlock(struct wm_server *server, struct wlr_pointer_constraint_v1 *c) {
	if (!server || !server->cursor || !server->seat || !c) return;
	if (c->type != WLR_POINTER_CONSTRAINT_V1_LOCKED) {
		server->has_lock_saved = false;
		return;
	}
	double wx = 0.0, wy = 0.0;
	int lx = 0, ly = 0, sw = 0, sh = 0;
	bool have_box = false;
	bool have_pos = false;
	if (c->surface) {
		struct wlr_surface *root = wlr_surface_get_root_surface(c->surface);
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (t->xdg_toplevel && t->xdg_toplevel->base && t->content_tree &&
			    (t->xdg_toplevel->base->surface == c->surface || t->xdg_toplevel->base->surface == root)) {
				wlr_scene_node_coords(&t->content_tree->node, &lx, &ly);
				sw = c->surface->current.width;
				sh = c->surface->current.height;
				have_box = (sw > 0 && sh > 0);
				break;
			}
		}
	}
	if (c->current.cursor_hint.enabled && have_box) {
		wx = lx + c->current.cursor_hint.x;
		wy = ly + c->current.cursor_hint.y;
		have_pos = true;
	} else if (server->has_lock_saved) {
		wx = server->lock_saved_x;
		wy = server->lock_saved_y;
		have_pos = true;
	}
	server->has_lock_saved = false;
	if (have_pos) {
		if (have_box) {
			if (wx < lx) wx = lx;
			if (wy < ly) wy = ly;
			if (wx > lx + sw - 1) wx = lx + sw - 1;
			if (wy > ly + sh - 1) wy = ly + sh - 1;
		}
		wlr_cursor_warp(server->cursor, NULL, wx, wy);
		if (have_box && server->seat->pointer_state.focused_surface == c->surface) {
			wlr_seat_pointer_notify_motion(server->seat, (uint32_t)monotonic_ms(), wx - lx, wy - ly);
		}
	}
}

static void handle_constraint_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_server *server = wl_container_of(listener, server, constraint_destroy);
	struct wlr_pointer_constraint_v1 *old = server->active_constraint;
	wl_list_remove(&server->constraint_destroy.link);
	wl_list_remove(&server->constraint_commit.link);
	server->active_constraint = NULL;
	warp_cursor_on_unlock(server, old);
}

static void update_pointer_constraint(struct wm_server *server) {
	if (!server->pointer_constraints || !server->seat) return;
	struct wlr_surface *focused = server->seat->pointer_state.focused_surface;
	struct wlr_pointer_constraint_v1 *next = NULL;
	bool overlay_blocking = server->overview_mode || server->launcher_active ||
		server->switcher_active || server->pk_active || server->pm_active ||
		server->cc_active || server->vol_active || server->cal_active || server->sys_active || server->min_active || server->screenshot_mode ||
		server->cursor_mode != CURSOR_PASSTHROUGH;
	if (!overlay_blocking && focused) {
		next = wlr_pointer_constraints_v1_constraint_for_surface(
			server->pointer_constraints, focused, server->seat);
	}
	if (!overlay_blocking && !next) {
		struct wlr_surface *kbd_focused = server->seat->keyboard_state.focused_surface;
		if (kbd_focused && kbd_focused != focused) {
			struct wlr_pointer_constraint_v1 *kc = wlr_pointer_constraints_v1_constraint_for_surface(
				server->pointer_constraints, kbd_focused, server->seat);
			if (kc) {
				struct wm_toplevel *kt;
				wl_list_for_each(kt, &server->toplevels, link) {
					if (kt->xdg_toplevel && kt->xdg_toplevel->base &&
					    kt->xdg_toplevel->base->surface == kbd_focused &&
					    kt->content_tree && !kt->minimized && !kt->closing) {
						int lx = 0, ly = 0;
						wlr_scene_node_coords(&kt->content_tree->node, &lx, &ly);
						double sx = kbd_focused->current.width * 0.5;
						double sy = kbd_focused->current.height * 0.5;
						if (kc->type == WLR_POINTER_CONSTRAINT_V1_LOCKED &&
						    kc->current.cursor_hint.enabled) {
							sx = kc->current.cursor_hint.x;
							sy = kc->current.cursor_hint.y;
						} else {
							pixman_box32_t ext = kc->region.extents;
							if (ext.x2 > ext.x1 && ext.y2 > ext.y1) {
								sx = (ext.x1 + ext.x2) * 0.5;
								sy = (ext.y1 + ext.y2) * 0.5;
							}
						}
						if (sx < 0.0) sx = 0.0;
						if (sy < 0.0) sy = 0.0;
						if (kbd_focused->current.width > 1 && sx > kbd_focused->current.width - 1.0) sx = kbd_focused->current.width - 1.0;
						if (kbd_focused->current.height > 1 && sy > kbd_focused->current.height - 1.0) sy = kbd_focused->current.height - 1.0;
						wlr_cursor_warp(server->cursor, NULL, lx + sx, ly + sy);
						wlr_seat_pointer_notify_enter(server->seat, kbd_focused, sx, sy);
						wlr_seat_pointer_notify_frame(server->seat);
						next = kc;
						break;
					}
				}
			}
		}
	}
	if (next == server->active_constraint) return;
	if (server->active_constraint) {
		struct wlr_pointer_constraint_v1 *old = server->active_constraint;
		wl_list_remove(&server->constraint_destroy.link);
		wl_list_remove(&server->constraint_commit.link);
		wlr_pointer_constraint_v1_send_deactivated(old);
		server->active_constraint = NULL;
		warp_cursor_on_unlock(server, old);
	}
	if (next) {
		server->active_constraint = next;
		if (next->type == WLR_POINTER_CONSTRAINT_V1_LOCKED) {
			server->lock_saved_x = server->cursor->x;
			server->lock_saved_y = server->cursor->y;
			server->has_lock_saved = true;
		}
		server->constraint_destroy.notify = handle_constraint_destroy;
		wl_signal_add(&next->events.destroy, &server->constraint_destroy);
		server->constraint_commit.notify = handle_constraint_commit;
		wl_signal_add(&next->surface->events.commit, &server->constraint_commit);
		wlr_pointer_constraint_v1_send_activated(next);
	}
}

static void handle_new_pointer_constraint(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, new_pointer_constraint);
	(void)data;
	update_pointer_constraint(server);
}

static void process_cursor_motion(struct wm_server *server, uint32_t time) {
	if (server->lock_active || server->lock_closing) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		return;
	}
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
	if (server->switcher_active) return;
	if (server->color_picker_mode) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "crosshair");
		return;
	}
	if (server->pm_active && server->pm_tree) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		int nh = -1;
		if (mx >= server->pm_x + 12 && mx < server->pm_x + server->pm_w - 12 &&
		    my >= server->pm_y + 44 && my < server->pm_y + 44 + 3 * 42) {
			int ly = (my - (server->pm_y + 44)) % 42;
			int row = (my - (server->pm_y + 44)) / 42;
			if (row >= 0 && row < 3 && ly < 36) nh = row;
		}
		if (nh != server->pm_sel) {
			server->pm_sel = nh;
			render_power_menu_ui(server);
		}
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		return;
	}
	if (server->pk_active && server->pk_tree) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		return;
	}
	if (server->vol_active && server->vol_tree) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (server->vol_drag_row >= 0) {
			int lx = mx - server->vol_x;
			int sw = server->vol_w - 32;
			int pct = sw > 0 ? ((lx - 16) * 100) / sw : 0;
			apply_mixer_row_volume(server, server->vol_drag_row, pct);
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
			return;
		}
		int nh = -1;
		if (mx >= server->vol_x && mx < server->vol_x + server->vol_w &&
		    my >= server->vol_y && my < server->vol_y + server->vol_h) {
			int lx = mx - server->vol_x;
			int ly = my - server->vol_y;
			pthread_mutex_lock(&server->cc_mutex);
			int sc = server->vol_stream_count;
			int oc = server->vol_out_count;
			pthread_mutex_unlock(&server->cc_mutex);
			int row_cnt = 2 + sc;
			for (int r = 0; r < row_cnt; r++) {
				int ry = 42 + r * 46;
				if (ly >= ry - 4 && ly < ry + 20 && lx >= server->vol_w - 46 && lx < server->vol_w - 14) {
					nh = r;
					break;
				}
			}
			if (nh < 0 && oc > 0) {
				int apps_h = sc > 0 ? sc * 46 : 24;
				int out_y0 = 138 + apps_h + 6;
				for (int i = 0; i < oc; i++) {
					int dy = out_y0 + 22 + i * 32;
					if (ly >= dy - 2 && ly < dy + 24 && lx >= 14 && lx < server->vol_w - 14) {
						nh = 20 + i;
						break;
					}
				}
			}
		}
		if (nh != server->vol_hover_btn) {
			server->vol_hover_btn = nh;
			render_volume_panel_ui(server);
		}
		if (mx >= server->vol_x && mx < server->vol_x + server->vol_w &&
		    my >= server->vol_y && my < server->vol_y + server->vol_h) {
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
			return;
		}
	}
	if (server->min_active && server->min_tree) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->min_x && mx < server->min_x + server->min_w &&
		    my >= server->min_y && my < server->min_y + server->min_h) {
			int row = (my - (server->min_y + 42)) / 34;
			struct wm_toplevel *items[16];
			int cnt = collect_minimized_toplevels(server, items, 16);
			int show_cnt = cnt > 8 ? 8 : cnt;
			if (row >= 0 && row < show_cnt && row != server->min_sel) {
				server->min_sel = row;
				render_minimized_menu_ui(server);
			}
		}
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		return;
	}
	if (server->cal_active && server->cal_tree) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		int nh = -1;
		if (mx >= server->cal_x && mx < server->cal_x + server->cal_w &&
		    my >= server->cal_y && my < server->cal_y + server->cal_h) {
			int lx = mx - server->cal_x;
			int ly = my - server->cal_y;
			if (ly >= 11 && ly < 43) {
				if (lx >= 12 && lx < 50) nh = 0;
				else if (lx >= server->cal_w - 50 && lx < server->cal_w - 12) nh = 1;
			}
		}
		if (nh != server->cal_hover_btn) {
			server->cal_hover_btn = nh;
			render_calendar_panel_ui(server);
		}
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
	}
	if (server->cc_active && server->cc_tree) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (server->cc_scroll_drag != 0) {
			int ly = my - server->cc_y;
			if (cc_update_scroll_from_y(server, server->cc_scroll_drag, ly)) {
				render_control_center_ui(server);
			}
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
			return;
		}
		int nh = -1;
		int nh_sb = 0;
		if (mx >= server->cc_x && mx < server->cc_x + server->cc_w &&
		    my >= server->cc_y && my < server->cc_y + server->cc_h) {
			int lx = mx - server->cc_x;
			int ly = my - server->cc_y;
			int half_w = (server->cc_w - 36) / 2;
			int col2_x = 14 + half_w + 8;
			pthread_mutex_lock(&server->cc_mutex);
			int wc = server->wifi_count;
			pthread_mutex_unlock(&server->cc_mutex);
			if (wc > 4 && lx >= server->cc_w - 16 && ly >= 164 && ly < 320) {
				nh_sb = 1;
			} else if (server->notif_count > 3 && lx >= server->cc_w - 16 && ly >= 354 && ly < 520) {
				nh_sb = 2;
			} else if (ly >= 42 && ly < 80) {
				if (lx >= 14 && lx < 14 + half_w) nh = 0;
				else if (lx >= col2_x && lx < col2_x + half_w) nh = 1;
			} else if (ly >= 88 && ly < 126) {
				if (lx >= 14 && lx < 14 + half_w) nh = 2;
				else if (lx >= col2_x && lx < col2_x + half_w) nh = 3;
			} else if (ly >= 168 && ly < 320 && lx >= 14 && lx < server->cc_w - (wc > 4 ? 18 : 14)) {
				int row = (ly - 168) / 38;
				if (row >= 0 && row < 4) nh = 10 + row;
			} else if (ly >= 358 && ly < 520 && lx >= 14 && lx < server->cc_w - (server->notif_count > 3 ? 18 : 14)) {
				int row = (ly - 358) / 54;
				if (row >= 0 && row < 3) nh = 30 + row;
			}
		}
		int prev_hover = server->cc_hover_btn;
		int prev_sb = server->cc_hover_sb;
		bool need_redraw = false;
		if (nh != prev_hover) {
			server->cc_hover_btn = nh;
			if (nh >= 10 || prev_hover >= 10) need_redraw = true;
			start_anim_loop(server);
		}
		if (nh_sb != prev_sb) {
			server->cc_hover_sb = nh_sb;
			need_redraw = true;
		}
		if (need_redraw) render_control_center_ui(server);
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		return;
	}
	if (server->tray_menu_active && server->tray_menu_tree) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		int nsel = -1;
		if (mx >= server->tray_menu_x && mx < server->tray_menu_x + server->tray_menu_w &&
		    my >= server->tray_menu_y + 8 && my < server->tray_menu_y + server->tray_menu_h - 8) {
			int row = (my - (server->tray_menu_y + 8)) / 32;
			if (row >= 0 && row < server->tray_menu_count &&
			    !server->tray_menu_items[row].separator &&
			    server->tray_menu_items[row].enabled) {
				nsel = row;
			}
		}
		if (nsel != server->tray_menu_sel) {
			server->tray_menu_sel = nsel;
			render_tray_menu_ui(server);
		}
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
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
	if (!server->lock_active && !server->lock_closing && !server->screenshot_mode && !server->color_picker_mode &&
	    server->notif_tree && !server->notif_closing && server->notif_hit_count > 0) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		for (int k = 0; k < server->notif_hit_count; k++) {
			if (mx >= server->notif_hits[k].x && mx < server->notif_hits[k].x + server->notif_hits[k].w &&
			    my >= server->notif_hits[k].y && my < server->notif_hits[k].y + server->notif_hits[k].h) {
				wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
				wlr_seat_pointer_clear_focus(server->seat);
				return;
			}
		}
	}
	if (server->desktop_menu_active && server->desktop_menu_tree) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		int nsel = -1;
		if (mx >= server->desktop_menu_x && mx < server->desktop_menu_x + server->desktop_menu_w &&
		    my >= server->desktop_menu_y + 8 && my < server->desktop_menu_y + server->desktop_menu_h - 8) {
			int row = (my - (server->desktop_menu_y + 8)) / 32;
			if (row >= 0 && row < server->desktop_menu_count && server->desktop_menu_enabled[row]) {
				nsel = row;
			}
		}
		if (nsel != server->desktop_menu_sel) {
			server->desktop_menu_sel = nsel;
			render_desktop_menu_ui(server);
		}
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		return;
	}
	if (server->desktop_dragging) {
		double dx = server->cursor->x - server->desktop_drag_last_x;
		double dy = server->cursor->y - server->desktop_drag_last_y;
		server->desktop_drag_last_x = server->cursor->x;
		server->desktop_drag_last_y = server->cursor->y;
		server->desktop_drag_acc_x += dx;
		server->desktop_drag_acc_y += dy;
		int ix = (int)trunc(server->desktop_drag_acc_x);
		int iy = (int)trunc(server->desktop_drag_acc_y);
		if (ix != 0 || iy != 0) {
			server->desktop_drag_acc_x -= ix;
			server->desktop_drag_acc_y -= iy;
			for (int i = 0; i < server->desktop_item_count; i++) {
				if (!server->desktop_items[i].selected) continue;
				server->desktop_items[i].x += ix;
				server->desktop_items[i].y += iy;
				struct wm_output *io = server->desktop_items[i].output;
				int ws_off = io ? (io->active_ws * io->desktop_ws_stride - (int)llround(io->ws_scroll_y)) : 0;
				if (server->desktop_items[i].tree) {
					wlr_scene_node_set_position(&server->desktop_items[i].tree->node,
						server->desktop_items[i].x, server->desktop_items[i].y - ws_off);
					wlr_scene_node_raise_to_top(&server->desktop_items[i].tree->node);
				}
			}
		}
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		int nhov = -1;
		for (int i = server->desktop_item_count - 1; i >= 0; i--) {
			if (server->desktop_items[i].selected || !server->desktop_items[i].is_dir) continue;
			if (mx >= server->desktop_items[i].x &&
			    mx < server->desktop_items[i].x + server->desktop_items[i].cell_w &&
			    my >= server->desktop_items[i].y &&
			    my < server->desktop_items[i].y + server->desktop_items[i].cell_h) {
				nhov = i;
				break;
			}
		}
		double dsx, dsy;
		struct wlr_surface *dsurf = NULL;
		struct wm_toplevel *dtl = desktop_toplevel_at(server, server->cursor->x, server->cursor->y, &dsurf, &dsx, &dsy);
		if (server->drag_icon_tree) {
			wlr_scene_node_set_position(&server->drag_icon_tree->node, 0, 0);
			for (int i = 0; i < server->desktop_item_count; i++) {
				if (server->desktop_drag_previews[i]) {
					wlr_scene_node_set_position(&server->desktop_drag_previews[i]->node,
						server->desktop_items[i].x, server->desktop_items[i].y);
				}
			}
			wlr_scene_node_raise_to_top(&server->drag_icon_tree->node);
		}
		if (dtl != NULL && dsurf != NULL) {
			nhov = -1;
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "copy");
		} else {
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		}
		if (nhov != server->desktop_drop_hover_idx) {
			int prev = server->desktop_drop_hover_idx;
			server->desktop_drop_hover_idx = nhov;
			if (prev >= 0 && prev < server->desktop_item_count && !server->desktop_items[prev].selected) {
				desktop_update_item_selection(server, prev);
			}
			if (nhov >= 0) {
				if (server->desktop_items[nhov].sel_bg)
					wlr_scene_node_set_enabled(&server->desktop_items[nhov].sel_bg->node, true);
				for (int b = 0; b < 4; b++) {
					if (server->desktop_items[nhov].sel_bdr[b])
						wlr_scene_node_set_enabled(&server->desktop_items[nhov].sel_bdr[b]->node, true);
				}
			}
		}
		return;
	}
	if (server->desktop_rubber_banding) {
		server->desktop_rb_x2 = (int)llround(server->cursor->x);
		server->desktop_rb_y2 = (int)llround(server->cursor->y);
		desktop_update_rubber_band(server);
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

	bool any_anim = false;
	struct wm_output *so;
	wl_list_for_each(so, &server->outputs, link) {
		if (so->scroll_animating || so->ws_scroll_animating) {
			any_anim = true;
			break;
		}
	}
	if (!any_anim) {
		struct wm_toplevel *at;
		wl_list_for_each(at, &server->toplevels, link) {
			if (at->animating_pos || at->animating_tile_w) {
				any_anim = true;
				break;
			}
		}
	}
	struct wm_toplevel *cur_focused = focused_wm_toplevel(server);
	bool floating_focused = (cur_focused && !toplevel_is_tiled(cur_focused));
	bool same_output = (!cur_focused || (toplevel && output_for_toplevel(toplevel) == output_for_toplevel(cur_focused)));
	if (!server->overview_mode && !server->switcher_active && !any_anim && !floating_focused && same_output &&
	    !server->seat->drag &&
	    toplevel != NULL && toplevel != server->last_hover_toplevel &&
	    toplevel_is_tiled(toplevel) && !toplevel->active && !toplevel->minimized) {
		focus_toplevel_ex(toplevel, false);
	}
	server->last_hover_toplevel = toplevel;

	if (!toplevel || !surface) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
	}
	if (server->seat->drag) {
		if (server->drag_icon_tree) {
			wlr_scene_node_set_position(&server->drag_icon_tree->node,
				(int)llround(server->cursor->x), (int)llround(server->cursor->y));
			wlr_scene_node_raise_to_top(&server->drag_icon_tree->node);
		}
		if (surface == NULL && toplevel == NULL && server->seat->drag->source &&
		    server->cfg.desktop_icons_enabled && !server->desktop_icons_hidden) {
			char **pmime;
			bool has_uri = false;
			wl_array_for_each(pmime, &server->seat->drag->source->mime_types) {
				if (*pmime && strcmp(*pmime, "text/uri-list") == 0) {
					has_uri = true;
					break;
				}
			}
			if (has_uri) {
				wlr_seat_pointer_notify_clear_focus(server->seat);
				wlr_data_source_accept(server->seat->drag->source, 0, "text/uri-list");
				struct wlr_keyboard *dkb = wlr_seat_get_keyboard(server->seat);
				uint32_t dmods = dkb ? wlr_keyboard_get_modifiers(dkb) : 0;
				enum wl_data_device_manager_dnd_action dact =
					((server->seat->drag->source->actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE) &&
					 (dmods & WLR_MODIFIER_SHIFT))
					? WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE
					: WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
				wlr_data_source_dnd_action(server->seat->drag->source, dact);
				wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "copy");
				return;
			}
		}
	}
	if (server->overview_mode) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		wlr_seat_pointer_clear_focus(server->seat);
	} else if (surface) {
		if (server->seat->pointer_state.focused_surface != surface) {
			server->client_cursor_hidden = false;
		}
		wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
		wlr_seat_pointer_notify_motion(server->seat, time, sx, sy);
	} else {
		server->client_cursor_hidden = false;
		wlr_seat_pointer_notify_clear_focus(server->seat);
	}
	update_pointer_constraint(server);
}

static void server_cursor_motion(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, cursor_motion);
	if (server->session && !server->session->active) return;
	struct wlr_pointer_motion_event *event = data;
	server->user_pointer_active = true;
	if (server->relative_pointer_mgr && !server->screenshot_mode && !server->color_picker_mode && !server->lock_active) {
		wlr_relative_pointer_manager_v1_send_relative_motion(
			server->relative_pointer_mgr,
			server->seat,
			(uint64_t)event->time_msec * 1000,
			event->delta_x, event->delta_y,
			event->unaccel_dx, event->unaccel_dy
		);
	}
	update_pointer_constraint(server);
	if (server->active_constraint &&
	    server->active_constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED) {
		return;
	}
	double dx = event->delta_x;
	double dy = event->delta_y;
	if (server->active_constraint &&
	    server->active_constraint->type == WLR_POINTER_CONSTRAINT_V1_CONFINED &&
	    server->active_constraint->surface) {
		struct wlr_surface *csurf = server->active_constraint->surface;
		struct wlr_surface *hit = NULL;
		double sx = 0.0, sy = 0.0;
		desktop_toplevel_at(server, server->cursor->x, server->cursor->y, &hit, &sx, &sy);
		if (hit != csurf) {
			struct wm_toplevel *t;
			wl_list_for_each(t, &server->toplevels, link) {
				if (t->xdg_toplevel && t->xdg_toplevel->base &&
				    t->xdg_toplevel->base->surface == csurf) {
					int lx = 0, ly = 0;
					wlr_scene_node_coords(&t->content_tree->node, &lx, &ly);
					sx = server->cursor->x - lx;
					sy = server->cursor->y - ly;
					break;
				}
			}
		}
		double min_x = 0.0, min_y = 0.0;
		double max_x = csurf->current.width > 1 ? csurf->current.width - 1.0 : 0.0;
		double max_y = csurf->current.height > 1 ? csurf->current.height - 1.0 : 0.0;
		pixman_box32_t ext = server->active_constraint->region.extents;
		if (ext.x2 > ext.x1 && ext.y2 > ext.y1) {
			min_x = ext.x1;
			min_y = ext.y1;
			max_x = ext.x2 > ext.x1 + 1 ? ext.x2 - 1.0 : ext.x1;
			max_y = ext.y2 > ext.y1 + 1 ? ext.y2 - 1.0 : ext.y1;
		}
		double nx = sx + dx;
		double ny = sy + dy;
		if (nx < min_x) nx = min_x;
		if (nx > max_x) nx = max_x;
		if (ny < min_y) ny = min_y;
		if (ny > max_y) ny = max_y;
		dx = nx - sx;
		dy = ny - sy;
		struct wm_toplevel *ft;
		wl_list_for_each(ft, &server->toplevels, link) {
			if (ft->is_fullscreen && ft->xdg_toplevel && ft->xdg_toplevel->base &&
			    ft->xdg_toplevel->base->surface == csurf) {
				struct wm_output *fout = output_for_toplevel(ft);
				if (fout && fout->wlr_output) {
					struct wlr_box fob = {0};
					wlr_output_layout_get_box(server->output_layout, fout->wlr_output, &fob);
					if (fob.width > 0 && fob.height > 0) {
						double fx = server->cursor->x + dx;
						double fy = server->cursor->y + dy;
						if (fx < fob.x) fx = fob.x;
						if (fx > fob.x + fob.width - 1.0) fx = fob.x + fob.width - 1.0;
						if (fy < fob.y) fy = fob.y;
						if (fy > fob.y + fob.height - 1.0) fy = fob.y + fob.height - 1.0;
						dx = fx - server->cursor->x;
						dy = fy - server->cursor->y;
					}
				}
				break;
			}
		}
	}
	if (server->cursor_mode == CURSOR_RESIZE && server->grabbed_toplevel) {
		struct wm_output *rout = output_for_toplevel(server->grabbed_toplevel);
		if (rout && rout->wlr_output) {
			struct wlr_box rob = {0};
			wlr_output_layout_get_box(server->output_layout, rout->wlr_output, &rob);
			if (rob.width > 0 && rob.height > 0) {
				double nx = server->cursor->x + dx;
				double ny = server->cursor->y + dy;
				if (nx < rob.x) nx = rob.x;
				if (nx > rob.x + rob.width - 1) nx = rob.x + rob.width - 1;
				if (ny < rob.y) ny = rob.y;
				if (ny > rob.y + rob.height - 1) ny = rob.y + rob.height - 1;
				dx = nx - server->cursor->x;
				dy = ny - server->cursor->y;
			}
		}
	}
	wlr_cursor_move(server->cursor, &event->pointer->base, dx, dy);
	process_cursor_motion(server, event->time_msec);
}

static void server_cursor_motion_absolute(
	struct wl_listener *listener,
	void *data
) {
	struct wm_server *server = wl_container_of(listener, server, cursor_motion_absolute);
	if (server->session && !server->session->active) return;
	struct wlr_pointer_motion_absolute_event *event = data;
	server->user_pointer_active = true;
	update_pointer_constraint(server);
	if (server->active_constraint &&
	    server->active_constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED) {
		return;
	}
	wlr_cursor_warp_absolute(server->cursor, &event->pointer->base, event->x, event->y);
	if (server->cursor_mode == CURSOR_RESIZE && server->grabbed_toplevel) {
		struct wm_output *rout = output_for_toplevel(server->grabbed_toplevel);
		if (rout && rout->wlr_output) {
			struct wlr_box rob = {0};
			wlr_output_layout_get_box(server->output_layout, rout->wlr_output, &rob);
			if (rob.width > 0 && rob.height > 0) {
				double nx = server->cursor->x;
				double ny = server->cursor->y;
				if (nx < rob.x) nx = rob.x;
				if (nx > rob.x + rob.width - 1) nx = rob.x + rob.width - 1;
				if (ny < rob.y) ny = rob.y;
				if (ny > rob.y + rob.height - 1) ny = rob.y + rob.height - 1;
				if (nx != server->cursor->x || ny != server->cursor->y) {
					wlr_cursor_warp_closest(server->cursor, NULL, nx, ny);
				}
			}
		}
	}
	process_cursor_motion(server, event->time_msec);
}

static bool handle_decoration_click(
	struct wm_toplevel *toplevel,
	uint32_t button
) {
	if (button != BTN_LEFT || toplevel_is_tiled(toplevel) || toplevel->server->overview_mode) return false;
	struct wm_server *server = toplevel->server;
	int bpx, tbh;
	effective_deco_insets(server, toplevel, &bpx, &tbh);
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

typedef int (*sdbus_msg_cb_t)(void *m, void *userdata, void *ret_error);
static int (*p_sd_bus_open_user)(void **ret);
static void (*p_sd_bus_unref)(void *bus);
static int (*p_sd_bus_request_name)(void *bus, const char *name, uint64_t flags);
static int (*p_sd_bus_add_object)(void *bus, void **slot, const char *path, sdbus_msg_cb_t cb, void *userdata);
static int (*p_sd_bus_add_fallback)(void *bus, void **slot, const char *prefix, sdbus_msg_cb_t cb, void *userdata);
static const char *(*p_sd_bus_message_get_path)(void *m);
static int (*p_sd_bus_add_match)(void *bus, void **slot, const char *match, sdbus_msg_cb_t cb, void *userdata);
static int (*p_sd_bus_get_fd)(void *bus);
static int (*p_sd_bus_process)(void *bus, void **r);
static int (*p_sd_bus_flush)(void *bus);
static int (*p_sd_bus_call_method_async)(void *bus, void **slot, const char *dest, const char *path, const char *iface, const char *member, sdbus_msg_cb_t cb, void *userdata, const char *types, ...);
static int (*p_sd_bus_reply_method_return)(void *call, const char *types, ...);
static int (*p_sd_bus_emit_signal)(void *bus, const char *path, const char *iface, const char *member, const char *types, ...);
static int (*p_sd_bus_message_is_method_call)(void *m, const char *iface, const char *member);
static int (*p_sd_bus_message_is_signal)(void *m, const char *iface, const char *member);
static const char *(*p_sd_bus_message_get_sender)(void *m);
static int (*p_sd_bus_message_read_basic)(void *m, char type, void *p);
static int (*p_sd_bus_message_enter_container)(void *m, char type, const char *contents);
static int (*p_sd_bus_message_exit_container)(void *m);
static int (*p_sd_bus_message_read_array)(void *m, char type, const void **ptr, size_t *size);
static int (*p_sd_bus_message_skip)(void *m, const char *types);
static int (*p_sd_bus_message_new_method_return)(void *call, void **m);
static int (*p_sd_bus_message_append_basic)(void *m, char type, const void *p);
static int (*p_sd_bus_message_open_container)(void *m, char type, const char *contents);
static int (*p_sd_bus_message_close_container)(void *m);
static int (*p_sd_bus_send)(void *bus, void *m, uint64_t *cookie);
static void *(*p_sd_bus_message_unref)(void *m);
static void *(*p_sd_bus_message_ref)(void *m);
static int (*p_sd_bus_open_system)(void **ret);
static int (*p_sd_bus_reply_method_errorf)(void *call, const char *name, const char *format, ...);
static int (*p_sd_pid_get_session)(pid_t pid, char **session);

static void tray_redraw_bars(struct wm_server *server) {
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (out->bar_enabled) update_output_bar(server, out);
	}
}

static struct wlr_buffer *tray_buffer_from_argb32(int w, int h, const uint8_t *argb_be, size_t len) {
	if (w <= 0 || h <= 0 || len < (size_t)w * (size_t)h * 4) return NULL;
	size_t stride = (size_t)w * 4;
	uint8_t *raw = malloc(stride * (size_t)h);
	if (!raw) return NULL;
	size_t total_px = (size_t)w * (size_t)h;
	for (size_t i = 0; i < total_px; i++) {
		const uint8_t *sp = argb_be + i * 4;
		wm_premul_bgra_write(raw + i * 4, sp[1], sp[2], sp[3], sp[0]);
	}
	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	if (!buf) { free(raw); return NULL; }
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw;
	buf->width = w;
	buf->height = h;
	buf->stride = stride;
	return &buf->base;
}

static int sni_get_icon_pixmap_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	const char *sender = p_sd_bus_message_get_sender(m);
	int idx = -1;
	for (int i = 0; i < server->tray_count; i++) {
		if (sender && (strcmp(server->tray_items[i].unique_name, sender) == 0 ||
		               strcmp(server->tray_items[i].service, sender) == 0)) { idx = i; break; }
	}
	if (idx < 0) return 0;
	if (p_sd_bus_message_enter_container(m, 'v', "a(iiay)") < 0) return 0;
	if (p_sd_bus_message_enter_container(m, 'a', "(iiay)") < 0) {
		p_sd_bus_message_exit_container(m);
		return 0;
	}
	int best_w = 0;
	struct wlr_buffer *best_buf = NULL;
	while (p_sd_bus_message_enter_container(m, 'r', "iiay") > 0) {
		int32_t iw = 0, ih = 0;
		p_sd_bus_message_read_basic(m, 'i', &iw);
		p_sd_bus_message_read_basic(m, 'i', &ih);
		const void *bytes = NULL;
		size_t nbytes = 0;
		p_sd_bus_message_read_array(m, 'y', &bytes, &nbytes);
		if (bytes && iw > 0 && ih > 0 && iw >= best_w) {
			struct wlr_buffer *nb = tray_buffer_from_argb32(iw, ih, (const uint8_t *)bytes, nbytes);
			if (nb) {
				if (best_buf) wlr_buffer_drop(best_buf);
				best_buf = nb;
				best_w = iw;
			}
		}
		p_sd_bus_message_exit_container(m);
	}
	p_sd_bus_message_exit_container(m);
	p_sd_bus_message_exit_container(m);
	if (best_buf) {
		if (server->tray_items[idx].icon_buf) wlr_buffer_drop(server->tray_items[idx].icon_buf);
		server->tray_items[idx].icon_buf = best_buf;
		tray_redraw_bars(server);
	}
	return 0;
}

static int sni_get_menu_path_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	const char *sender = p_sd_bus_message_get_sender(m);
	int idx = -1;
	for (int i = 0; i < server->tray_count; i++) {
		if (sender && (strcmp(server->tray_items[i].unique_name, sender) == 0 ||
		               strcmp(server->tray_items[i].service, sender) == 0)) { idx = i; break; }
	}
	if (idx < 0) return 0;
	if (p_sd_bus_message_enter_container(m, 'v', "o") >= 0) {
		const char *mp = NULL;
		if (p_sd_bus_message_read_basic(m, 'o', &mp) >= 0 && mp && mp[0]) {
			snprintf(server->tray_items[idx].menu_path, sizeof(server->tray_items[idx].menu_path), "%s", mp);
		}
		p_sd_bus_message_exit_container(m);
	}
	return 0;
}

static void hide_tray_menu(struct wm_server *server) {
	server->tray_menu_active = false;
	server->tray_menu_toplevel = NULL;
	if (server->tray_menu_tree) {
		wlr_scene_node_destroy(&server->tray_menu_tree->node);
		server->tray_menu_tree = NULL;
	}
}

static void render_tray_menu_ui(struct wm_server *server) {
	if (server->tray_menu_tree) {
		wlr_scene_node_destroy(&server->tray_menu_tree->node);
		server->tray_menu_tree = NULL;
	}
	if (server->tray_menu_count <= 0) {
		server->tray_menu_active = false;
		return;
	}
	int row_h = 32;
	int pad = 8;
	int w = 236;
	int h = pad * 2 + server->tray_menu_count * row_h;
	server->tray_menu_w = w;
	server->tray_menu_h = h;

	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return;
	uint32_t *px = (uint32_t *)raw;

	draw_rounded_panel_bg(px, w, h, server->cfg.canvas_color, server->cfg.accent_color, server->cfg.corner_radius);
	uint32_t card_off = 0xFF282522;
	uint32_t card_on = ((uint32_t)0xF0u << 24) |
		((uint32_t)llround((server->cfg.canvas_color[0]*0.55f + server->cfg.accent_color[0]*0.45f) * 240.0f) << 16) |
		((uint32_t)llround((server->cfg.canvas_color[1]*0.55f + server->cfg.accent_color[1]*0.45f) * 240.0f) << 8) |
		(uint32_t)llround((server->cfg.canvas_color[2]*0.55f + server->cfg.accent_color[2]*0.45f) * 240.0f);

	for (int i = 0; i < server->tray_menu_count; i++) {
		int ry = pad + i * row_h;
		if (server->tray_menu_items[i].separator) {
			ui_blend_hline(px, w, h, 14, ry + row_h / 2, w - 28, 0x18FFFFFF);
			continue;
		}
		bool sel = (i == server->tray_menu_sel && server->tray_menu_items[i].enabled);
		ui_fill_rounded_rect(px, w, h, 8, ry + 2, w - 16, row_h - 4, 7, sel ? card_on : card_off);
		ui_stroke_rounded_rect(px, w, h, 8, ry + 2, w - 16, row_h - 4, 7, sel ? 0x55FFFFFF : 0x12FFFFFF);
#ifndef HAVE_PANGO
		uint32_t tcol = server->tray_menu_items[i].enabled ? (sel ? 0xFFFFFFFF : 0xFFE6E4E0) : 0xFF777777;
		char mshort[20];
		snprintf(mshort, sizeof(mshort), "%.18s", server->tray_menu_items[i].label);
		fb_draw_text(px, w, w - 16, h, 18, ry + 9, 2, tcol, mshort);
#endif
	}

#ifdef HAVE_PANGO
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(15.5, false);
	pango_layout_set_font_description(layout, desc);
	pango_layout_set_width(layout, (w - 36) * PANGO_SCALE);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
	pango_layout_set_single_paragraph_mode(layout, TRUE);
	for (int i = 0; i < server->tray_menu_count; i++) {
		if (server->tray_menu_items[i].separator) continue;
		int ry = pad + i * row_h;
		bool sel = (i == server->tray_menu_sel && server->tray_menu_items[i].enabled);
		if (server->tray_menu_items[i].enabled) {
			if (sel) cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 1.0);
			else cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);
		} else {
			cairo_set_source_rgba(cr, 0.50, 0.50, 0.50, 1.0);
		}
		pango_layout_set_text(layout, server->tray_menu_items[i].label, -1);
		int tw = 0, th = 0;
		pango_layout_get_pixel_size(layout, &tw, &th);
		cairo_move_to(cr, 18, ry + (row_h - th) / 2.0);
		pango_cairo_show_layout(cr, layout);
	}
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

	server->tray_menu_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_buffer_create(server->tray_menu_tree, &buf->base);
	wlr_buffer_drop(&buf->base);
	wlr_scene_node_set_position(&server->tray_menu_tree->node, server->tray_menu_x, server->tray_menu_y);
	wlr_scene_node_raise_to_top(&server->tray_menu_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) {
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
	server->tray_menu_active = true;
}

static void clean_menu_label(const char *in, char *out, size_t sz) {
	size_t j = 0;
	for (size_t i = 0; in[i] && j + 1 < sz; i++) {
		if (in[i] == '_' || in[i] == '&') {
			if (in[i + 1] == in[i]) { out[j++] = in[i++]; }
			continue;
		}
		out[j++] = in[i];
	}
	out[j] = '\0';
}

static int sni_get_layout_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	uint32_t rev = 0;
	if (p_sd_bus_message_read_basic(m, 'u', &rev) < 0) return 0;
	if (p_sd_bus_message_enter_container(m, 'r', "ia{sv}av") < 0) return 0;
	int32_t root_id = 0;
	p_sd_bus_message_read_basic(m, 'i', &root_id);
	if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "a{sv}");
	if (p_sd_bus_message_enter_container(m, 'a', "v") < 0) {
		p_sd_bus_message_exit_container(m);
		return 0;
	}
	server->tray_menu_count = 0;
	while (p_sd_bus_message_enter_container(m, 'v', "(ia{sv}av)") > 0) {
		if (p_sd_bus_message_enter_container(m, 'r', "ia{sv}av") >= 0) {
			int32_t cid = 0;
			p_sd_bus_message_read_basic(m, 'i', &cid);
			char lbl[128] = "";
			bool enabled = true, visible = true, sep = false;
			if (p_sd_bus_message_enter_container(m, 'a', "{sv}") >= 0) {
				while (p_sd_bus_message_enter_container(m, 'e', "sv") > 0) {
					const char *k = NULL;
					p_sd_bus_message_read_basic(m, 's', &k);
					if (k && strcmp(k, "label") == 0) {
						if (p_sd_bus_message_enter_container(m, 'v', "s") >= 0) {
							const char *v = NULL;
							if (p_sd_bus_message_read_basic(m, 's', &v) >= 0 && v) clean_menu_label(v, lbl, sizeof(lbl));
							p_sd_bus_message_exit_container(m);
						} else if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "v");
					} else if (k && strcmp(k, "type") == 0) {
						if (p_sd_bus_message_enter_container(m, 'v', "s") >= 0) {
							const char *v = NULL;
							if (p_sd_bus_message_read_basic(m, 's', &v) >= 0 && v && strcmp(v, "separator") == 0) sep = true;
							p_sd_bus_message_exit_container(m);
						} else if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "v");
					} else if (k && strcmp(k, "enabled") == 0) {
						if (p_sd_bus_message_enter_container(m, 'v', "b") >= 0) {
							int b = 1;
							p_sd_bus_message_read_basic(m, 'b', &b);
							enabled = (b != 0);
							p_sd_bus_message_exit_container(m);
						} else if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "v");
					} else if (k && strcmp(k, "visible") == 0) {
						if (p_sd_bus_message_enter_container(m, 'v', "b") >= 0) {
							int b = 1;
							p_sd_bus_message_read_basic(m, 'b', &b);
							visible = (b != 0);
							p_sd_bus_message_exit_container(m);
						} else if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "v");
					} else if (p_sd_bus_message_skip) {
						p_sd_bus_message_skip(m, "v");
					}
					p_sd_bus_message_exit_container(m);
				}
				p_sd_bus_message_exit_container(m);
			}
			if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "av");
			if (visible && (sep || lbl[0]) && server->tray_menu_count < 24) {
				int mi = server->tray_menu_count++;
				server->tray_menu_items[mi].id = cid;
				snprintf(server->tray_menu_items[mi].label, sizeof(server->tray_menu_items[mi].label), "%s", lbl);
				server->tray_menu_items[mi].enabled = enabled;
				server->tray_menu_items[mi].separator = sep;
			}
			p_sd_bus_message_exit_container(m);
		}
		p_sd_bus_message_exit_container(m);
	}
	p_sd_bus_message_exit_container(m);
	p_sd_bus_message_exit_container(m);
	if (server->tray_menu_count > 0) {
		server->tray_menu_sel = -1;
		server->tray_menu_is_min = false;
		render_tray_menu_ui(server);
	} else if (server->tray_menu_svc[0]) {
		p_sd_bus_call_method_async(server->tray_bus, NULL,
			server->tray_menu_svc, server->tray_menu_path,
			"org.kde.StatusNotifierItem", "ContextMenu",
			NULL, NULL, "ii", (int32_t)server->cursor->x, (int32_t)server->cursor->y);
		if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
	}
	return 0;
}

static struct wlr_buffer *tray_load_icon_from_theme_path(const char *iname, const char *tpath) {
	if (!iname || !iname[0]) return NULL;
	if (tpath && tpath[0]) {
		const char *exts[] = {".png", ".svg", ""};
		char cand[512];
		for (size_t e = 0; e < 3; e++) {
			snprintf(cand, sizeof(cand), "%s/%s%s", tpath, iname, exts[e]);
			struct wlr_buffer *b = try_load_icon_file(cand);
			if (b) return b;
		}
		const char *sizes[] = {"22x22", "24x24", "32x32", "48x48", "64x64", "16x16", "scalable"};
		const char *cats[] = {"apps", "status", "panel"};
		for (size_t c = 0; c < 3; c++) {
			for (size_t s = 0; s < 7; s++) {
				for (size_t e = 0; e < 2; e++) {
					snprintf(cand, sizeof(cand), "%s/%s/%s/%s%s", tpath, sizes[s], cats[c], iname, exts[e]);
					struct wlr_buffer *b = try_load_icon_file(cand);
					if (b) return b;
				}
			}
		}
	}
	return load_icon_by_name(iname);
}

static int sni_get_icon_theme_path_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	const char *sender = p_sd_bus_message_get_sender(m);
	int idx = -1;
	for (int i = 0; i < server->tray_count; i++) {
		if (sender && (strcmp(server->tray_items[i].unique_name, sender) == 0 ||
		               strcmp(server->tray_items[i].service, sender) == 0)) { idx = i; break; }
	}
	if (idx < 0) return 0;
	if (p_sd_bus_message_enter_container(m, 'v', "s") >= 0) {
		const char *tp = NULL;
		if (p_sd_bus_message_read_basic(m, 's', &tp) >= 0 && tp && tp[0]) {
			snprintf(server->tray_items[idx].icon_theme_path, sizeof(server->tray_items[idx].icon_theme_path), "%s", tp);
			if (server->tray_items[idx].icon_name[0] && !server->tray_items[idx].icon_buf) {
				struct wlr_buffer *nb = tray_load_icon_from_theme_path(server->tray_items[idx].icon_name, tp);
				if (nb) {
					server->tray_items[idx].icon_buf = nb;
					tray_redraw_bars(server);
				}
			}
		}
		p_sd_bus_message_exit_container(m);
	}
	return 0;
}

static int sni_get_icon_name_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	const char *sender = p_sd_bus_message_get_sender(m);
	int idx = -1;
	for (int i = 0; i < server->tray_count; i++) {
		if (sender && (strcmp(server->tray_items[i].unique_name, sender) == 0 ||
		               strcmp(server->tray_items[i].service, sender) == 0)) { idx = i; break; }
	}
	if (idx < 0) return 0;
	if (p_sd_bus_message_enter_container(m, 'v', "s") >= 0) {
		const char *iname = NULL;
		if (p_sd_bus_message_read_basic(m, 's', &iname) >= 0 && iname && iname[0]) {
			snprintf(server->tray_items[idx].icon_name, sizeof(server->tray_items[idx].icon_name), "%s", iname);
			struct wlr_buffer *nb = tray_load_icon_from_theme_path(iname, server->tray_items[idx].icon_theme_path);
			if (!nb && strcasestr(server->tray_items[idx].service, "spotify") != NULL) {
				nb = load_icon_by_name("spotify");
			}
			if (nb) {
				if (server->tray_items[idx].icon_buf) wlr_buffer_drop(server->tray_items[idx].icon_buf);
				server->tray_items[idx].icon_buf = nb;
				tray_redraw_bars(server);
			}
		}
		p_sd_bus_message_exit_container(m);
	}
	if (!server->tray_items[idx].icon_buf) {
		p_sd_bus_call_method_async(server->tray_bus, NULL,
			server->tray_items[idx].service, server->tray_items[idx].path,
			"org.freedesktop.DBus.Properties", "Get",
			sni_get_icon_pixmap_cb, server, "ss",
			"org.kde.StatusNotifierItem", "IconPixmap");
	}
	return 0;
}

static void tray_add_item(
	struct wm_server *server,
	const char *svc,
	const char *unique_name,
	const char *path
) {
	if (!svc || !svc[0]) return;
	if (!path || !path[0]) path = "/StatusNotifierItem";
	int found = -1;
	for (int i = 0; i < server->tray_count; i++) {
		if (strcmp(server->tray_items[i].service, svc) == 0 &&
		    strcmp(server->tray_items[i].path, path) == 0) {
			found = i;
			break;
		}
	}
	if (found < 0) {
		if (server->tray_count >= MAX_TRAY_ITEMS) return;
		found = server->tray_count++;
		memset(&server->tray_items[found], 0, sizeof(server->tray_items[found]));
		snprintf(server->tray_items[found].service, sizeof(server->tray_items[found].service), "%s", svc);
		snprintf(server->tray_items[found].unique_name, sizeof(server->tray_items[found].unique_name), "%s",
		         (unique_name && unique_name[0]) ? unique_name : svc);
		snprintf(server->tray_items[found].path, sizeof(server->tray_items[found].path), "%s", path);
		wlr_log(WLR_INFO, "Tray item added: svc=%s unique=%s path=%s", svc, server->tray_items[found].unique_name, path);
	}
	p_sd_bus_call_method_async(server->tray_bus, NULL, svc, path,
		"org.freedesktop.DBus.Properties", "Get",
		sni_get_icon_theme_path_cb, server, "ss",
		"org.kde.StatusNotifierItem", "IconThemePath");
	p_sd_bus_call_method_async(server->tray_bus, NULL, svc, path,
		"org.freedesktop.DBus.Properties", "Get",
		sni_get_icon_name_cb, server, "ss",
		"org.kde.StatusNotifierItem", "IconName");
	p_sd_bus_call_method_async(server->tray_bus, NULL, svc, path,
		"org.freedesktop.DBus.Properties", "Get",
		sni_get_icon_pixmap_cb, server, "ss",
		"org.kde.StatusNotifierItem", "IconPixmap");
	p_sd_bus_call_method_async(server->tray_bus, NULL, svc, path,
		"org.freedesktop.DBus.Properties", "Get",
		sni_get_menu_path_cb, server, "ss",
		"org.kde.StatusNotifierItem", "Menu");
	if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
	tray_redraw_bars(server);
}

static void tray_add_full_id(struct wm_server *server, const char *full) {
	if (!full || !full[0]) return;
	const char *slash = strchr(full, '/');
	char svc[128] = "";
	const char *path = "/StatusNotifierItem";
	if (slash) {
		size_t slen = (size_t)(slash - full);
		if (slen >= sizeof(svc)) slen = sizeof(svc) - 1;
		memcpy(svc, full, slen);
		svc[slen] = '\0';
		path = slash;
	} else {
		snprintf(svc, sizeof(svc), "%s", full);
	}
	tray_add_item(server, svc, svc, path);
}

static int64_t monotonic_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static struct wm_output *wm_pin_output(struct wm_server *server, struct wm_output **slot, bool active) {
	if (active && *slot) {
		struct wm_output *it;
		wl_list_for_each(it, &server->outputs, link) {
			if (it == *slot) return it;
		}
	}
	struct wm_output *out = current_cursor_output(server);
	*slot = out;
	return out;
}

static void render_notif_toasts(struct wm_server *server) {
	int vis_idx[8];
	int vc = 0;
	int64_t now = monotonic_ms();
	for (int i = server->notif_count - 1; i >= 0 && vc < 4; i--) {
		if (!server->notifs[i].toast_visible) continue;
		if (server->notifs[i].expire_ms > 0 && now >= server->notifs[i].expire_ms) {
			server->notifs[i].toast_visible = false;
			continue;
		}
		vis_idx[vc++] = i;
	}

	bool hide_all = (server->dnd || server->lock_active || server->lock_closing || wl_list_empty(&server->outputs) || vc == 0);
	if (hide_all) {
		server->notif_hit_count = 0;
		if (server->notif_tree && server->notif_slot_count > 0) {
			bool any_closing = false;
			for (int si = 0; si < server->notif_slot_count; si++) {
				if (!server->notif_slots[si].closing) {
					server->notif_slots[si].closing = true;
					server->notif_slots[si].target_x = server->notif_slots[si].target_x + 44.0;
					server->notif_slots[si].target_alpha = 0.0;
					server->notif_slots[si].vx = 0.0;
					server->notif_slots[si].va = 0.0;
					server->notif_slots[si].anim_x = true;
					server->notif_slots[si].anim_a = true;
				}
				any_closing = true;
			}
			if (any_closing) {
				server->notif_closing = true;
				server->notif_animating = true;
				server->notif_animating_alpha = true;
				start_anim_loop(server);
				return;
			}
		}
		if (server->notif_tree) {
			wlr_scene_node_destroy(&server->notif_tree->node);
			server->notif_tree = NULL;
		}
		server->notif_slot_count = 0;
		server->notif_closing = false;
		server->notif_animating = false;
		server->notif_animating_alpha = false;
		server->notif_output = NULL;
		return;
	}

	bool had_live = (server->notif_tree != NULL && server->notif_slot_count > 0);
	struct wm_output *out = wm_pin_output(server, &server->notif_output, had_live);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	if (!server->notif_tree) {
		server->notif_tree = wlr_scene_tree_create(&server->scene->tree);
		wlr_scene_node_set_position(&server->notif_tree->node, 0, 0);
		server->notif_slot_count = 0;
	}
	server->notif_closing = false;

	bool matched[8];
	memset(matched, 0, sizeof(matched));
	server->notif_hit_count = 0;

	int nw = 410, gap = 10;
	int cur_y = ob.y + ob.height - 14;
	int nx = ob.x + ob.width - nw - 14;
	bool need_anim = false;

	for (int k = 0; k < vc; k++) {
		int ni = vis_idx[k];
		uint32_t nid = server->notifs[ni].id;
		int existing = -1;
		for (int si = 0; si < server->notif_slot_count; si++) {
			if (server->notif_slots[si].id == nid && !server->notif_slots[si].closing) {
				existing = si;
				break;
			}
		}

		if (existing >= 0) {
			matched[existing] = true;
			int nh = server->notif_slots[existing].h;
			cur_y -= nh;
			if (fabs(server->notif_slots[existing].target_x - (double)nx) > 0.5) {
				server->notif_slots[existing].target_x = (double)nx;
				server->notif_slots[existing].anim_x = true;
				need_anim = true;
			}
			if (fabs(server->notif_slots[existing].target_y - (double)cur_y) > 0.5) {
				server->notif_slots[existing].target_y = (double)cur_y;
				server->notif_slots[existing].anim_y = true;
				need_anim = true;
			}
			if (server->notif_slots[existing].target_alpha < 0.99) {
				server->notif_slots[existing].target_alpha = 1.0;
				server->notif_slots[existing].anim_a = true;
				need_anim = true;
			}
			server->notif_hits[k].id = nid;
			server->notif_hits[k].x = nx;
			server->notif_hits[k].y = cur_y;
			server->notif_hits[k].w = server->notif_slots[existing].w;
			server->notif_hits[k].h = nh;
			server->notif_hits[k].btn_count = server->notif_slots[existing].btn_count;
			for (int b = 0; b < server->notif_slots[existing].btn_count; b++) {
				server->notif_hits[k].btns[b].x = nx + server->notif_slots[existing].btns[b].rx;
				server->notif_hits[k].btns[b].y = cur_y + server->notif_slots[existing].btns[b].ry;
				server->notif_hits[k].btns[b].w = server->notif_slots[existing].btns[b].w;
				server->notif_hits[k].btns[b].h = server->notif_slots[existing].btns[b].h;
				memcpy(server->notif_hits[k].btns[b].key,
					server->notif_slots[existing].btns[b].key,
					sizeof(server->notif_hits[k].btns[b].key));
			}
			server->notif_hit_count = k + 1;
			cur_y -= gap;
			continue;
		}

		int btn_idx[4];
		int btn_cnt = 0;
		for (int a = 0; a < server->notifs[ni].action_count && btn_cnt < 3; a++) {
			if (strcmp(server->notifs[ni].actions[a].key, "default") != 0 &&
			    server->notifs[ni].actions[a].label[0] != '\0') {
				btn_idx[btn_cnt++] = a;
			}
		}
		int nh = (btn_cnt > 0) ? 104 : 74;
		cur_y -= nh;
		server->notif_hits[k].id = nid;
		server->notif_hits[k].x = nx;
		server->notif_hits[k].y = cur_y;
		server->notif_hits[k].w = nw;
		server->notif_hits[k].h = nh;
		server->notif_hits[k].btn_count = 0;

		size_t stride = (size_t)nw * 4;
		uint8_t *raw = calloc((size_t)nh, stride);
		if (!raw) break;
		uint32_t *px = (uint32_t *)raw;
		draw_rounded_panel_bg(px, nw, nh, server->cfg.canvas_color, server->cfg.accent_color, server->cfg.corner_radius);
		uint32_t btn_fill = ((uint32_t)0xF0u << 24) |
			((uint32_t)llround((server->cfg.canvas_color[0]*0.55f + server->cfg.accent_color[0]*0.45f) * 240.0f) << 16) |
			((uint32_t)llround((server->cfg.canvas_color[1]*0.55f + server->cfg.accent_color[1]*0.45f) * 240.0f) << 8) |
			(uint32_t)llround((server->cfg.canvas_color[2]*0.55f + server->cfg.accent_color[2]*0.45f) * 240.0f);
		if (btn_cnt > 0) {
			ui_blend_hline(px, nw, nh, 14, 62, nw - 28, 0x16FFFFFF);
		}
#ifndef HAVE_PANGO
		const char *stxt = server->notifs[ni].summary[0] ? server->notifs[ni].summary : server->notifs[ni].app;
		const char *btxt = server->notifs[ni].body;
		if (btxt[0]) {
			fb_draw_text(px, nw, nw - 16, nh, 16, 14, 2, 0xFFF2F0EC, stxt);
			fb_draw_text(px, nw, nw - 16, nh, 16, 38, 2, 0xFFB8B4AE, btxt);
		} else {
			fb_draw_text(px, nw, nw - 16, nh, 16, (btn_cnt > 0) ? 24 : 29, 2, 0xFFF2F0EC, stxt);
		}
		if (btn_cnt > 0) {
			int bx = 14, by = 70, bh = 24;
			for (int b = 0; b < btn_cnt; b++) {
				int ai = btn_idx[b];
				int bw = (int)strlen(server->notifs[ni].actions[ai].label) * 9 + 20;
				if (bw < 60) bw = 60;
				if (bw > 150) bw = 150;
				if (bx + bw > nw - 14) break;
				ui_fill_rounded_rect(px, nw, nh, bx, by, bw, bh, 6, btn_fill);
				ui_stroke_rounded_rect(px, nw, nh, bx, by, bw, bh, 6, 0x44FFFFFF);
				fb_draw_text(px, nw, bx + bw - 6, nh, bx + 10, by + 5, 2, 0xFFF2F0EC, server->notifs[ni].actions[ai].label);
				int bslot = server->notif_hits[k].btn_count++;
				server->notif_hits[k].btns[bslot].x = nx + bx;
				server->notif_hits[k].btns[bslot].y = cur_y + by;
				server->notif_hits[k].btns[bslot].w = bw;
				server->notif_hits[k].btns[bslot].h = bh;
				memcpy(server->notif_hits[k].btns[bslot].key,
					server->notifs[ni].actions[ai].key,
					sizeof(server->notif_hits[k].btns[bslot].key));
				bx += bw + 8;
			}
		}
#else
		int btn_x_arr[4], btn_w_arr[4], btn_ai_arr[4];
		int draw_btns = 0;
		cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, nw, nh, (int)stride);
		cairo_t *cr = cairo_create(surf);
		PangoLayout *layout = pango_cairo_create_layout(cr);
		PangoFontDescription *desc = wm_pango_font_px(16.5, true);
		pango_layout_set_font_description(layout, desc);
		pango_layout_set_width(layout, (nw - 32) * PANGO_SCALE);
		pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
		pango_layout_set_single_paragraph_mode(layout, TRUE);
		cairo_set_source_rgba(cr, 0.95, 0.94, 0.92, 1.0);
		pango_layout_set_text(layout, server->notifs[ni].summary[0] ? server->notifs[ni].summary : server->notifs[ni].app, -1);
		cairo_move_to(cr, 16, server->notifs[ni].body[0] ? 13 : ((btn_cnt > 0) ? 22 : 26));
		pango_cairo_show_layout(cr, layout);
		pango_font_description_free(desc);
		if (server->notifs[ni].body[0]) {
			PangoFontDescription *bdesc = wm_pango_font_px(14.5, false);
			pango_layout_set_font_description(layout, bdesc);
			cairo_set_source_rgba(cr, 0.74, 0.72, 0.70, 1.0);
			pango_layout_set_text(layout, server->notifs[ni].body, -1);
			cairo_move_to(cr, 16, 37);
			pango_cairo_show_layout(cr, layout);
			pango_font_description_free(bdesc);
		}
		if (btn_cnt > 0) {
			PangoFontDescription *btn_desc = wm_pango_font_px(13.0, true);
			pango_layout_set_font_description(layout, btn_desc);
			pango_layout_set_width(layout, -1);
			int bx = 14, by = 70, bh = 24;
			for (int b = 0; b < btn_cnt; b++) {
				int ai = btn_idx[b];
				pango_layout_set_text(layout, server->notifs[ni].actions[ai].label, -1);
				int tw = 0, th = 0;
				pango_layout_get_pixel_size(layout, &tw, &th);
				int bw = tw + 20;
				if (bw > 156) bw = 156;
				if (bx + bw > nw - 14) break;
				btn_x_arr[draw_btns] = bx;
				btn_w_arr[draw_btns] = bw;
				btn_ai_arr[draw_btns] = ai;
				draw_btns++;
				bx += bw + 8;
			}
			for (int b = 0; b < draw_btns; b++) {
				ui_fill_rounded_rect(px, nw, nh, btn_x_arr[b], by, btn_w_arr[b], bh, 6, btn_fill);
				ui_stroke_rounded_rect(px, nw, nh, btn_x_arr[b], by, btn_w_arr[b], bh, 6, 0x44FFFFFF);
			}
			cairo_surface_mark_dirty(surf);
			for (int b = 0; b < draw_btns; b++) {
				int ai = btn_ai_arr[b];
				pango_layout_set_text(layout, server->notifs[ni].actions[ai].label, -1);
				int tw = 0, th = 0;
				pango_layout_get_pixel_size(layout, &tw, &th);
				cairo_set_source_rgba(cr, 0.96, 0.95, 0.93, 1.0);
				cairo_move_to(cr, btn_x_arr[b] + 10, by + (bh - th) / 2.0);
				pango_cairo_show_layout(cr, layout);
				int bslot = server->notif_hits[k].btn_count++;
				server->notif_hits[k].btns[bslot].x = nx + btn_x_arr[b];
				server->notif_hits[k].btns[bslot].y = cur_y + by;
				server->notif_hits[k].btns[bslot].w = btn_w_arr[b];
				server->notif_hits[k].btns[bslot].h = bh;
				memcpy(server->notif_hits[k].btns[bslot].key,
					server->notifs[ni].actions[ai].key,
					sizeof(server->notif_hits[k].btns[bslot].key));
			}
			pango_font_description_free(btn_desc);
		}
		g_object_unref(layout);
		cairo_surface_flush(surf);
		cairo_destroy(cr);
		cairo_surface_destroy(surf);
#endif
		server->notif_hit_count = k + 1;
		struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
		if (!buf) {
			free(raw);
			cur_y -= gap;
			continue;
		}
		wlr_buffer_init(&buf->base, &pixel_buffer_impl, nw, nh);
		buf->data = raw; buf->width = nw; buf->height = nh; buf->stride = stride;
		struct wlr_scene_buffer *sb = wlr_scene_buffer_create(server->notif_tree, &buf->base);
		wlr_buffer_drop(&buf->base);

		if (server->notif_slot_count >= 8) {
			int drop_idx = -1;
			for (int si = 0; si < server->notif_slot_count; si++) {
				if (server->notif_slots[si].closing) { drop_idx = si; break; }
			}
			if (drop_idx < 0) drop_idx = 0;
			if (server->notif_slots[drop_idx].sb) wlr_scene_node_destroy(&server->notif_slots[drop_idx].sb->node);
			for (int sj = drop_idx + 1; sj < server->notif_slot_count; sj++) server->notif_slots[sj - 1] = server->notif_slots[sj];
			server->notif_slot_count--;
		}
		int nsi = server->notif_slot_count++;
		memset(&server->notif_slots[nsi], 0, sizeof(server->notif_slots[nsi]));
		server->notif_slots[nsi].id = nid;
		server->notif_slots[nsi].sb = sb;
		server->notif_slots[nsi].w = nw;
		server->notif_slots[nsi].h = nh;
		server->notif_slots[nsi].btn_count = server->notif_hits[k].btn_count;
		for (int b = 0; b < server->notif_hits[k].btn_count; b++) {
			server->notif_slots[nsi].btns[b].rx = server->notif_hits[k].btns[b].x - nx;
			server->notif_slots[nsi].btns[b].ry = server->notif_hits[k].btns[b].y - cur_y;
			server->notif_slots[nsi].btns[b].w = server->notif_hits[k].btns[b].w;
			server->notif_slots[nsi].btns[b].h = server->notif_hits[k].btns[b].h;
			memcpy(server->notif_slots[nsi].btns[b].key,
				server->notif_hits[k].btns[b].key,
				sizeof(server->notif_slots[nsi].btns[b].key));
		}
		server->notif_slots[nsi].x = (double)nx + 42.0;
		server->notif_slots[nsi].target_x = (double)nx;
		server->notif_slots[nsi].vx = 0.0;
		server->notif_slots[nsi].y = (double)cur_y;
		server->notif_slots[nsi].target_y = (double)cur_y;
		server->notif_slots[nsi].vy = 0.0;
		server->notif_slots[nsi].alpha = 0.0;
		server->notif_slots[nsi].target_alpha = 1.0;
		server->notif_slots[nsi].va = 0.0;
		server->notif_slots[nsi].anim_x = true;
		server->notif_slots[nsi].anim_y = false;
		server->notif_slots[nsi].anim_a = true;
		server->notif_slots[nsi].closing = false;
		matched[nsi] = true;
		wlr_scene_node_set_position(&sb->node, (int)llround(server->notif_slots[nsi].x), cur_y);
		wlr_scene_buffer_set_opacity(sb, 0.0f);
		need_anim = true;
		cur_y -= gap;
	}

	for (int si = 0; si < server->notif_slot_count; si++) {
		if (!matched[si] && !server->notif_slots[si].closing) {
			server->notif_slots[si].closing = true;
			server->notif_slots[si].target_x = server->notif_slots[si].target_x + 44.0;
			server->notif_slots[si].target_alpha = 0.0;
			server->notif_slots[si].vx = 0.0;
			server->notif_slots[si].va = 0.0;
			server->notif_slots[si].anim_x = true;
			server->notif_slots[si].anim_a = true;
			need_anim = true;
		}
	}

	if (need_anim) {
		server->notif_animating = true;
		server->notif_animating_alpha = true;
		start_anim_loop(server);
	}
	wlr_scene_node_raise_to_top(&server->notif_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) {
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
}

static int notif_timer_cb(void *data) {
	struct wm_server *server = data;
	bool expired_any = false;
	bool any = false;
	int64_t now = monotonic_ms();
	for (int i = 0; i < server->notif_count; i++) {
		if (!server->notifs[i].toast_visible) continue;
		if (server->notifs[i].expire_ms > 0 && now >= server->notifs[i].expire_ms) {
			expired_any = true;
		} else {
			any = true;
		}
	}
	if (expired_any) render_notif_toasts(server);
	if (any) wl_event_source_timer_update(server->notif_timer, 500);
	return 0;
}

static void sanitize_notif_text(const char *src, char *dst, size_t dst_sz) {
	if (!dst || dst_sz == 0) return;
	if (!src || !src[0]) { dst[0] = '\0'; return; }
	size_t j = 0;
	bool last_space = true;
	for (size_t i = 0; src[i] && j + 1 < dst_sz; ) {
		if (src[i] == '<') {
			const char *gt = strchr(src + i, '>');
			if (gt) {
				if ((gt - (src + i) >= 3 && strncasecmp(src + i, "<br", 3) == 0) ||
				    (gt - (src + i) >= 2 && strncasecmp(src + i, "<p", 2) == 0) ||
				    (gt - (src + i) >= 3 && strncasecmp(src + i, "</p", 3) == 0)) {
					if (!last_space && j + 1 < dst_sz) { dst[j++] = ' '; last_space = true; }
				}
				i = (size_t)(gt - src) + 1;
				continue;
			}
		}
		if (src[i] == '&') {
			char dec = 0;
			size_t adv = 0;
			if (strncmp(src + i, "&amp;", 5) == 0) { dec = '&'; adv = 5; }
			else if (strncmp(src + i, "&lt;", 4) == 0) { dec = '<'; adv = 4; }
			else if (strncmp(src + i, "&gt;", 4) == 0) { dec = '>'; adv = 4; }
			else if (strncmp(src + i, "&quot;", 6) == 0) { dec = '"'; adv = 6; }
			else if (strncmp(src + i, "&apos;", 6) == 0) { dec = '\''; adv = 6; }
			else if (strncmp(src + i, "&#39;", 5) == 0) { dec = '\''; adv = 5; }
			if (adv > 0) { dst[j++] = dec; last_space = false; i += adv; continue; }
		}
		unsigned char c = (unsigned char)src[i];
		if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
			if (!last_space && j + 1 < dst_sz) { dst[j++] = ' '; last_space = true; }
			i++;
		} else if (c < 0x20) {
			i++;
		} else {
			dst[j++] = src[i++];
			last_space = false;
		}
	}
	while (j > 0 && dst[j - 1] == ' ') j--;
	dst[j] = '\0';
}

static int notif_dbus_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect")) {
		static const char *xml =
			"<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\" "
			"\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">"
			"<node><interface name=\"org.freedesktop.Notifications\">"
			"<method name=\"Notify\">"
			"<arg type=\"s\" direction=\"in\"/><arg type=\"u\" direction=\"in\"/>"
			"<arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/>"
			"<arg type=\"s\" direction=\"in\"/><arg type=\"as\" direction=\"in\"/>"
			"<arg type=\"a{sv}\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/>"
			"<arg type=\"u\" direction=\"out\"/>"
			"</method>"
			"<method name=\"CloseNotification\"><arg type=\"u\" direction=\"in\"/></method>"
			"<method name=\"GetCapabilities\"><arg type=\"as\" direction=\"out\"/></method>"
			"<method name=\"GetServerInformation\">"
			"<arg type=\"s\" direction=\"out\"/><arg type=\"s\" direction=\"out\"/>"
			"<arg type=\"s\" direction=\"out\"/><arg type=\"s\" direction=\"out\"/>"
			"</method>"
			"<signal name=\"NotificationClosed\"><arg type=\"u\"/><arg type=\"u\"/></signal>"
			"<signal name=\"ActionInvoked\"><arg type=\"u\"/><arg type=\"s\"/></signal>"
			"</interface></node>";
		p_sd_bus_reply_method_return(m, "s", xml);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.Notifications", "GetCapabilities")) {
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		p_sd_bus_message_open_container(reply, 'a', "s");
		p_sd_bus_message_append_basic(reply, 's', "actions");
		p_sd_bus_message_append_basic(reply, 's', "body");
		p_sd_bus_message_append_basic(reply, 's', "body-markup");
		p_sd_bus_message_append_basic(reply, 's', "persistence");
		p_sd_bus_message_close_container(reply);
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.Notifications", "GetServerInformation")) {
		p_sd_bus_reply_method_return(m, "ssss", "win", "win", "1.0", "1.2");
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.Notifications", "CloseNotification")) {
		uint32_t cid = 0;
		p_sd_bus_message_read_basic(m, 'u', &cid);
		for (int i = 0; i < server->notif_count; i++) {
			if (server->notifs[i].id == cid) server->notifs[i].toast_visible = false;
		}
		p_sd_bus_reply_method_return(m, "");
		render_notif_toasts(server);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.Notifications", "Notify")) {
		const char *app = NULL, *icon = NULL, *sum = NULL, *body = NULL;
		uint32_t rep_id = 0;
		int32_t timeout = 5000;
		p_sd_bus_message_read_basic(m, 's', &app);
		p_sd_bus_message_read_basic(m, 'u', &rep_id);
		p_sd_bus_message_read_basic(m, 's', &icon);
		p_sd_bus_message_read_basic(m, 's', &sum);
		p_sd_bus_message_read_basic(m, 's', &body);

		struct { char key[64]; char label[64]; } parsed_actions[4];
		memset(parsed_actions, 0, sizeof(parsed_actions));
		int parsed_action_count = 0;
		char desktop_entry[128] = {0};

		if (p_sd_bus_message_enter_container(m, 'a', "s") >= 0) {
			const char *akey = NULL, *albl = NULL;
			while (p_sd_bus_message_read_basic(m, 's', &akey) > 0) {
				if (p_sd_bus_message_read_basic(m, 's', &albl) <= 0) break;
				if (parsed_action_count < 4 && akey && akey[0]) {
					snprintf(parsed_actions[parsed_action_count].key,
						sizeof(parsed_actions[parsed_action_count].key), "%.63s", akey);
					sanitize_notif_text(albl && albl[0] ? albl : akey,
						parsed_actions[parsed_action_count].label,
						sizeof(parsed_actions[parsed_action_count].label));
					parsed_action_count++;
				}
			}
			p_sd_bus_message_exit_container(m);
		} else if (p_sd_bus_message_skip) {
			p_sd_bus_message_skip(m, "as");
		}

		if (p_sd_bus_message_enter_container(m, 'a', "{sv}") >= 0) {
			while (p_sd_bus_message_enter_container(m, 'e', "sv") > 0) {
				const char *hk = NULL;
				p_sd_bus_message_read_basic(m, 's', &hk);
				if (hk && strcmp(hk, "desktop-entry") == 0) {
					if (p_sd_bus_message_enter_container(m, 'v', "s") >= 0) {
						const char *hv = NULL;
						if (p_sd_bus_message_read_basic(m, 's', &hv) > 0 && hv) {
							snprintf(desktop_entry, sizeof(desktop_entry), "%.127s", hv);
						}
						p_sd_bus_message_exit_container(m);
					} else if (p_sd_bus_message_skip) {
						p_sd_bus_message_skip(m, "v");
					}
				} else if (p_sd_bus_message_skip) {
					p_sd_bus_message_skip(m, "v");
				}
				p_sd_bus_message_exit_container(m);
			}
			p_sd_bus_message_exit_container(m);
		} else if (p_sd_bus_message_skip) {
			p_sd_bus_message_skip(m, "a{sv}");
		}

		p_sd_bus_message_read_basic(m, 'i', &timeout);
		(void)icon;
		if (timeout <= 0 || timeout > 30000) timeout = server->cfg.cc_notif_timeout > 0 ? server->cfg.cc_notif_timeout : 5000;

		uint32_t nid = rep_id > 0 ? rep_id : ++server->next_notif_id;
		if (nid == 0) nid = ++server->next_notif_id;
		int slot = -1;
		if (rep_id > 0) {
			for (int i = 0; i < server->notif_count; i++) {
				if (server->notifs[i].id == rep_id) { slot = i; break; }
			}
		}
		if (slot < 0) {
			if (server->notif_count >= MAX_NOTIFS) {
				memmove(&server->notifs[0], &server->notifs[1], (MAX_NOTIFS - 1) * sizeof(server->notifs[0]));
				server->notif_count = MAX_NOTIFS - 1;
			}
			slot = server->notif_count++;
		}
		memset(&server->notifs[slot], 0, sizeof(server->notifs[slot]));
		server->notifs[slot].id = nid;
		sanitize_notif_text(app, server->notifs[slot].app, sizeof(server->notifs[slot].app));
		snprintf(server->notifs[slot].desktop_entry, sizeof(server->notifs[slot].desktop_entry), "%.127s", desktop_entry);
		sanitize_notif_text(sum, server->notifs[slot].summary, sizeof(server->notifs[slot].summary));
		sanitize_notif_text(body, server->notifs[slot].body, sizeof(server->notifs[slot].body));
		server->notifs[slot].action_count = parsed_action_count;
		for (int a = 0; a < parsed_action_count; a++) {
			snprintf(server->notifs[slot].actions[a].key, sizeof(server->notifs[slot].actions[a].key), "%.63s", parsed_actions[a].key);
			snprintf(server->notifs[slot].actions[a].label, sizeof(server->notifs[slot].actions[a].label), "%.63s", parsed_actions[a].label);
		}
		server->notifs[slot].toast_visible = !server->dnd;
		server->notifs[slot].expire_ms = monotonic_ms() + timeout;

		wlr_log(WLR_INFO, "Notification: app=%s summary=%s", app ? app : "", sum ? sum : "");
		p_sd_bus_reply_method_return(m, "u", nid);
		render_notif_toasts(server);
		if (server->notif_timer) wl_event_source_timer_update(server->notif_timer, 500);
		if (server->cc_active) render_control_center_ui(server);
		return 1;
	}
	return 0;
}

static bool wm_strcasestr_ci(const char *hay, const char *needle) {
	if (!hay || !needle || !needle[0]) return false;
	size_t nlen = strlen(needle);
	for (size_t i = 0; hay[i]; i++) {
		if (strncasecmp(hay + i, needle, nlen) == 0) return true;
	}
	return false;
}

static struct wm_toplevel *find_toplevel_for_notif(struct wm_server *server, int ni) {
	if (!server || ni < 0 || ni >= server->notif_count) return NULL;
	const char *de = server->notifs[ni].desktop_entry;
	const char *app = server->notifs[ni].app;
	char first_word[64] = {0};
	if (app && app[0]) {
		size_t j = 0;
		while (app[j] && app[j] != ' ' && app[j] != '-' && j + 1 < sizeof(first_word)) {
			first_word[j] = app[j];
			j++;
		}
		first_word[j] = '\0';
	}
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->closing || !t->xdg_toplevel) continue;
		const char *aid = t->xdg_toplevel->app_id;
		if (!aid || !aid[0]) continue;
		if ((de[0] && strcasecmp(aid, de) == 0) || (app[0] && strcasecmp(aid, app) == 0)) return t;
	}
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->closing || !t->xdg_toplevel) continue;
		const char *aid = t->xdg_toplevel->app_id ? t->xdg_toplevel->app_id : "";
		const char *ttl = t->xdg_toplevel->title ? t->xdg_toplevel->title : "";
		if (de[0] && (wm_strcasestr_ci(aid, de) || wm_strcasestr_ci(ttl, de))) return t;
		if (app[0] && (wm_strcasestr_ci(aid, app) || wm_strcasestr_ci(ttl, app))) return t;
		if (strlen(first_word) >= 3 && (wm_strcasestr_ci(aid, first_word) || wm_strcasestr_ci(ttl, first_word))) return t;
	}
	return NULL;
}

static void dismiss_notification(struct wm_server *server, uint32_t nid, bool remove_from_list) {
	if (!server) return;
	for (int i = 0; i < server->notif_count; i++) {
		if (server->notifs[i].id == nid) {
			if (remove_from_list) {
				memmove(&server->notifs[i], &server->notifs[i + 1],
					(size_t)(server->notif_count - i - 1) * sizeof(server->notifs[0]));
				server->notif_count--;
			} else {
				server->notifs[i].toast_visible = false;
			}
			break;
		}
	}
	if (server->tray_bus && p_sd_bus_emit_signal) {
		p_sd_bus_emit_signal(server->tray_bus,
			"/org/freedesktop/Notifications",
			"org.freedesktop.Notifications",
			"NotificationClosed",
			"uu", nid, (uint32_t)2);
		if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
	}
	render_notif_toasts(server);
	if (server->cc_active) render_control_center_ui(server);
}

static void activate_notification(struct wm_server *server, uint32_t nid, const char *explicit_action_key, bool from_cc) {
	if (!server) return;
	int ni = -1;
	for (int i = 0; i < server->notif_count; i++) {
		if (server->notifs[i].id == nid) { ni = i; break; }
	}
	if (ni < 0) return;

	const char *act_key = explicit_action_key;
	if (!act_key && server->notifs[ni].action_count > 0) {
		for (int a = 0; a < server->notifs[ni].action_count; a++) {
			if (strcmp(server->notifs[ni].actions[a].key, "default") == 0) {
				act_key = server->notifs[ni].actions[a].key;
				break;
			}
		}
		if (!act_key) act_key = server->notifs[ni].actions[0].key;
	}

	bool should_focus_app = (!explicit_action_key || strcmp(explicit_action_key, "default") == 0);
	struct wm_toplevel *target = should_focus_app ? find_toplevel_for_notif(server, ni) : NULL;

	if (act_key && act_key[0] && server->tray_bus && p_sd_bus_emit_signal) {
		p_sd_bus_emit_signal(server->tray_bus,
			"/org/freedesktop/Notifications",
			"org.freedesktop.Notifications",
			"ActionInvoked",
			"us", nid, act_key);
		if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
	}

	if (target) {
		struct wm_output *tout = output_for_toplevel(target);
		if (tout && target->workspace != tout->active_ws) {
			switch_workspace(server, tout, target->workspace);
		}
		focus_toplevel(target);
		wl_display_flush_clients(server->wl_display);
	}

	dismiss_notification(server, nid, from_cc);
}

static bool cc_update_scroll_from_y(struct wm_server *server, int which, int ly) {
	if (which == 1) {
		pthread_mutex_lock(&server->cc_mutex);
		int wc = server->wifi_count;
		pthread_mutex_unlock(&server->cc_mutex);
		if (wc <= 4) return false;
		int track_y = 168, track_h = 146;
		int thumb_h = (track_h * 4) / wc;
		if (thumb_h < 16) thumb_h = 16;
		int travel = track_h - thumb_h;
		int max_s = wc - 4;
		int ty = ly - server->cc_scroll_drag_off;
		if (ty < track_y) ty = track_y;
		if (ty > track_y + travel) ty = track_y + travel;
		int ns = travel > 0 ? ((ty - track_y) * max_s + travel / 2) / travel : 0;
		if (ns < 0) ns = 0;
		if (ns > max_s) ns = max_s;
		if (ns != server->wifi_scroll) {
			server->wifi_scroll = ns;
			return true;
		}
		return false;
	}
	if (which == 2) {
		int nc = server->notif_count;
		if (nc <= 3) return false;
		int track_y = 358, track_h = 156;
		int thumb_h = (track_h * 3) / nc;
		if (thumb_h < 18) thumb_h = 18;
		int travel = track_h - thumb_h;
		int max_s = nc - 3;
		int ty = ly - server->cc_scroll_drag_off;
		if (ty < track_y) ty = track_y;
		if (ty > track_y + travel) ty = track_y + travel;
		int ns = travel > 0 ? ((ty - track_y) * max_s + travel / 2) / travel : 0;
		if (ns < 0) ns = 0;
		if (ns > max_s) ns = max_s;
		if (ns != server->notif_scroll) {
			server->notif_scroll = ns;
			return true;
		}
		return false;
	}
	return false;
}

static void hide_control_center(struct wm_server *server) {
	if (!server->cc_active && !server->cc_closing) return;
	server->cc_active = false;
	server->cc_output = NULL;
	server->cc_hover_btn = -1;
	server->cc_scroll_drag = 0;
	server->cc_hover_sb = 0;
	server->wifi_scroll = 0;
	server->notif_scroll = 0;
	if (server->cc_tree && !server->cc_closing) {
		server->cc_closing = true;
		server->cc_target_y = server->cc_anim_y - 14.0;
		server->cc_vel_y = 0.0;
		server->cc_animating = true;
		server->cc_vel_alpha = 0.0;
		server->cc_animating_alpha = true;
		start_anim_loop(server);
	}
}

static void poll_cc_async(struct wm_server *server) {
	struct wm_task *t = calloc(1, sizeof(*t));
	if (!t) return;
	t->type = TASK_POLL_CC;
	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = t;
	else server->task_head = t;
	server->task_tail = t;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

static void render_control_center_ui(struct wm_server *server) {
	struct wm_output *out = wm_pin_output(server, &server->cc_output, server->cc_active);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	pthread_mutex_lock(&server->cc_mutex);
	bool wf_on = server->wifi_enabled;
	char pm[32];
	snprintf(pm, sizeof(pm), "%s", server->power_mode[0] ? server->power_mode : "balanced");
	int wc = server->wifi_count;
	char w_ssids[MAX_WIFI_NETS][64];
	int w_sigs[MAX_WIFI_NETS];
	bool w_acts[MAX_WIFI_NETS];
	for (int i = 0; i < wc; i++) {
		memcpy(w_ssids[i], server->wifi_nets[i].ssid, 64);
		w_sigs[i] = server->wifi_nets[i].signal;
		w_acts[i] = server->wifi_nets[i].active;
	}
	pthread_mutex_unlock(&server->cc_mutex);

	int max_wf_scroll = wc > 4 ? wc - 4 : 0;
	if (server->wifi_scroll < 0) server->wifi_scroll = 0;
	if (server->wifi_scroll > max_wf_scroll) server->wifi_scroll = max_wf_scroll;
	int wf_vis = wc - server->wifi_scroll;
	if (wf_vis > 4) wf_vis = 4;

	int w = server->cfg.cc_w >= 400 ? server->cfg.cc_w : 420;
	int h = server->cfg.cc_h >= 520 ? server->cfg.cc_h : 530;
	int half_w = (w - 36) / 2;
	int bx = ob.x + ob.width - w - 12;
	int by = ob.y + (out->bar_enabled ? BAR_H + 8 : 12);
	server->cc_x = bx; server->cc_y = by; server->cc_w = w; server->cc_h = h;

	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return;
	uint32_t *px = (uint32_t *)raw;

	int r = server->cfg.corner_radius > 0 ? server->cfg.corner_radius : 8;
	if (r > 12) r = 12;
	float bg[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.96f};
	float bdr[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.78f};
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
				double inner_cov = dist - (double)(r - 1) + 0.5;
				if (inner_cov < 0.0) inner_cov = 0.0;
				if (inner_cov > 1.0) inner_cov = 1.0;
				bdr_cov = outer_cov < inner_cov ? outer_cov : inner_cov;
			} else if (x == 0 || x == w - 1 || y == 0 || y == h - 1) bdr_cov = 1.0;
			if (outer_cov > 0.001) {
				double bg_cov = outer_cov - bdr_cov;
				if (bg_cov < 0.0) bg_cov = 0.0;
				uint8_t A = (uint8_t)llround(fmin(1.0, bg[3]*bg_cov + bdr[3]*bdr_cov) * 255.0);
				uint8_t R = (uint8_t)llround(fmin(1.0, bg[0]*bg[3]*bg_cov + bdr[0]*bdr[3]*bdr_cov) * 255.0);
				uint8_t G = (uint8_t)llround(fmin(1.0, bg[1]*bg[3]*bg_cov + bdr[1]*bdr[3]*bdr_cov) * 255.0);
				uint8_t B = (uint8_t)llround(fmin(1.0, bg[2]*bg[3]*bg_cov + bdr[2]*bdr[3]*bdr_cov) * 255.0);
				px[y * w + x] = ((uint32_t)A << 24) | ((uint32_t)R << 16) | ((uint32_t)G << 8) | B;
			}
		}
	}

	uint32_t card_off = 0xFF282522;
	uint32_t card_on = ((uint32_t)0xF0u << 24) |
		((uint32_t)llround((bg[0]*0.55f + server->cfg.accent_color[0]*0.45f) * 240.0f) << 16) |
		((uint32_t)llround((bg[1]*0.55f + server->cfg.accent_color[1]*0.45f) * 240.0f) << 8) |
		(uint32_t)llround((bg[2]*0.55f + server->cfg.accent_color[2]*0.45f) * 240.0f);

	bool night_on = (server->cfg.color_temp > 0 && server->cfg.color_temp < 6500);
	bool btn_on[4] = {wf_on, true, night_on, server->dnd};
	int col2_x = 14 + half_w + 8;
	int btn_x[4] = {14, col2_x, 14, col2_x};
	int btn_y[4] = {42, 42, 88, 88};
	for (int bi = 0; bi < 4; bi++) {
		uint32_t base_c = btn_on[bi] ? card_on : card_off;
		double hv = server->cc_btn_anim[bi];
		double pr = server->cc_btn_press[bi];
		int d = (int)llround(hv * 22.0 + pr * 28.0);
		int r0 = ((base_c >> 16) & 0xFF) + d;
		int g0 = ((base_c >> 8) & 0xFF) + d;
		int b0 = (base_c & 0xFF) + d;
		if (r0 > 255) r0 = 255;
		if (g0 > 255) g0 = 255;
		if (b0 > 255) b0 = 255;
		uint32_t bc = (0xF5u << 24) | ((uint32_t)r0 << 16) | ((uint32_t)g0 << 8) | (uint32_t)b0;
		int inset = (int)llround(pr * 2.0);
		int bx0 = btn_x[bi] + inset, by0 = btn_y[bi] + inset;
		int bw0 = half_w - inset * 2, bh0 = 38 - inset * 2;
		ui_fill_rounded_rect(px, w, h, bx0, by0, bw0, bh0, 8, bc);
		ui_stroke_rounded_rect(px, w, h, bx0, by0, bw0, bh0, 8, btn_on[bi] ? 0x55FFFFFF : 0x18FFFFFF);
	}

	ui_blend_hline(px, w, h, 14, 136, w - 28, 0x18FFFFFF);

	int wf_card_w = (wc > 4) ? (w - 32) : (w - 28);
	for (int i = 0; i < wf_vis; i++) {
		int wi = server->wifi_scroll + i;
		int ry = 168 + i * 38;
		uint32_t rc = w_acts[wi] ? card_on : card_off;
		if (server->cc_hover_btn == 10 + i) {
			int r0 = ((rc >> 16) & 0xFF) + 18, g0 = ((rc >> 8) & 0xFF) + 18, b0 = (rc & 0xFF) + 18;
			rc = (0xF5u << 24) | ((uint32_t)(r0 > 255 ? 255 : r0) << 16) | ((uint32_t)(g0 > 255 ? 255 : g0) << 8) | (uint32_t)(b0 > 255 ? 255 : b0);
		}
		ui_fill_rounded_rect(px, w, h, 14, ry, wf_card_w, 32, 7, rc);
		ui_stroke_rounded_rect(px, w, h, 14, ry, wf_card_w, 32, 7, w_acts[wi] ? 0x44FFFFFF : 0x12FFFFFF);
	}
	if (wc > 4) {
		int track_h = 146;
		int thumb_h = (track_h * 4) / wc;
		if (thumb_h < 16) thumb_h = 16;
		int thumb_y = 168 + ((track_h - thumb_h) * server->wifi_scroll) / max_wf_scroll;
		uint32_t tc = (server->cc_scroll_drag == 1) ? 0xE6FFFFFF : (server->cc_hover_sb == 1 ? 0xC8FFFFFF : 0x88FFFFFF);
		ui_fill_rounded_rect(px, w, h, w - 11, 168, 5, track_h, 2, 0x24FFFFFF);
		ui_fill_rounded_rect(px, w, h, w - 11, thumb_y, 5, thumb_h, 2, tc);
	}

	ui_blend_hline(px, w, h, 14, 326, w - 28, 0x18FFFFFF);

	int max_n_scroll = server->notif_count > 3 ? server->notif_count - 3 : 0;
	if (server->notif_scroll < 0) server->notif_scroll = 0;
	if (server->notif_scroll > max_n_scroll) server->notif_scroll = max_n_scroll;
	int n_show = server->notif_count - server->notif_scroll;
	if (n_show > 3) n_show = 3;
	if (n_show < 0) n_show = 0;
	int n_card_w = (server->notif_count > 3) ? (w - 32) : (w - 28);
	for (int i = 0; i < n_show; i++) {
		int ry = 358 + i * 54;
		uint32_t rc = (server->cc_hover_btn == 30 + i) ? 0xFF36322E : card_off;
		ui_fill_rounded_rect(px, w, h, 14, ry, n_card_w, 48, 8, rc);
		ui_stroke_rounded_rect(px, w, h, 14, ry, n_card_w, 48, 8, 0x14FFFFFF);
	}
	if (server->notif_count > 3) {
		int track_h = 156;
		int thumb_h = (track_h * 3) / server->notif_count;
		if (thumb_h < 18) thumb_h = 18;
		int thumb_y = 358 + ((track_h - thumb_h) * server->notif_scroll) / max_n_scroll;
		uint32_t tc = (server->cc_scroll_drag == 2) ? 0xE6FFFFFF : (server->cc_hover_sb == 2 ? 0xC8FFFFFF : 0x88FFFFFF);
		ui_fill_rounded_rect(px, w, h, w - 11, 358, 5, track_h, 2, 0x24FFFFFF);
		ui_fill_rounded_rect(px, w, h, w - 11, thumb_y, 5, thumb_h, 2, tc);
	}

	const char *pm_short = "Bal";
	if (strcmp(pm, "performance") == 0) pm_short = "Perf";
	else if (strcmp(pm, "power-saver") == 0) pm_short = "Save";
	char wf_lbl[32], pm_lbl[32], nl_lbl[32], dnd_lbl[32];
	snprintf(wf_lbl, sizeof(wf_lbl), "Wi-Fi: %s", wf_on ? "ON" : "OFF");
	snprintf(pm_lbl, sizeof(pm_lbl), "Pwr: %s", pm_short);
	snprintf(nl_lbl, sizeof(nl_lbl), "Warm: %s", night_on ? "ON" : "OFF");
	snprintf(dnd_lbl, sizeof(dnd_lbl), "DND: %s", server->dnd ? "ON" : "OFF");

#ifndef HAVE_PANGO
	fb_draw_text(px, w, w, h, 14, 14, 2, 0xFFF2F0EC, "Control Center");
	fb_draw_text(px, w, w, h, 24, 54, 2, 0xFFE6E4E0, wf_lbl);
	fb_draw_text(px, w, w, h, col2_x + 10, 54, 2, 0xFFE6E4E0, pm_lbl);
	fb_draw_text(px, w, w, h, 24, 100, 2, 0xFFE6E4E0, nl_lbl);
	fb_draw_text(px, w, w, h, col2_x + 10, 100, 2, 0xFFE6E4E0, dnd_lbl);
	fb_draw_text(px, w, w, h, 14, 144, 2, 0xFFB8B4AE, "Wi-Fi Networks");
	for (int i = 0; i < wf_vis; i++) {
		int wi = server->wifi_scroll + i;
		char row[56];
		snprintf(row, sizeof(row), "%s%.22s %d%%", w_acts[wi] ? "[ON] " : "     ", w_ssids[wi], w_sigs[wi]);
		fb_draw_text(px, w, w, h, 22, 176 + i * 38, 2, 0xFFE6E4E0, row);
	}
	char nhdr[32];
	snprintf(nhdr, sizeof(nhdr), "Notifications (%d)", server->notif_count);
	fb_draw_text(px, w, w, h, 14, 334, 2, 0xFFB8B4AE, nhdr);
	fb_draw_text(px, w, w, h, w - 84, 334, 2, 0xFFE66B80, "Clear");
	for (int i = 0; i < n_show; i++) {
		int ni = server->notif_count - 1 - (server->notif_scroll + i);
		const char *hdr = server->notifs[ni].summary[0] ? server->notifs[ni].summary : server->notifs[ni].app;
		const char *bdy = server->notifs[ni].body;
		if (bdy[0]) {
			fb_draw_text(px, w, w - 14, h, 22, 365 + i * 54, 2, 0xFFE6E4E0, hdr);
			fb_draw_text(px, w, w - 14, h, 22, 384 + i * 54, 2, 0xFF9E9A94, bdy);
		} else {
			fb_draw_text(px, w, w - 14, h, 22, 374 + i * 54, 2, 0xFFE6E4E0, hdr);
		}
	}
#else
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(16.5, false);
	pango_layout_set_font_description(layout, desc);
	cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
	pango_layout_set_text(layout, "Control Center", -1);
	cairo_move_to(cr, 14, 12);
	pango_cairo_show_layout(cr, layout);

	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
	pango_layout_set_width(layout, (half_w - 18) * PANGO_SCALE);
	pango_layout_set_text(layout, wf_lbl, -1); cairo_move_to(cr, 26, 52); pango_cairo_show_layout(cr, layout);
	pango_layout_set_text(layout, pm_lbl, -1); cairo_move_to(cr, col2_x + 12, 52); pango_cairo_show_layout(cr, layout);
	pango_layout_set_text(layout, nl_lbl, -1); cairo_move_to(cr, 26, 98); pango_cairo_show_layout(cr, layout);
	pango_layout_set_text(layout, dnd_lbl, -1); cairo_move_to(cr, col2_x + 12, 98); pango_cairo_show_layout(cr, layout);
	pango_layout_set_width(layout, (w - 44) * PANGO_SCALE);

	cairo_set_source_rgba(cr, 0.72, 0.70, 0.68, 1.0);
	pango_layout_set_text(layout, "Wi-Fi Networks", -1); cairo_move_to(cr, 14, 144); pango_cairo_show_layout(cr, layout);
	cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);
	for (int i = 0; i < wf_vis; i++) {
		int wi = server->wifi_scroll + i;
		char row[80];
		snprintf(row, sizeof(row), "%s%s (%d%%)", w_acts[wi] ? "[Connected] " : "", w_ssids[wi], w_sigs[wi]);
		pango_layout_set_text(layout, row, -1);
		cairo_move_to(cr, 24, 175 + i * 38);
		pango_cairo_show_layout(cr, layout);
	}
	char nhdr[32];
	snprintf(nhdr, sizeof(nhdr), "Notifications (%d)", server->notif_count);
	cairo_set_source_rgba(cr, 0.72, 0.70, 0.68, 1.0);
	pango_layout_set_text(layout, nhdr, -1); cairo_move_to(cr, 14, 334); pango_cairo_show_layout(cr, layout);
	cairo_set_source_rgba(cr, 0.90, 0.42, 0.50, 1.0);
	pango_layout_set_text(layout, "Clear", -1); cairo_move_to(cr, w - 64, 334); pango_cairo_show_layout(cr, layout);
	cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);
	pango_layout_set_single_paragraph_mode(layout, TRUE);
	for (int i = 0; i < n_show; i++) {
		int ni = server->notif_count - 1 - (server->notif_scroll + i);
		const char *hdr = server->notifs[ni].summary[0] ? server->notifs[ni].summary : server->notifs[ni].app;
		const char *bdy = server->notifs[ni].body;
		if (bdy[0]) {
			PangoFontDescription *ndesc = wm_pango_font_px(16.0, false);
			pango_layout_set_font_description(layout, ndesc);
			cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
			pango_layout_set_text(layout, hdr, -1);
			cairo_move_to(cr, 24, 364 + i * 54);
			pango_cairo_show_layout(cr, layout);
			pango_font_description_free(ndesc);
			PangoFontDescription *bdesc = wm_pango_font_px(14.5, false);
			pango_layout_set_font_description(layout, bdesc);
			cairo_set_source_rgba(cr, 0.72, 0.70, 0.68, 1.0);
			pango_layout_set_text(layout, bdy, -1);
			cairo_move_to(cr, 24, 384 + i * 54);
			pango_cairo_show_layout(cr, layout);
			pango_font_description_free(bdesc);
			pango_layout_set_font_description(layout, desc);
		} else {
			PangoFontDescription *ndesc = wm_pango_font_px(16.0, false);
			pango_layout_set_font_description(layout, ndesc);
			cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);
			pango_layout_set_text(layout, hdr, -1);
			cairo_move_to(cr, 24, 372 + i * 54);
			pango_cairo_show_layout(cr, layout);
			pango_font_description_free(ndesc);
			pango_layout_set_font_description(layout, desc);
		}
	}
	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_surface_flush(surf);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw; buf->width = w; buf->height = h; buf->stride = stride;
	bool first_open = !server->cc_active || server->cc_closing;
	server->cc_closing = false;
	if (server->cc_tree && server->cc_buf && !first_open &&
	    server->cc_buf->dst_width == 0 && server->cc_buf->buffer &&
	    server->cc_buf->buffer->width == w && server->cc_buf->buffer->height == h) {
		wlr_scene_buffer_set_buffer(server->cc_buf, &buf->base);
		wlr_buffer_drop(&buf->base);
	} else {
		if (server->cc_tree) {
			wlr_scene_node_destroy(&server->cc_tree->node);
			server->cc_tree = NULL;
			server->cc_buf = NULL;
		}
		server->cc_tree = wlr_scene_tree_create(&server->scene->tree);
		server->cc_buf = wlr_scene_buffer_create(server->cc_tree, &buf->base);
		wlr_buffer_drop(&buf->base);
	}
	if (first_open) {
		server->cc_hover_btn = -1;
		server->cc_scroll_drag = 0;
		server->cc_hover_sb = 0;
		server->wifi_scroll = 0;
		server->notif_scroll = 0;
		for (int bi = 0; bi < 4; bi++) {
			server->cc_btn_anim[bi] = 0.0;
			server->cc_btn_vel[bi] = 0.0;
			server->cc_btn_press[bi] = 0.0;
			server->cc_btn_pvel[bi] = 0.0;
		}
		server->cc_anim_y = by - 14.0;
		server->cc_target_y = by;
		server->cc_vel_y = 0.0;
		server->cc_animating = true;
		server->cc_alpha = 0.0;
		server->cc_vel_alpha = 0.0;
		server->cc_animating_alpha = true;
		wlr_scene_node_set_position(&server->cc_tree->node, bx, (int)server->cc_anim_y);
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->cc_tree->node, opacity_iter, &a0);
		start_anim_loop(server);
	} else {
		wlr_scene_node_set_position(&server->cc_tree->node, bx, (int)llround(server->cc_anim_y));
		float a = (float)server->cc_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->cc_animating_alpha) wlr_scene_node_for_each_buffer(&server->cc_tree->node, opacity_iter, &a);
	}
	wlr_scene_node_raise_to_top(&server->cc_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) {
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
	server->cc_active = true;
}

static void hide_wifi_pw_modal(struct wm_server *server) {
	if (!server->wifi_pw_active && !server->wifi_pw_closing) return;
	server->wifi_pw_active = false;
	server->wifi_pw_output = NULL;
	server->wifi_pw_buf[0] = '\0';
	if (server->wifi_pw_tree && !server->wifi_pw_closing) {
		server->wifi_pw_closing = true;
		server->wifi_pw_target_y = server->wifi_pw_anim_y - 14.0;
		server->wifi_pw_vel_y = 0.0;
		server->wifi_pw_animating = true;
		server->wifi_pw_vel_alpha = 0.0;
		server->wifi_pw_animating_alpha = true;
		start_anim_loop(server);
	}
}

static void render_wifi_pw_modal(struct wm_server *server) {
	if (server->wifi_pw_tree) {
		wlr_scene_node_destroy(&server->wifi_pw_tree->node);
		server->wifi_pw_tree = NULL;
	}
	struct wm_output *out = wm_pin_output(server, &server->wifi_pw_output, server->wifi_pw_active);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	int w = 360, h = 156;
	int bx = ob.x + (ob.width - w) / 2;
	int by = ob.y + (ob.height - h) / 2;
	server->wifi_pw_x = bx; server->wifi_pw_y = by;
	server->wifi_pw_w = w; server->wifi_pw_h = h;

	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return;
	uint32_t *px = (uint32_t *)raw;

	draw_rounded_panel_bg(px, w, h, server->cfg.canvas_color, server->cfg.accent_color, server->cfg.corner_radius);
	ui_blend_hline(px, w, h, 16, 39, w - 32, 0x18FFFFFF);
	ui_fill_rounded_rect(px, w, h, 16, 48, w - 32, 36, 7, 0xFF282522);
	ui_stroke_rounded_rect(px, w, h, 16, 48, w - 32, 36, 7, 0x20FFFFFF);
	uint32_t btn_cancel = 0xFF282522;
	uint32_t btn_ok = ((uint32_t)0xF5u << 24) |
		((uint32_t)llround((server->cfg.canvas_color[0]*0.45f + server->cfg.accent_color[0]*0.55f) * 245.0f) << 16) |
		((uint32_t)llround((server->cfg.canvas_color[1]*0.45f + server->cfg.accent_color[1]*0.55f) * 245.0f) << 8) |
		(uint32_t)llround((server->cfg.canvas_color[2]*0.45f + server->cfg.accent_color[2]*0.55f) * 245.0f);
	ui_fill_rounded_rect(px, w, h, 16, 102, 100, 32, 7, btn_cancel);
	ui_stroke_rounded_rect(px, w, h, 16, 102, 100, 32, 7, 0x18FFFFFF);
	ui_fill_rounded_rect(px, w, h, w - 126, 102, 110, 32, 7, btn_ok);
	ui_stroke_rounded_rect(px, w, h, w - 126, 102, 110, 32, 7, 0x44FFFFFF);

	char title[96];
	snprintf(title, sizeof(title), "Wi-Fi: %.20s", server->wifi_pw_ssid);
	char masked[136];
	size_t plen = strlen(server->wifi_pw_buf);
	if (plen == 0) {
		snprintf(masked, sizeof(masked), "Password");
	} else if (server->wifi_pw_show) {
		snprintf(masked, sizeof(masked), "%.24s_", server->wifi_pw_buf);
	} else {
		size_t show_n = plen > 24 ? 24 : plen;
		memset(masked, '*', show_n);
		masked[show_n] = '_';
		masked[show_n + 1] = '\0';
	}

#ifndef HAVE_PANGO
	fb_draw_text(px, w, w, h, 16, 16, 2, 0xFFF2F0EC, title);
	fb_draw_text(px, w, w, h, 24, 58, 2, plen ? 0xFFE6E4E0 : 0xFF88847E, masked);
	fb_draw_text(px, w, w, h, 16 + (100 - 6 * 12) / 2, 111, 2, 0xFFE6E4E0, "Cancel");
	fb_draw_text(px, w, w, h, (w - 126) + (110 - 7 * 12) / 2, 111, 2, 0xFFF2F0EC, "Connect");
#else
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(16.5, false);
	pango_layout_set_font_description(layout, desc);
	pango_layout_set_width(layout, (w - 32) * PANGO_SCALE);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
	cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
	pango_layout_set_text(layout, title, -1); cairo_move_to(cr, 16, 14); pango_cairo_show_layout(cr, layout);
	if (plen == 0) cairo_set_source_rgba(cr, 0.55, 0.53, 0.50, 1.0);
	pango_layout_set_text(layout, masked, -1); cairo_move_to(cr, 24, 55); pango_cairo_show_layout(cr, layout);
	int tw = 0, th = 0;
	pango_layout_set_width(layout, -1);
	cairo_set_source_rgba(cr, 0.92, 0.91, 0.89, 1.0);
	pango_layout_set_text(layout, "Cancel", -1);
	pango_layout_get_pixel_size(layout, &tw, &th);
	cairo_move_to(cr, 16.0 + (100.0 - tw) / 2.0, 102.0 + (32.0 - th) / 2.0);
	pango_cairo_show_layout(cr, layout);
	pango_layout_set_text(layout, "Connect", -1);
	pango_layout_get_pixel_size(layout, &tw, &th);
	cairo_move_to(cr, (w - 126.0) + (110.0 - tw) / 2.0, 102.0 + (32.0 - th) / 2.0);
	pango_cairo_show_layout(cr, layout);
	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw; buf->width = w; buf->height = h; buf->stride = stride;
	bool first_open = !server->wifi_pw_active || server->wifi_pw_closing;
	server->wifi_pw_closing = false;
	server->wifi_pw_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_buffer_create(server->wifi_pw_tree, &buf->base);
	wlr_buffer_drop(&buf->base);
	if (first_open) {
		server->wifi_pw_anim_y = by - 14.0;
		server->wifi_pw_target_y = by;
		server->wifi_pw_vel_y = 0.0;
		server->wifi_pw_animating = true;
		server->wifi_pw_alpha = 0.0;
		server->wifi_pw_vel_alpha = 0.0;
		server->wifi_pw_animating_alpha = true;
		wlr_scene_node_set_position(&server->wifi_pw_tree->node, bx, (int)server->wifi_pw_anim_y);
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->wifi_pw_tree->node, opacity_iter, &a0);
		start_anim_loop(server);
	} else {
		wlr_scene_node_set_position(&server->wifi_pw_tree->node, bx, (int)llround(server->wifi_pw_anim_y));
		float a = (float)server->wifi_pw_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->wifi_pw_animating_alpha) wlr_scene_node_for_each_buffer(&server->wifi_pw_tree->node, opacity_iter, &a);
	}
	wlr_scene_node_raise_to_top(&server->wifi_pw_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) {
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
	server->wifi_pw_active = true;
}

static void submit_wifi_pw(struct wm_server *server) {
	if (!server->wifi_pw_ssid[0]) { hide_wifi_pw_modal(server); return; }
	char cmd[512];
	if (server->wifi_pw_buf[0]) {
		snprintf(cmd, sizeof(cmd), "nmcli dev wifi connect \"%s\" password \"%s\" 2>/dev/null", server->wifi_pw_ssid, server->wifi_pw_buf);
	} else {
		snprintf(cmd, sizeof(cmd), "nmcli dev wifi connect \"%s\" 2>/dev/null", server->wifi_pw_ssid);
	}
	spawn_command_async(server, cmd);
	hide_wifi_pw_modal(server);
	poll_cc_async(server);
}

static void hide_power_menu(struct wm_server *server) {
	if (!server->pm_active && !server->pm_closing) return;
	server->pm_active = false;
	server->pm_output = NULL;
	if (server->pm_tree && !server->pm_closing) {
		server->pm_closing = true;
		server->pm_target_y = server->pm_anim_y - 14.0;
		server->pm_vel_y = 0.0;
		server->pm_animating = true;
		server->pm_vel_alpha = 0.0;
		server->pm_animating_alpha = true;
		start_anim_loop(server);
	}
}

static void execute_power_menu_choice(struct wm_server *server, int choice) {
	hide_power_menu(server);
	if (choice == 0) {
		wl_display_terminate(server->wl_display);
	} else if (choice == 1) {
		spawn_command_async(server, "systemctl reboot 2>/dev/null || loginctl reboot 2>/dev/null");
	} else if (choice == 2) {
		spawn_command_async(server, "systemctl poweroff 2>/dev/null || loginctl poweroff 2>/dev/null");
	}
}

static void render_power_menu_ui(struct wm_server *server) {
	if (server->pm_tree) {
		wlr_scene_node_destroy(&server->pm_tree->node);
		server->pm_tree = NULL;
	}
	struct wm_output *out = wm_pin_output(server, &server->pm_output, server->pm_active);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	int w = 290, h = 182;
	int bx = ob.x + (ob.width - w) / 2;
	int by = ob.y + (ob.height - h) / 2;
	server->pm_x = bx; server->pm_y = by; server->pm_w = w; server->pm_h = h;

	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return;
	uint32_t *px = (uint32_t *)raw;

	int r = server->cfg.corner_radius > 0 ? server->cfg.corner_radius : 8;
	if (r > 12) r = 12;
	float bg[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.96f};
	float bdr[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.84f};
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
				double inner_cov = dist - (double)(r - 1) + 0.5;
				if (inner_cov < 0.0) inner_cov = 0.0;
				if (inner_cov > 1.0) inner_cov = 1.0;
				bdr_cov = outer_cov < inner_cov ? outer_cov : inner_cov;
			} else if (x == 0 || x == w - 1 || y == 0 || y == h - 1) bdr_cov = 1.0;
			if (outer_cov > 0.001) {
				double bg_cov = outer_cov - bdr_cov;
				if (bg_cov < 0.0) bg_cov = 0.0;
				uint8_t A = (uint8_t)llround(fmin(1.0, bg[3]*bg_cov + bdr[3]*bdr_cov) * 255.0);
				uint8_t R = (uint8_t)llround(fmin(1.0, bg[0]*bg[3]*bg_cov + bdr[0]*bdr[3]*bdr_cov) * 255.0);
				uint8_t G = (uint8_t)llround(fmin(1.0, bg[1]*bg[3]*bg_cov + bdr[1]*bdr[3]*bdr_cov) * 255.0);
				uint8_t B = (uint8_t)llround(fmin(1.0, bg[2]*bg[3]*bg_cov + bdr[2]*bdr[3]*bdr_cov) * 255.0);
				px[y * w + x] = ((uint32_t)A << 24) | ((uint32_t)R << 16) | ((uint32_t)G << 8) | B;
			}
		}
	}

	const char *opts[3] = {"1  Log Out", "2  Reboot", "3  Power Off"};
	ui_blend_hline(px, w, h, 14, 36, w - 28, 0x18FFFFFF);
	for (int i = 0; i < 3; i++) {
		int ry = 44 + i * 42;
		bool sel = (i == server->pm_sel);
		uint32_t fill_c = 0xFF282522;
		uint32_t bdr_c = 0x14FFFFFF;
		if (sel) {
			int r0 = ((fill_c >> 16) & 0xFF) + 20, g0 = ((fill_c >> 8) & 0xFF) + 20, b0 = (fill_c & 0xFF) + 20;
			fill_c = (0xF5u << 24) | ((uint32_t)(r0 > 255 ? 255 : r0) << 16) | ((uint32_t)(g0 > 255 ? 255 : g0) << 8) | (uint32_t)(b0 > 255 ? 255 : b0);
			bdr_c = 0x36FFFFFF;
		}
		ui_fill_rounded_rect(px, w, h, 12, ry, w - 24, 36, 8, fill_c);
		ui_stroke_rounded_rect(px, w, h, 12, ry, w - 24, 36, 8, bdr_c);
	}

#ifndef HAVE_PANGO
	fb_draw_text(px, w, w, h, 14, 14, 2, 0xFFF2F0EC, "Session");
	for (int i = 0; i < 3; i++) {
		fb_draw_text(px, w, w, h, 24, 54 + i * 42, 2, 0xFFE6E4E0, opts[i]);
	}
#else
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(16.5, false);
	pango_layout_set_font_description(layout, desc);
	cairo_set_source_rgba(cr, 0.78, 0.76, 0.74, 1.0);
	pango_layout_set_text(layout, "Session", -1); cairo_move_to(cr, 14, 12); pango_cairo_show_layout(cr, layout);
	cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
	for (int i = 0; i < 3; i++) {
		pango_layout_set_text(layout, opts[i], -1);
		cairo_move_to(cr, 24, 53 + i * 42);
		pango_cairo_show_layout(cr, layout);
	}
	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw; buf->width = w; buf->height = h; buf->stride = stride;
	bool first_open = !server->pm_active || server->pm_closing;
	server->pm_closing = false;
	server->pm_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_buffer_create(server->pm_tree, &buf->base);
	wlr_buffer_drop(&buf->base);
	if (first_open) {
		server->pm_anim_y = by - 14.0;
		server->pm_target_y = by;
		server->pm_vel_y = 0.0;
		server->pm_animating = true;
		server->pm_alpha = 0.0;
		server->pm_vel_alpha = 0.0;
		server->pm_animating_alpha = true;
		wlr_scene_node_set_position(&server->pm_tree->node, bx, (int)server->pm_anim_y);
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->pm_tree->node, opacity_iter, &a0);
		start_anim_loop(server);
	} else {
		wlr_scene_node_set_position(&server->pm_tree->node, bx, (int)llround(server->pm_anim_y));
		float a = (float)server->pm_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->pm_animating_alpha) wlr_scene_node_for_each_buffer(&server->pm_tree->node, opacity_iter, &a);
	}
	wlr_scene_node_raise_to_top(&server->pm_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) {
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
	server->pm_active = true;
}

static void toggle_power_menu(struct wm_server *server) {
	if (server->pm_active) {
		hide_power_menu(server);
		return;
	}
	server->pm_sel = -1;
	render_power_menu_ui(server);
}

static void hide_polkit_modal(struct wm_server *server) {
	memset(server->pk_pw_buf, 0, sizeof(server->pk_pw_buf));
	server->pk_verifying = false;
	server->pk_err[0] = '\0';
	if (!server->pk_active && !server->pk_closing) return;
	server->pk_active = false;
	server->pk_output = NULL;
	if (server->pk_tree && !server->pk_closing) {
		server->pk_closing = true;
		server->pk_target_y = server->pk_anim_y - 14.0;
		server->pk_vel_y = 0.0;
		server->pk_animating = true;
		server->pk_vel_alpha = 0.0;
		server->pk_animating_alpha = true;
		start_anim_loop(server);
	}
}

static void finish_polkit_auth(struct wm_server *server, bool ok) {
	server->pk_verifying = false;
	if (ok) {
		if (server->pk_msg && p_sd_bus_reply_method_return) {
			p_sd_bus_reply_method_return(server->pk_msg, "");
			if (p_sd_bus_flush && server->sys_bus) p_sd_bus_flush(server->sys_bus);
			p_sd_bus_message_unref(server->pk_msg);
			server->pk_msg = NULL;
		}
		hide_polkit_modal(server);
	} else {
		server->pk_pw_buf[0] = '\0';
		snprintf(server->pk_err, sizeof(server->pk_err), "Authentication failed");
		if (server->pk_active) render_polkit_modal(server);
	}
}

static bool output_has_fullscreen(struct wm_server *server, struct wm_output *out) {
	if (!server || !out || server->overview_mode || server->lock_active || server->lock_closing) return false;
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->is_fullscreen && !t->minimized && !t->closing &&
		    output_for_toplevel(t) == out && t->workspace == out->active_ws) {
			return true;
		}
	}
	return false;
}

static bool any_output_fullscreen(struct wm_server *server) {
	if (!server) return false;
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (output_has_fullscreen(server, out)) return true;
	}
	return false;
}

static bool all_outputs_fullscreen(struct wm_server *server) {
	if (!server || wl_list_empty(&server->outputs)) return false;
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (!output_has_fullscreen(server, out)) return false;
	}
	return true;
}

static void fs_boost_priority(struct wm_toplevel *t) {
	if (!t || t->fs_prio_boosted) return;
	if (!t->xdg_toplevel || !t->xdg_toplevel->base || !t->xdg_toplevel->base->surface ||
	    !t->xdg_toplevel->base->surface->resource) return;
	struct wl_client *client = wl_resource_get_client(t->xdg_toplevel->base->surface->resource);
	if (!client) return;
	pid_t pid = 0;
	wl_client_get_credentials(client, &pid, NULL, NULL);
	if (pid <= 0 || pid == getpid()) return;
	errno = 0;
	int orig = getpriority(PRIO_PROCESS, pid);
	if (errno != 0) orig = 0;
	if (orig <= -10) return;
	if (setpriority(PRIO_PROCESS, pid, -10) == 0 || setpriority(PRIO_PROCESS, pid, -5) == 0) {
		t->fs_pid = pid;
		t->fs_orig_nice = orig;
		t->fs_prio_boosted = true;
	}
}

static void fs_restore_priority(struct wm_toplevel *t) {
	if (!t || !t->fs_prio_boosted) return;
	if (t->fs_pid > 0) {
		setpriority(PRIO_PROCESS, t->fs_pid, t->fs_orig_nice);
	}
	t->fs_pid = 0;
	t->fs_orig_nice = 0;
	t->fs_prio_boosted = false;
}

static void sync_fullscreen_bar_nodes(struct wm_server *server) {
	if (!server) return;
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		bool has_fs = output_has_fullscreen(server, out);
		if (has_fs || (server->lock_active && !server->lock_closing)) {
			if (out->bar_node) wlr_scene_node_set_enabled(&out->bar_node->node, false);
		} else if (out->bar_enabled) {
			if (out->bar_node) {
				wlr_scene_node_set_enabled(&out->bar_node->node, true);
				wlr_scene_node_place_above(&out->bar_node->node, &server->bg_tree->node);
				if (server->overview_tree) wlr_scene_node_place_above(&out->bar_node->node, &server->overview_tree->node);
				if (server->lock_closing && server->lock_tree) {
					wlr_scene_node_place_above(&out->bar_node->node, &server->lock_tree->node);
				}
			} else {
				update_output_bar(server, out);
			}
		}
		struct wm_toplevel *active_fs = NULL;
		if (has_fs) {
			struct wm_toplevel *cand;
			wl_list_for_each(cand, &server->toplevels, link) {
				if (output_for_toplevel(cand) != out) continue;
				if (cand->is_fullscreen && !cand->minimized && !cand->closing && cand->workspace == out->active_ws) {
					active_fs = cand;
					break;
				}
			}
		}
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (output_for_toplevel(t) != out) continue;
			bool is_active_fs = (active_fs && t == active_fs);
			bool is_fs_child = (active_fs && t->xdg_toplevel && t->xdg_toplevel->parent == active_fs->xdg_toplevel &&
			                    !t->minimized && !t->closing && t->workspace == out->active_ws);
			bool is_fs_pending = (has_fs && !t->minimized && !t->closing && t->workspace == out->active_ws &&
			                      (t->pending_fullscreen || (t->xdg_toplevel && t->xdg_toplevel->requested.fullscreen)));
			bool is_focused_on_out = (has_fs && t->active && !t->minimized && !t->closing && t->workspace == out->active_ws);
			if (is_active_fs) {
				fs_boost_priority(t);
				if (t->scene_tree) wlr_scene_node_set_enabled(&t->scene_tree->node, true);
				if (t->content_tree) wlr_scene_node_set_enabled(&t->content_tree->node, true);
			} else {
				fs_restore_priority(t);
				if (has_fs && !server->overview_mode && t->scene_tree &&
				    !is_fs_child && !is_fs_pending && !is_focused_on_out &&
				    !(t == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE)) {
					wlr_scene_node_set_enabled(&t->scene_tree->node, false);
				} else if ((is_fs_child || is_fs_pending || is_focused_on_out) && !server->overview_mode && t->scene_tree) {
					wlr_scene_node_set_enabled(&t->scene_tree->node, true);
					if (t->content_tree) wlr_scene_node_set_enabled(&t->content_tree->node, true);
				} else if (!has_fs && !server->overview_mode && t->scene_tree &&
				           !t->minimized && !t->closing && !t->hidden_by_show_desktop &&
				           !server->show_desktop_active && t->workspace == out->active_ws) {
					wlr_scene_node_set_enabled(&t->scene_tree->node, true);
				}
			}
		}
	}
}

static struct wlr_buffer *make_solid_1x1_buffer(uint32_t argb) {
	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	if (!buf) return NULL;
	uint8_t *raw = malloc(4);
	if (!raw) { free(buf); return NULL; }
	((uint32_t *)raw)[0] = argb;
	buf->data = raw;
	buf->width = 1;
	buf->height = 1;
	buf->stride = 4;
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, 1, 1);
	return &buf->base;
}

static void preload_lock_wallpaper(struct wm_server *server) {
	if (!server) return;
	const char *lwp = server->cfg.lock_wallpaper[0] ? server->cfg.lock_wallpaper : server->cfg.wallpaper;
	if (!lwp[0]) return;
	if (server->lock_wp_buf && strcmp(server->cur_lock_wp_path, lwp) == 0) return;
	if (server->lock_wp_loading && strcmp(server->loading_lock_wp_path, lwp) == 0) return;
	server->lock_wp_loading = true;
	snprintf(server->loading_lock_wp_path, sizeof(server->loading_lock_wp_path), "%s", lwp);
	struct wm_task *wtask = calloc(1, sizeof(*wtask));
	if (wtask) {
		wtask->type = TASK_LOAD_WALLPAPER;
		snprintf(wtask->cmd, sizeof(wtask->cmd), "%s", lwp);
		wtask->arg_bool = true;
		wtask->arg_int = 1;
		pthread_mutex_lock(&server->queue_mutex);
		if (server->task_tail) server->task_tail->next = wtask;
		else server->task_head = wtask;
		server->task_tail = wtask;
		pthread_cond_signal(&server->queue_cond);
		pthread_mutex_unlock(&server->queue_mutex);
	} else {
		server->lock_wp_loading = false;
	}
}

static void render_lock_screen(struct wm_server *server) {
	if (!server || !server->lock_active) return;
	if (server->lock_tree) {
		wlr_scene_node_destroy(&server->lock_tree->node);
		server->lock_tree = NULL;
	}
	server->lock_tree = wlr_scene_tree_create(&server->scene->tree);
	if (!server->lock_tree) return;

	const char *lwp = server->cfg.lock_wallpaper[0] ? server->cfg.lock_wallpaper : server->cfg.wallpaper;
	if (server->lock_wp_buf && strcmp(server->cur_lock_wp_path, lwp) != 0) {
		wlr_buffer_unlock(server->lock_wp_buf);
		server->lock_wp_buf = NULL;
	}
	if (!server->lock_wp_buf && lwp[0]) {
		struct wm_output *wout;
		wl_list_for_each(wout, &server->outputs, link) {
			if (wout->wp_buf && wout->cur_wp_blur && strcmp(wout->cur_wp_path, lwp) == 0) {
				server->lock_wp_buf = wlr_buffer_lock(wout->wp_buf);
				snprintf(server->cur_lock_wp_path, sizeof(server->cur_lock_wp_path), "%s", lwp);
				break;
			}
		}
	}
	if (!server->lock_wp_buf && lwp[0]) {
		if (!server->lock_wp_loading || strcmp(server->loading_lock_wp_path, lwp) != 0) {
			server->lock_wp_loading = true;
			snprintf(server->loading_lock_wp_path, sizeof(server->loading_lock_wp_path), "%s", lwp);
			struct wm_task *wtask = calloc(1, sizeof(*wtask));
			if (wtask) {
				wtask->type = TASK_LOAD_WALLPAPER;
				snprintf(wtask->cmd, sizeof(wtask->cmd), "%s", lwp);
				wtask->arg_bool = true;
				wtask->arg_int = 1;
				pthread_mutex_lock(&server->queue_mutex);
				if (server->task_tail) server->task_tail->next = wtask;
				else server->task_head = wtask;
				server->task_tail = wtask;
				pthread_cond_signal(&server->queue_cond);
				pthread_mutex_unlock(&server->queue_mutex);
			} else {
				server->lock_wp_loading = false;
			}
		}
	}

	struct wm_output *primary = wm_pin_output(server, &server->lock_output, server->lock_active);
	if (!primary && !wl_list_empty(&server->outputs)) {
		primary = wl_container_of(server->outputs.next, primary, link);
	}

	uint32_t bg_argb = 0xFF000000u |
		((uint32_t)llround(server->cfg.canvas_color[0] * 255.0f) << 16) |
		((uint32_t)llround(server->cfg.canvas_color[1] * 255.0f) << 8) |
		(uint32_t)llround(server->cfg.canvas_color[2] * 255.0f);
	struct wlr_buffer *solid_bg = server->lock_wp_buf ? NULL : make_solid_1x1_buffer(bg_argb);
	struct wlr_buffer *dim_buf = make_solid_1x1_buffer(0x52000000u);

	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		struct wlr_box ob;
		wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
		if (ob.width <= 0 || ob.height <= 0) continue;

		if (server->lock_wp_buf) {
			struct wlr_scene_buffer *sb = wlr_scene_buffer_create(server->lock_tree, server->lock_wp_buf);
			int bw = server->lock_wp_buf->width;
			int bh = server->lock_wp_buf->height;
			if (bw > 0 && bh > 0) {
				double scale_x = (double)ob.width / bw;
				double scale_y = (double)ob.height / bh;
				double scale = scale_x > scale_y ? scale_x : scale_y;
				double src_w = ob.width / scale;
				double src_h = ob.height / scale;
				double sx = (bw - src_w) / 2.0;
				double sy = (bh - src_h) / 2.0;
				if (sx < 0.0) sx = 0.0;
				if (sy < 0.0) sy = 0.0;
				if (sx + src_w > bw) src_w = bw - sx;
				if (sy + src_h > bh) src_h = bh - sy;
				struct wlr_fbox src_box = { .x = sx, .y = sy, .width = src_w, .height = src_h };
				wlr_scene_buffer_set_source_box(sb, &src_box);
			}
			wlr_scene_buffer_set_dest_size(sb, ob.width, ob.height);
			wlr_scene_node_set_position(&sb->node, ob.x, ob.y);
		} else if (solid_bg) {
			struct wlr_scene_buffer *sb = wlr_scene_buffer_create(server->lock_tree, solid_bg);
			wlr_scene_buffer_set_dest_size(sb, ob.width, ob.height);
			wlr_scene_node_set_position(&sb->node, ob.x, ob.y);
		}
		if (dim_buf) {
			struct wlr_scene_buffer *db = wlr_scene_buffer_create(server->lock_tree, dim_buf);
			wlr_scene_buffer_set_dest_size(db, ob.width, ob.height);
			wlr_scene_node_set_position(&db->node, ob.x, ob.y);
		}

		if (out == primary) {
			int cw = 360, ch = 152;
			if (cw > ob.width - 32) cw = ob.width - 32;
			if (ch > ob.height - 32) ch = ob.height - 32;
			if (cw >= 180 && ch >= 120) {
				size_t stride = (size_t)cw * 4;
				uint8_t *raw = calloc((size_t)ch, stride);
				if (raw) {
					uint32_t *px = (uint32_t *)raw;
					uint32_t lock_acc_bdr = ((uint32_t)0xB0u << 24) |
						((uint32_t)llround(server->cfg.accent_color[0] * 255.0f) << 16) |
						((uint32_t)llround(server->cfg.accent_color[1] * 255.0f) << 8) |
						(uint32_t)llround(server->cfg.accent_color[2] * 255.0f);
					uint32_t lock_acc_soft = ((uint32_t)0x58u << 24) |
						((uint32_t)llround(server->cfg.accent_color[0] * 255.0f) << 16) |
						((uint32_t)llround(server->cfg.accent_color[1] * 255.0f) << 8) |
						(uint32_t)llround(server->cfg.accent_color[2] * 255.0f);

					time_t now_t = time(NULL);
					struct tm tm_now;
					localtime_r(&now_t, &tm_now);
					char time_str[16];
					snprintf(time_str, sizeof(time_str), "%02d:%02d", tm_now.tm_hour, tm_now.tm_min);

					size_t plen = strlen(server->lock_pw_buf);
					uint32_t input_bdr = server->lock_err[0] ? 0xAAFF6E6E : (plen > 0 ? lock_acc_bdr : lock_acc_soft);
					ui_fill_rounded_rect(px, cw, ch, 22, 84, cw - 44, 44, 8, 0xFF282522);
					ui_stroke_rounded_rect(px, cw, ch, 22, 84, cw - 44, 44, 8, input_bdr);

					char masked[160];
					if (server->lock_verifying) {
						snprintf(masked, sizeof(masked), "Verifying...");
					} else if (plen == 0) {
						snprintf(masked, sizeof(masked), "Password");
					} else if (server->lock_pw_show) {
						int lpos = server->lock_pw_pos;
						if (lpos < 0) lpos = 0;
						if ((size_t)lpos > plen) lpos = (int)plen;
						snprintf(masked, sizeof(masked), "%.*s|%s", lpos, server->lock_pw_buf, server->lock_pw_buf + lpos);
					} else {
						int lpos = server->lock_pw_pos;
						if (lpos < 0) lpos = 0;
						if ((size_t)lpos > plen) lpos = (int)plen;
						size_t n_before = 0, n_after = 0;
						for (size_t bi = 0; bi < (size_t)lpos; bi++) {
							if (((unsigned char)server->lock_pw_buf[bi] & 0xC0) != 0x80) n_before++;
						}
						for (size_t bi = (size_t)lpos; bi < plen; bi++) {
							if (((unsigned char)server->lock_pw_buf[bi] & 0xC0) != 0x80) n_after++;
						}
						if (n_before > 24) n_before = 24;
						if (n_before + n_after > 24) n_after = 24 - n_before;
						memset(masked, '*', n_before);
						masked[n_before] = '|';
						memset(masked + n_before + 1, '*', n_after);
						masked[n_before + 1 + n_after] = '\0';
					}

#ifdef HAVE_PANGO
					cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, cw, ch, (int)stride);
					cairo_t *cr = cairo_create(surf);
					PangoLayout *layout = pango_cairo_create_layout(cr);
					PangoFontDescription *tdesc = wm_pango_font_px(38.0, true);
					pango_layout_set_font_description(layout, tdesc);
					pango_layout_set_text(layout, time_str, -1);
					int tw = 0, th = 0;
					pango_layout_get_pixel_size(layout, &tw, &th);
					cairo_set_source_rgba(cr, 0.96, 0.95, 0.93, 1.0);
					cairo_move_to(cr, (cw - tw) / 2.0, 22.0);
					pango_cairo_show_layout(cr, layout);
					pango_font_description_free(tdesc);

					if (masked[0]) {
						PangoFontDescription *pdesc = wm_pango_font_px(15.5, false);
						pango_layout_set_font_description(layout, pdesc);
						pango_layout_set_width(layout, (cw - 72) * PANGO_SCALE);
						pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
						pango_layout_set_single_paragraph_mode(layout, TRUE);
						pango_layout_set_text(layout, masked, -1);
						pango_layout_get_pixel_size(layout, &tw, &th);
						if (plen == 0 && !server->lock_verifying) cairo_set_source_rgba(cr, 0.56, 0.54, 0.51, 1.0);
						else cairo_set_source_rgba(cr, 0.96, 0.95, 0.93, 1.0);
						cairo_move_to(cr, 36.0, 84.0 + (44.0 - th) / 2.0);
						pango_cairo_show_layout(cr, layout);
						pango_font_description_free(pdesc);
					}
					g_object_unref(layout);
					cairo_surface_flush(surf);
					cairo_destroy(cr);
					cairo_surface_destroy(surf);
#else
					int time_w = (int)strlen(time_str) * 24;
					fb_draw_text(px, cw, cw, ch, (cw - time_w) / 2, 24, 4, 0xFFF5F2EE, time_str);
					if (masked[0]) {
						fb_draw_text(px, cw, cw - 36, ch, 36, 99, 2, (plen == 0 && !server->lock_verifying) ? 0xFF8A827A : 0xFFF5F2EE, masked);
					}
#endif

					struct wm_raw_pixels crp = { raw, cw, ch, stride };
					struct wlr_buffer *cbuf = wrap_raw_pixels(&crp);
					if (cbuf) {
						struct wlr_scene_buffer *csb = wlr_scene_buffer_create(server->lock_tree, cbuf);
						wlr_scene_node_set_position(&csb->node, ob.x + (ob.width - cw) / 2, ob.y + (ob.height - ch) / 2);
						wlr_buffer_drop(cbuf);
					} else {
						free(raw);
					}
				}
			}
		}
	}

	if (solid_bg) wlr_buffer_drop(solid_bg);
	if (dim_buf) wlr_buffer_drop(dim_buf);

	float a = (float)server->lock_alpha;
	if (a < 0.0f) a = 0.0f;
	if (a > 1.0f) a = 1.0f;
	wlr_scene_node_for_each_buffer(&server->lock_tree->node, opacity_iter, &a);
	wlr_scene_node_raise_to_top(&server->lock_tree->node);
}

static void submit_lock_auth(struct wm_server *server) {
	if (!server->lock_active || server->lock_verifying || server->lock_closing) return;
	server->lock_verifying = true;
	server->lock_err[0] = '\0';
	render_lock_screen(server);
	struct wm_task *t = calloc(1, sizeof(*t));
	if (!t) {
		server->lock_verifying = false;
		snprintf(server->lock_err, sizeof(server->lock_err), "Out of memory");
		render_lock_screen(server);
		return;
	}
	struct passwd *pw = getpwuid(getuid());
	const char *uname = (pw && pw->pw_name) ? pw->pw_name : "root";
	t->type = TASK_LOCK_AUTH;
	snprintf(t->cmd, sizeof(t->cmd), "%.63s", uname);
	t->payload = strdup(server->lock_pw_buf);
	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = t;
	else server->task_head = t;
	server->task_tail = t;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

static void finish_lock_auth(struct wm_server *server, bool ok) {
	server->lock_verifying = false;
	if (!server->lock_active) {
		memset(server->lock_pw_buf, 0, sizeof(server->lock_pw_buf));
		server->lock_pw_pos = 0;
		return;
	}
	if (ok) {
		memset(server->lock_pw_buf, 0, sizeof(server->lock_pw_buf));
		server->lock_pw_pos = 0;
		server->lock_err[0] = '\0';
		server->lock_closing = true;
		server->lock_animating_alpha = true;
		sync_fullscreen_bar_nodes(server);
		start_anim_loop(server);
	} else {
		memset(server->lock_pw_buf, 0, sizeof(server->lock_pw_buf));
		server->lock_pw_pos = 0;
		snprintf(server->lock_err, sizeof(server->lock_err), "Wrong password");
		render_lock_screen(server);
	}
}

static void start_lock_screen(struct wm_server *server) {
	if (!server || server->lock_active) return;
	if (server->overview_mode) toggle_overview(server);
	if (server->launcher_active) toggle_launcher(server);
	if (server->switcher_active) {
		server->switcher_active = false;
		if (server->switcher_tree) { wlr_scene_node_destroy(&server->switcher_tree->node); server->switcher_tree = NULL; }
	}
	if (server->pm_active) hide_power_menu(server);
	if (server->wifi_pw_active) hide_wifi_pw_modal(server);
	if (server->tray_menu_active) hide_tray_menu(server);
	if (server->min_active) toggle_minimized_menu(server);
	if (server->cc_active) toggle_control_center(server);
	if (server->vol_active) {
		server->vol_active = false;
		server->vol_output = NULL;
		if (server->vol_tree) { wlr_scene_node_destroy(&server->vol_tree->node); server->vol_tree = NULL; server->vol_buf = NULL; }
	}
	if (server->cal_active) {
		server->cal_active = false;
		server->cal_output = NULL;
		if (server->cal_tree) { wlr_scene_node_destroy(&server->cal_tree->node); server->cal_tree = NULL; }
	}
	if (server->sys_active) {
		server->sys_active = false;
		server->sys_output = NULL;
		if (server->sys_tree) { wlr_scene_node_destroy(&server->sys_tree->node); server->sys_tree = NULL; }
	}
	if (server->screenshot_mode) hide_screenshot_ui(server);
	if (server->desktop_menu_active) hide_desktop_menu(server);
	if (server->desktop_rename_active) hide_desktop_rename(server);
	if (server->notif_tree) {
		wlr_scene_node_destroy(&server->notif_tree->node);
		server->notif_tree = NULL;
		server->notif_slot_count = 0;
		server->notif_closing = false;
		server->notif_animating = false;
		server->notif_animating_alpha = false;
		server->notif_output = NULL;
	}
	server->color_picker_mode = false;

	if (server->active_constraint) {
		wlr_pointer_constraint_v1_send_deactivated(server->active_constraint);
		server->active_constraint = NULL;
	}
	server->lock_prev_focus = focused_wm_toplevel(server);
	wlr_seat_keyboard_clear_focus(server->seat);
	wlr_seat_pointer_clear_focus(server->seat);

	server->lock_active = true;
	server->lock_closing = false;
	server->lock_verifying = false;
	memset(server->lock_pw_buf, 0, sizeof(server->lock_pw_buf));
	server->lock_pw_pos = 0;
	server->lock_pw_show = false;
	server->lock_err[0] = '\0';
	server->lock_alpha = 0.0;
	server->lock_vel_alpha = 0.0;
	server->lock_animating_alpha = true;
	sync_fullscreen_bar_nodes(server);
	render_lock_screen(server);
	start_anim_loop(server);
}

static void cancel_polkit_auth(struct wm_server *server) {
	if (server->pk_msg) {
		if (p_sd_bus_reply_method_errorf) {
			p_sd_bus_reply_method_errorf(server->pk_msg, "org.freedesktop.PolicyKit1.Error.Cancelled", "Authentication cancelled");
		} else if (p_sd_bus_reply_method_return) {
			p_sd_bus_reply_method_return(server->pk_msg, "");
		}
		if (p_sd_bus_flush && server->sys_bus) p_sd_bus_flush(server->sys_bus);
		p_sd_bus_message_unref(server->pk_msg);
		server->pk_msg = NULL;
	}
	hide_polkit_modal(server);
}

static void poll_mixer_async(struct wm_server *server) {
	struct wm_task *t = calloc(1, sizeof(*t));
	if (!t) return;
	t->type = TASK_POLL_MIXER;
	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = t;
	else server->task_head = t;
	server->task_tail = t;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

static void draw_rounded_panel_bg(uint32_t *px, int w, int h, const float *canvas_col, const float *accent_col, int rad) {
	if (rad < 2) rad = 10;
	if (rad > 12) rad = 12;
	double inv_h = h > 1 ? 1.0 / (double)(h - 1) : 0.0;
	for (int y = 0; y < h; y++) {
		double t = y * inv_h;
		double lum = 1.07 - 0.14 * t;
		double lift = 0.015 * (1.0 - t);
		float bg[4] = {
			(float)fmin(1.0, canvas_col[0] * lum + lift),
			(float)fmin(1.0, canvas_col[1] * lum + lift),
			(float)fmin(1.0, canvas_col[2] * lum + lift),
			0.97f
		};
		float ba = (float)(0.56 - 0.28 * t);
		float bdr[4] = {accent_col[0], accent_col[1], accent_col[2], ba};
		uint32_t bg_u32 = ((uint32_t)llround(bg[3] * 255.0) << 24) |
			((uint32_t)llround(bg[0] * bg[3] * 255.0) << 16) |
			((uint32_t)llround(bg[1] * bg[3] * 255.0) << 8) |
			(uint32_t)llround(bg[2] * bg[3] * 255.0);
		uint32_t bdr_u32 = ((uint32_t)llround(bdr[3] * 255.0) << 24) |
			((uint32_t)llround(bdr[0] * bdr[3] * 255.0) << 16) |
			((uint32_t)llround(bdr[1] * bdr[3] * 255.0) << 8) |
			(uint32_t)llround(bdr[2] * bdr[3] * 255.0);
		if (y >= rad && y < h - rad && w > 2) {
			uint32_t *row = px + y * w;
			row[0] = bdr_u32;
			for (int x = 1; x < w - 1; x++) row[x] = bg_u32;
			row[w - 1] = bdr_u32;
			continue;
		}
		for (int x = 0; x < w; x++) {
			double dx = 0.0, dy = 0.0;
			if (x < rad) dx = (rad - 0.5) - x;
			else if (x >= w - rad) dx = x - (w - rad - 0.5);
			if (y < rad) dy = (rad - 0.5) - y;
			else if (y >= h - rad) dy = y - (h - rad - 0.5);
			double outer_cov = 1.0, bdr_cov = 0.0;
			if (dx > 0.0 && dy > 0.0) {
				double dist = sqrt(dx * dx + dy * dy);
				outer_cov = (double)rad - dist + 0.5;
				if (outer_cov < 0.0) outer_cov = 0.0;
				if (outer_cov > 1.0) outer_cov = 1.0;
				double inner_cov = dist - (double)(rad - 1) + 0.5;
				if (inner_cov < 0.0) inner_cov = 0.0;
				if (inner_cov > 1.0) inner_cov = 1.0;
				bdr_cov = outer_cov < inner_cov ? outer_cov : inner_cov;
			} else if (x == 0 || x == w - 1 || y == 0 || y == h - 1) bdr_cov = 1.0;
			if (outer_cov > 0.001) {
				double bg_cov = outer_cov - bdr_cov;
				if (bg_cov < 0.0) bg_cov = 0.0;
				uint8_t A = (uint8_t)llround(fmin(1.0, bg[3]*bg_cov + bdr[3]*bdr_cov) * 255.0);
				uint8_t R = (uint8_t)llround(fmin(1.0, bg[0]*bg[3]*bg_cov + bdr[0]*bdr[3]*bdr_cov) * 255.0);
				uint8_t G = (uint8_t)llround(fmin(1.0, bg[1]*bg[3]*bg_cov + bdr[1]*bdr[3]*bdr_cov) * 255.0);
				uint8_t B = (uint8_t)llround(fmin(1.0, bg[2]*bg[3]*bg_cov + bdr[2]*bdr[3]*bdr_cov) * 255.0);
				px[y * w + x] = ((uint32_t)A << 24) | ((uint32_t)R << 16) | ((uint32_t)G << 8) | B;
			}
		}
	}
	ui_blend_hline(px, w, h, rad + 1, 1, w - 2 * rad - 2, 0x14FFFFFF);
}

static void hide_volume_panel(struct wm_server *server) {
	server->vol_drag_row = -1;
	server->vol_hover_btn = -1;
	if (!server->vol_active && !server->vol_closing) return;
	server->vol_active = false;
	server->vol_output = NULL;
	if (server->vol_tree && !server->vol_closing) {
		server->vol_closing = true;
		server->vol_target_y = server->vol_y - 14.0;
		server->vol_vel_y = 0.0;
		server->vol_animating = true;
		server->vol_vel_alpha = 0.0;
		server->vol_animating_alpha = true;
		start_anim_loop(server);
	}
}

static void render_volume_panel_ui(struct wm_server *server) {
	struct wm_output *out = wm_pin_output(server, &server->vol_output, server->vol_active);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	int out_vol = __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE);
	if (out_vol < 0) out_vol = 50;
	pthread_mutex_lock(&server->cc_mutex);
	bool out_muted = server->vol_sink_muted;
	int mic_vol = server->vol_mic;
	bool mic_muted = server->vol_mic_muted;
	int sc = server->vol_stream_count;
	int s_vol[4];
	bool s_mute[4];
	char s_name[4][64];
	for (int i = 0; i < sc && i < 4; i++) {
		s_vol[i] = server->vol_streams[i].vol;
		s_mute[i] = server->vol_streams[i].muted;
		memcpy(s_name[i], server->vol_streams[i].name, 64);
		s_name[i][63] = '\0';
	}
	int oc = server->vol_out_count;
	char o_label[4][64];
	bool o_act[4];
	for (int i = 0; i < oc && i < 4; i++) {
		memcpy(o_label[i], server->vol_outs[i].label, 64);
		o_label[i][63] = '\0';
		o_act[i] = server->vol_outs[i].active;
	}
	pthread_mutex_unlock(&server->cc_mutex);

	int min_count = 0;
	struct wm_toplevel *mt;
	wl_list_for_each(mt, &server->toplevels, link) { if (mt->minimized) min_count++; }
	int total_tray = server->tray_count + min_count;
	int tray_w = total_tray > 0 ? (total_tray * 22 + 8) : 0;

	int w = 320;
	int apps_h = (sc > 0 ? sc * 46 : 26);
	int out_y0 = 138 + apps_h + 6;
	int out_sec_h = (oc > 0) ? (22 + oc * 32 + 6) : 0;
	int h = out_y0 + out_sec_h + 8;
	int bx = ob.x + ob.width - tray_w - w - 10;
	if (bx < ob.x + 8) bx = ob.x + 8;
	if (bx + w > ob.x + ob.width - 8) bx = ob.x + ob.width - w - 8;
	int by = ob.y + (out->bar_enabled ? BAR_H + 6 : 10);
	server->vol_x = bx; server->vol_y = by; server->vol_w = w; server->vol_h = h;

	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return;
	uint32_t *px = (uint32_t *)raw;

	draw_rounded_panel_bg(px, w, h, server->cfg.canvas_color, server->cfg.accent_color, server->cfg.corner_radius);
	uint32_t acc_col = ((uint32_t)0xFFu << 24) |
		((uint32_t)llround(server->cfg.accent_color[0] * 255.0f) << 16) |
		((uint32_t)llround(server->cfg.accent_color[1] * 255.0f) << 8) |
		(uint32_t)llround(server->cfg.accent_color[2] * 255.0f);
	uint32_t track_col = 0xFF282522;
	uint32_t muted_col = 0xFF5A5652;
	uint32_t btn_m_off = 0xFF322E2B;
	uint32_t btn_m_on = 0xFFD95368;

	int row_cnt = 2 + sc;
	for (int r = 0; r < row_cnt; r++) {
		int ry = 42 + r * 46;
		int pct = (r == 0) ? out_vol : (r == 1 ? mic_vol : s_vol[r - 2]);
		bool muted = (r == 0) ? out_muted : (r == 1 ? mic_muted : s_mute[r - 2]);
		if (pct < 0) pct = 0;
		if (pct > 100) pct = 100;
		uint32_t m_fill = muted ? btn_m_on : btn_m_off;
		uint32_t m_bdr = muted ? 0x44FFFFFF : 0x14FFFFFF;
		if (server->vol_hover_btn == r) {
			int r0 = ((m_fill >> 16) & 0xFF) + 20, g0 = ((m_fill >> 8) & 0xFF) + 20, b0 = (m_fill & 0xFF) + 20;
			m_fill = (0xFFu << 24) | ((uint32_t)(r0 > 255 ? 255 : r0) << 16) | ((uint32_t)(g0 > 255 ? 255 : g0) << 8) | (uint32_t)(b0 > 255 ? 255 : b0);
			m_bdr = muted ? 0x66FFFFFF : 0x36FFFFFF;
		}
		ui_fill_rounded_rect(px, w, h, w - 46, ry - 4, 32, 24, 6, m_fill);
		ui_stroke_rounded_rect(px, w, h, w - 46, ry - 4, 32, 24, 6, m_bdr);
		int sy = ry + 24;
		int sw = w - 32;
		ui_fill_rounded_rect(px, w, h, 16, sy, sw, 8, 4, track_col);
		int fw = (sw * pct) / 100;
		if (fw > 0) ui_fill_rounded_rect(px, w, h, 16, sy, fw, 8, 4, muted ? muted_col : acc_col);
		int kx = 16 + fw - 4;
		if (kx < 14) kx = 14;
		if (kx > w - 24) kx = w - 24;
		ui_fill_rounded_rect(px, w, h, kx, sy - 3, 8, 14, 4, 0xFFF2F0EC);
	}
	uint32_t dev_act_col = ((uint32_t)0xF5u << 24) |
		((uint32_t)llround((server->cfg.canvas_color[0]*0.45f + server->cfg.accent_color[0]*0.55f) * 245.0f) << 16) |
		((uint32_t)llround((server->cfg.canvas_color[1]*0.45f + server->cfg.accent_color[1]*0.55f) * 245.0f) << 8) |
		(uint32_t)llround((server->cfg.canvas_color[2]*0.45f + server->cfg.accent_color[2]*0.55f) * 245.0f);
	for (int i = 0; i < oc; i++) {
		int dy = out_y0 + 22 + i * 32;
		uint32_t dc = o_act[i] ? dev_act_col : 0xFF282522;
		uint32_t db = o_act[i] ? 0x44FFFFFF : 0x12FFFFFF;
		if (server->vol_hover_btn == 20 + i) {
			int r0 = ((dc >> 16) & 0xFF) + 18, g0 = ((dc >> 8) & 0xFF) + 18, b0 = (dc & 0xFF) + 18;
			dc = (0xF5u << 24) | ((uint32_t)(r0 > 255 ? 255 : r0) << 16) | ((uint32_t)(g0 > 255 ? 255 : g0) << 8) | (uint32_t)(b0 > 255 ? 255 : b0);
			db = o_act[i] ? 0x60FFFFFF : 0x30FFFFFF;
		}
		ui_fill_rounded_rect(px, w, h, 14, dy - 2, w - 28, 26, 6, dc);
		ui_stroke_rounded_rect(px, w, h, 14, dy - 2, w - 28, 26, 6, db);
	}

#ifndef HAVE_PANGO
	fb_draw_text(px, w, w, h, 16, 14, 2, 0xFFF2F0EC, "Volume Mixer");
	for (int r = 0; r < row_cnt; r++) {
		int ry = 42 + r * 46;
		int pct = (r == 0) ? out_vol : (r == 1 ? mic_vol : s_vol[r - 2]);
		bool muted = (r == 0) ? out_muted : (r == 1 ? mic_muted : s_mute[r - 2]);
		const char *lbl = (r == 0) ? "Output" : (r == 1 ? "Mic" : (s_name[r - 2][0] ? s_name[r - 2] : "App"));
		char short_lbl[18];
		snprintf(short_lbl, sizeof(short_lbl), "%.15s", lbl);
		fb_draw_text(px, w, w, h, 16, ry, 2, 0xFFE6E4E0, short_lbl);
		char ptxt[12];
		if (muted) snprintf(ptxt, sizeof(ptxt), "Mute");
		else snprintf(ptxt, sizeof(ptxt), "%d%%", pct);
		int pw = (int)strlen(ptxt) * 12;
		fb_draw_text(px, w, w, h, w - 50 - pw, ry, 2, muted ? 0xFFE66B80 : 0xFFB8B4AE, ptxt);
		fb_draw_text(px, w, w, h, w - 35, ry + 1, 2, 0xFFF2F0EC, "M");
	}
	if (sc == 0) {
		fb_draw_text(px, w, w, h, 16, 138, 2, 0xFF88847E, "No active app streams");
	}
	if (oc > 0) {
		fb_draw_text(px, w, w, h, 16, out_y0, 2, 0xFFB8B4AE, "Output Device");
		for (int i = 0; i < oc; i++) {
			int dy = out_y0 + 22 + i * 32;
			char dtxt[24];
			snprintf(dtxt, sizeof(dtxt), "%s %.19s", o_act[i] ? "*" : " ", o_label[i]);
			fb_draw_text(px, w, w, h, 20, dy + 4, 2, o_act[i] ? 0xFFF2F0EC : 0xFFC8C4BE, dtxt);
		}
	}
#else
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(16.5, false);
	pango_layout_set_font_description(layout, desc);
	cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
	pango_layout_set_text(layout, "Volume Mixer", -1); cairo_move_to(cr, 16, 12); pango_cairo_show_layout(cr, layout);
	for (int r = 0; r < row_cnt; r++) {
		int ry = 40 + r * 46;
		int pct = (r == 0) ? out_vol : (r == 1 ? mic_vol : s_vol[r - 2]);
		bool muted = (r == 0) ? out_muted : (r == 1 ? mic_muted : s_mute[r - 2]);
		const char *lbl = (r == 0) ? "Output" : (r == 1 ? "Mic" : s_name[r - 2]);
		pango_layout_set_width(layout, (w - 130) * PANGO_SCALE);
		pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
		cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);
		pango_layout_set_text(layout, lbl, -1); cairo_move_to(cr, 16, ry); pango_cairo_show_layout(cr, layout);
		char ptxt[12];
		if (muted) snprintf(ptxt, sizeof(ptxt), "Mute");
		else snprintf(ptxt, sizeof(ptxt), "%d%%", pct);
		pango_layout_set_width(layout, -1);
		pango_layout_set_text(layout, ptxt, -1);
		int tw = 0, th = 0;
		pango_layout_get_pixel_size(layout, &tw, &th);
		cairo_move_to(cr, w - 50 - tw, ry); pango_cairo_show_layout(cr, layout);
		pango_layout_set_text(layout, "M", -1); cairo_move_to(cr, w - 34, ry); pango_cairo_show_layout(cr, layout);
	}
	if (sc == 0) {
		cairo_set_source_rgba(cr, 0.55, 0.53, 0.50, 1.0);
		pango_layout_set_text(layout, "No active app streams", -1); cairo_move_to(cr, 16, 138); pango_cairo_show_layout(cr, layout);
	}
	if (oc > 0) {
		cairo_set_source_rgba(cr, 0.72, 0.70, 0.68, 1.0);
		pango_layout_set_text(layout, "Output Device", -1);
		cairo_move_to(cr, 16, out_y0);
		pango_cairo_show_layout(cr, layout);
		for (int i = 0; i < oc; i++) {
			int dy = out_y0 + 22 + i * 32;
			char dtxt[264];
			snprintf(dtxt, sizeof(dtxt), "%s %s", o_act[i] ? "*" : " ", o_label[i]);
			pango_layout_set_width(layout, (w - 40) * PANGO_SCALE);
			pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
			if (o_act[i]) cairo_set_source_rgba(cr, 0.95, 0.94, 0.93, 1.0);
			else cairo_set_source_rgba(cr, 0.78, 0.77, 0.75, 1.0);
			pango_layout_set_text(layout, dtxt, -1);
			cairo_move_to(cr, 20, dy + 2);
			pango_cairo_show_layout(cr, layout);
		}
		pango_layout_set_width(layout, -1);
	}
	cairo_surface_flush(surf);
	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw; buf->width = w; buf->height = h; buf->stride = stride;
	bool first_open = !server->vol_active || server->vol_closing;
	server->vol_closing = false;
	if (server->vol_tree && server->vol_buf && !first_open &&
	    server->vol_buf->dst_width == 0 && server->vol_buf->buffer &&
	    server->vol_buf->buffer->width == w && server->vol_buf->buffer->height == h) {
		wlr_scene_buffer_set_buffer(server->vol_buf, &buf->base);
		wlr_buffer_drop(&buf->base);
	} else {
		if (server->vol_tree) {
			wlr_scene_node_destroy(&server->vol_tree->node);
			server->vol_tree = NULL;
			server->vol_buf = NULL;
		}
		server->vol_tree = wlr_scene_tree_create(&server->scene->tree);
		server->vol_buf = wlr_scene_buffer_create(server->vol_tree, &buf->base);
		wlr_buffer_drop(&buf->base);
	}
	if (first_open) {
		server->vol_hover_btn = -1;
		server->vol_anim_y = by - 14.0;
		server->vol_target_y = by;
		server->vol_vel_y = 0.0;
		server->vol_animating = true;
		server->vol_alpha = 0.0;
		server->vol_vel_alpha = 0.0;
		server->vol_animating_alpha = true;
		wlr_scene_node_set_position(&server->vol_tree->node, bx, (int)server->vol_anim_y);
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->vol_tree->node, opacity_iter, &a0);
		start_anim_loop(server);
	} else {
		wlr_scene_node_set_position(&server->vol_tree->node, bx, (int)llround(server->vol_anim_y));
		float a = (float)server->vol_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->vol_animating_alpha) wlr_scene_node_for_each_buffer(&server->vol_tree->node, opacity_iter, &a);
	}
	wlr_scene_node_raise_to_top(&server->vol_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	server->vol_active = true;
}

static void toggle_volume_panel(struct wm_server *server) {
	if (server->vol_active) {
		hide_volume_panel(server);
	} else {
		hide_calendar_panel(server);
		hide_sys_panel(server);
		hide_control_center(server);
		hide_power_menu(server);
		server->vol_drag_row = -1;
		render_volume_panel_ui(server);
		poll_mixer_async(server);
	}
}

static void flush_mixer_volume_cmds(struct wm_server *server) {
	uint32_t mask = server->vol_pending_mask;
	server->vol_pending_mask = 0;
	server->vol_cmd_pending = false;
	if (!mask) return;
	server->vol_last_cmd_ms = monotonic_ms();
	char cmd[192];
	if (mask & 1u) {
		int pct = __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE);
		snprintf(cmd, sizeof(cmd), "wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ %d%% 2>/dev/null || pactl set-sink-volume @DEFAULT_SINK@ %d%% 2>/dev/null", pct, pct);
		spawn_command_async(server, cmd);
	}
	if (mask & 2u) {
		pthread_mutex_lock(&server->cc_mutex);
		int pct = server->vol_mic;
		pthread_mutex_unlock(&server->cc_mutex);
		snprintf(cmd, sizeof(cmd), "wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SOURCE@ %d%% 2>/dev/null || pactl set-source-volume @DEFAULT_SOURCE@ %d%% 2>/dev/null", pct, pct);
		spawn_command_async(server, cmd);
	}
	for (int si = 0; si < 4; si++) {
		if (!(mask & (1u << (si + 2)))) continue;
		int sid = -1, pct = 0;
		pthread_mutex_lock(&server->cc_mutex);
		if (si < server->vol_stream_count) {
			sid = server->vol_streams[si].id;
			pct = server->vol_streams[si].vol;
		}
		pthread_mutex_unlock(&server->cc_mutex);
		if (sid >= 0) {
			snprintf(cmd, sizeof(cmd), "pactl set-sink-input-volume %d %d%% 2>/dev/null", sid, pct);
			spawn_command_async(server, cmd);
		}
	}
}

static int vol_cmd_timer_cb(void *data) {
	struct wm_server *server = data;
	flush_mixer_volume_cmds(server);
	return 0;
}

static int vol_ui_timer_cb(void *data) {
	struct wm_server *server = data;
	if (!server->vol_ui_pending) return 0;
	server->vol_ui_pending = false;
	bool do_bar = server->vol_bar_pending;
	server->vol_bar_pending = false;
	server->vol_last_ui_ms = monotonic_ms();
	if (do_bar) {
		struct wm_output *out;
		wl_list_for_each(out, &server->outputs, link) {
			if (out->bar_enabled) update_output_bar(server, out);
		}
	}
	if (server->vol_active) render_volume_panel_ui(server);
	return 0;
}

static void apply_mixer_row_volume(struct wm_server *server, int row, int pct) {
	if (pct < 0) pct = 0;
	if (pct > 100) pct = 100;
	if (row < 0 || row >= 6) return;
	if (row == 0) {
		int cur = __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE);
		if (pct == cur) return;
		__atomic_store_n(&server->bar_vol, pct, __ATOMIC_RELEASE);
	} else if (row == 1) {
		pthread_mutex_lock(&server->cc_mutex);
		if (pct == server->vol_mic) {
			pthread_mutex_unlock(&server->cc_mutex);
			return;
		}
		server->vol_mic = pct;
		pthread_mutex_unlock(&server->cc_mutex);
	} else {
		int si = row - 2;
		pthread_mutex_lock(&server->cc_mutex);
		if (si >= server->vol_stream_count || pct == server->vol_streams[si].vol) {
			pthread_mutex_unlock(&server->cc_mutex);
			return;
		}
		server->vol_streams[si].vol = pct;
		pthread_mutex_unlock(&server->cc_mutex);
	}
	int64_t now = monotonic_ms();
	server->vol_pending_mask |= (1u << row);
	if (now - server->vol_last_cmd_ms >= 40) {
		flush_mixer_volume_cmds(server);
	} else if (!server->vol_cmd_pending && server->vol_cmd_timer) {
		server->vol_cmd_pending = true;
		wl_event_source_timer_update(server->vol_cmd_timer, 40);
	}
	if (now - server->vol_last_ui_ms >= 16) {
		server->vol_ui_pending = false;
		server->vol_bar_pending = false;
		server->vol_last_ui_ms = now;
		if (row == 0) {
			struct wm_output *out;
			wl_list_for_each(out, &server->outputs, link) {
				if (out->bar_enabled) update_output_bar(server, out);
			}
		}
		if (server->vol_active) render_volume_panel_ui(server);
	} else {
		if (row == 0) server->vol_bar_pending = true;
		if (!server->vol_ui_pending && server->vol_ui_timer) {
			server->vol_ui_pending = true;
			wl_event_source_timer_update(server->vol_ui_timer, 16);
		}
	}
}

static void select_mixer_output_device(struct wm_server *server, int idx) {
	char sink[96] = "", port[64] = "";
	pthread_mutex_lock(&server->cc_mutex);
	if (idx < 0 || idx >= server->vol_out_count) {
		pthread_mutex_unlock(&server->cc_mutex);
		return;
	}
	int cur_vol = __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE);
	bool cur_mute = server->vol_sink_muted;
	for (int i = 0; i < server->vol_out_count; i++) {
		if (server->vol_outs[i].active && i != idx) {
			server->vol_outs[i].vol = cur_vol;
			server->vol_outs[i].muted = cur_mute;
		}
		server->vol_outs[i].active = (i == idx);
	}
	int new_vol = server->vol_outs[idx].vol;
	bool new_mute = server->vol_outs[idx].muted;
	memcpy(sink, server->vol_outs[idx].sink, 96);
	sink[95] = '\0';
	memcpy(port, server->vol_outs[idx].port, 64);
	port[63] = '\0';
	if (new_vol >= 0) {
		server->vol_sink_muted = new_mute;
		__atomic_store_n(&server->bar_vol, new_vol, __ATOMIC_RELEASE);
		server->vol_last_cmd_ms = monotonic_ms();
	}
	pthread_mutex_unlock(&server->cc_mutex);
	char cmd[512];
	if (port[0]) {
		snprintf(cmd, sizeof(cmd),
			"pactl set-default-sink '%s' 2>/dev/null; "
			"pactl set-sink-port '%s' '%s' 2>/dev/null; "
			"for s in $(pactl list short sink-inputs 2>/dev/null | cut -f1); do pactl move-sink-input $s '%s' 2>/dev/null; done",
			sink, sink, port, sink);
	} else {
		snprintf(cmd, sizeof(cmd),
			"pactl set-default-sink '%s' 2>/dev/null; "
			"for s in $(pactl list short sink-inputs 2>/dev/null | cut -f1); do pactl move-sink-input $s '%s' 2>/dev/null; done",
			sink, sink);
	}
	spawn_command_async(server, cmd);
	tray_redraw_bars(server);
	render_volume_panel_ui(server);
	poll_mixer_async(server);
}

static void toggle_mixer_row_mute(struct wm_server *server, int row) {
	char cmd[192];
	if (row == 0) {
		pthread_mutex_lock(&server->cc_mutex);
		server->vol_sink_muted = !server->vol_sink_muted;
		pthread_mutex_unlock(&server->cc_mutex);
		snprintf(cmd, sizeof(cmd), "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle 2>/dev/null || pactl set-sink-mute @DEFAULT_SINK@ toggle 2>/dev/null");
		spawn_command_async(server, cmd);
	} else if (row == 1) {
		pthread_mutex_lock(&server->cc_mutex);
		server->vol_mic_muted = !server->vol_mic_muted;
		pthread_mutex_unlock(&server->cc_mutex);
		snprintf(cmd, sizeof(cmd), "wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle 2>/dev/null || pactl set-source-mute @DEFAULT_SOURCE@ toggle 2>/dev/null");
		spawn_command_async(server, cmd);
	} else {
		int si = row - 2;
		int sid = -1;
		pthread_mutex_lock(&server->cc_mutex);
		if (si >= 0 && si < server->vol_stream_count) {
			server->vol_streams[si].muted = !server->vol_streams[si].muted;
			sid = server->vol_streams[si].id;
		}
		pthread_mutex_unlock(&server->cc_mutex);
		if (sid >= 0) {
			snprintf(cmd, sizeof(cmd), "pactl set-sink-input-mute %d toggle 2>/dev/null", sid);
			spawn_command_async(server, cmd);
		}
	}
	render_volume_panel_ui(server);
}

static void hide_calendar_panel(struct wm_server *server) {
	if (!server->cal_active && !server->cal_closing) return;
	server->cal_active = false;
	server->cal_output = NULL;
	server->cal_hover_btn = -1;
	if (server->cal_tree && !server->cal_closing) {
		server->cal_closing = true;
		server->cal_target_y = server->cal_y - 14.0;
		server->cal_vel_y = 0.0;
		server->cal_animating = true;
		server->cal_vel_alpha = 0.0;
		server->cal_animating_alpha = true;
		start_anim_loop(server);
	}
}

static int cal_days_in_month(int year, int month) {
	static const int dm[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
	if (month == 2) {
		bool leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
		return leap ? 29 : 28;
	}
	if (month < 1 || month > 12) return 30;
	return dm[month - 1];
}

static void render_calendar_panel_ui(struct wm_server *server) {
	if (server->cal_tree) {
		wlr_scene_node_destroy(&server->cal_tree->node);
		server->cal_tree = NULL;
	}
	struct wm_output *out = wm_pin_output(server, &server->cal_output, server->cal_active);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	time_t now = time(NULL);
	struct tm tm_now;
	localtime_r(&now, &tm_now);
	int today_y = tm_now.tm_year + 1900;
	int today_m = tm_now.tm_mon + 1;
	int today_d = tm_now.tm_mday;
	if (server->cal_year <= 0 || server->cal_month < 1 || server->cal_month > 12) {
		server->cal_year = today_y;
		server->cal_month = today_m;
	}
	int y = server->cal_year;
	int m = server->cal_month;

	struct tm first_tm = {0};
	first_tm.tm_year = y - 1900;
	first_tm.tm_mon = m - 1;
	first_tm.tm_mday = 1;
	mktime(&first_tm);
	int start_wd = (first_tm.tm_wday + 6) % 7;
	int ndays = cal_days_in_month(y, m);

	int w = 326, h = 294;
	int bx = ob.x + (ob.width - w) / 2;
	int by = ob.y + (out->bar_enabled ? BAR_H + 8 : 12);
	server->cal_x = bx; server->cal_y = by; server->cal_w = w; server->cal_h = h;

	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return;
	uint32_t *px = (uint32_t *)raw;

	bool first_open = !server->cal_active || server->cal_closing;
	if (first_open) server->cal_hover_btn = -1;
	draw_rounded_panel_bg(px, w, h, server->cfg.canvas_color, server->cfg.accent_color, server->cfg.corner_radius);
	uint32_t card_bg = 0xFF282522;
	uint32_t btn_bg = 0xFF282522;
	uint32_t acc_col = ((uint32_t)0xF0u << 24) |
		((uint32_t)llround((server->cfg.canvas_color[0]*0.35f + server->cfg.accent_color[0]*0.65f) * 240.0f) << 16) |
		((uint32_t)llround((server->cfg.canvas_color[1]*0.35f + server->cfg.accent_color[1]*0.65f) * 240.0f) << 8) |
		(uint32_t)llround((server->cfg.canvas_color[2]*0.35f + server->cfg.accent_color[2]*0.65f) * 240.0f);

	ui_fill_rounded_rect(px, w, h, 14, 13, 34, 28, 7, (server->cal_hover_btn == 0) ? 0xFF3A3632 : btn_bg);
	ui_stroke_rounded_rect(px, w, h, 14, 13, 34, 28, 7, (server->cal_hover_btn == 0) ? 0x38FFFFFF : 0x18FFFFFF);
	ui_fill_rounded_rect(px, w, h, w - 48, 13, 34, 28, 7, (server->cal_hover_btn == 1) ? 0xFF3A3632 : btn_bg);
	ui_stroke_rounded_rect(px, w, h, w - 48, 13, 34, 28, 7, (server->cal_hover_btn == 1) ? 0x38FFFFFF : 0x18FFFFFF);
	ui_blend_hline(px, w, h, 14, 51, w - 28, 0x18FFFFFF);

	int cell_w = 40;
	int cell_h = 28;
	int grid_x0 = (w - 7 * cell_w) / 2;
	int grid_y0 = 86;
	int card_x = 14, card_y = 60, card_w = w - 28, card_h = 198;
	ui_fill_rounded_rect(px, w, h, card_x, card_y, card_w, card_h, 8, card_bg);
	ui_stroke_rounded_rect(px, w, h, card_x, card_y, card_w, card_h, 8, 0x14FFFFFF);
	ui_blend_hline(px, w, h, card_x + 10, 82, card_w - 20, 0x12FFFFFF);

	for (int d = 1; d <= ndays; d++) {
		int slot = start_wd + (d - 1);
		int col = slot % 7;
		int row = slot / 7;
		if (y == today_y && m == today_m && d == today_d) {
			int cx = grid_x0 + col * cell_w + 3;
			int cy = grid_y0 + row * cell_h + 2;
			ui_fill_rounded_rect(px, w, h, cx, cy, cell_w - 6, cell_h - 4, 6, acc_col);
			ui_stroke_rounded_rect(px, w, h, cx, cy, cell_w - 6, cell_h - 4, 6, 0x55FFFFFF);
		}
	}

	static const char *mnames[12] = {
		"January","February","March","April","May","June",
		"July","August","September","October","November","December"
	};
	char hdr[40];
	snprintf(hdr, sizeof(hdr), "%s %d", mnames[m - 1], y);
	char foot[40];
	strftime(foot, sizeof(foot), "%a, %d %b %Y", &tm_now);

#ifndef HAVE_PANGO
	fb_draw_text(px, w, w, h, 25, 20, 2, 0xFFE6E4E0, "<");
	fb_draw_text(px, w, w, h, w - 37, 20, 2, 0xFFE6E4E0, ">");
	int hw = (int)strlen(hdr) * 12;
	fb_draw_text(px, w, w, h, (w - hw) / 2, 20, 2, 0xFFF2F0EC, hdr);
	static const char *wdays[7] = {"Mo","Tu","We","Th","Fr","Sa","Su"};
	for (int c = 0; c < 7; c++) {
		fb_draw_text(px, w, w, h, grid_x0 + c * cell_w + 8, 65, 2, 0xFF9C9892, wdays[c]);
	}
	for (int d = 1; d <= ndays; d++) {
		int slot = start_wd + (d - 1);
		int col = slot % 7;
		int row = slot / 7;
		char dstr[4];
		snprintf(dstr, sizeof(dstr), "%2d", d);
		bool is_today = (y == today_y && m == today_m && d == today_d);
		uint32_t dcol = is_today ? 0xFFFFFFFF : ((col >= 5) ? 0xFFB8B4AE : 0xFFE6E4E0);
		fb_draw_text(px, w, w, h, grid_x0 + col * cell_w + 8, grid_y0 + row * cell_h + 7, 2, dcol, dstr);
	}
	int fw = (int)strlen(foot) * 12;
	fb_draw_text(px, w, w, h, (w - fw) / 2, h - 25, 2, 0xFF9C9892, foot);
#else
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc_b = wm_pango_font_px(16.0, true);
	PangoFontDescription *desc = wm_pango_font_px(15.0, false);
	pango_layout_set_font_description(layout, desc_b);
	cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
	int bw = 0, bh = 0;
	pango_layout_set_text(layout, "<", -1);
	pango_layout_get_pixel_size(layout, &bw, &bh);
	cairo_move_to(cr, 14 + (34 - bw) / 2.0, 13 + (28 - bh) / 2.0); pango_cairo_show_layout(cr, layout);
	pango_layout_set_text(layout, ">", -1);
	pango_layout_get_pixel_size(layout, &bw, &bh);
	cairo_move_to(cr, w - 48 + (34 - bw) / 2.0, 13 + (28 - bh) / 2.0); pango_cairo_show_layout(cr, layout);
	int hw = 0, hh = 0;
	pango_layout_set_text(layout, hdr, -1);
	pango_layout_get_pixel_size(layout, &hw, &hh);
	cairo_move_to(cr, (w - hw) / 2.0, 13 + (28 - hh) / 2.0); pango_cairo_show_layout(cr, layout);
	pango_layout_set_font_description(layout, desc);
	static const char *wdays[7] = {"Mo","Tu","We","Th","Fr","Sa","Su"};
	cairo_set_source_rgba(cr, 0.65, 0.63, 0.60, 1.0);
	for (int c = 0; c < 7; c++) {
		pango_layout_set_text(layout, wdays[c], -1);
		int ww = 0, wh = 0;
		pango_layout_get_pixel_size(layout, &ww, &wh);
		cairo_move_to(cr, grid_x0 + c * cell_w + (cell_w - ww) / 2.0, 62);
		pango_cairo_show_layout(cr, layout);
	}
	for (int d = 1; d <= ndays; d++) {
		int slot = start_wd + (d - 1);
		int col = slot % 7;
		int row = slot / 7;
		char dstr[4];
		snprintf(dstr, sizeof(dstr), "%d", d);
		bool is_today = (y == today_y && m == today_m && d == today_d);
		pango_layout_set_font_description(layout, is_today ? desc_b : desc);
		if (is_today) cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 1.0);
		else if (col >= 5) cairo_set_source_rgba(cr, 0.72, 0.70, 0.68, 1.0);
		else cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);
		pango_layout_set_text(layout, dstr, -1);
		int dw = 0, dh = 0;
		pango_layout_get_pixel_size(layout, &dw, &dh);
		cairo_move_to(cr, grid_x0 + col * cell_w + (cell_w - dw) / 2.0, grid_y0 + row * cell_h + (cell_h - dh) / 2.0);
		pango_cairo_show_layout(cr, layout);
	}
	pango_layout_set_font_description(layout, desc);
	int fw = 0, fh = 0;
	cairo_set_source_rgba(cr, 0.68, 0.66, 0.63, 1.0);
	pango_layout_set_text(layout, foot, -1);
	pango_layout_get_pixel_size(layout, &fw, &fh);
	cairo_move_to(cr, (w - fw) / 2.0, h - 29); pango_cairo_show_layout(cr, layout);
	pango_font_description_free(desc);
	pango_font_description_free(desc_b);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw; buf->width = w; buf->height = h; buf->stride = stride;
	server->cal_closing = false;
	server->cal_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_buffer_create(server->cal_tree, &buf->base);
	wlr_buffer_drop(&buf->base);
	if (first_open) {
		server->cal_anim_y = by - 14.0;
		server->cal_target_y = by;
		server->cal_vel_y = 0.0;
		server->cal_animating = true;
		server->cal_alpha = 0.0;
		server->cal_vel_alpha = 0.0;
		server->cal_animating_alpha = true;
		wlr_scene_node_set_position(&server->cal_tree->node, bx, (int)server->cal_anim_y);
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->cal_tree->node, opacity_iter, &a0);
		start_anim_loop(server);
	} else {
		wlr_scene_node_set_position(&server->cal_tree->node, bx, (int)llround(server->cal_anim_y));
		float a = (float)server->cal_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->cal_animating_alpha) wlr_scene_node_for_each_buffer(&server->cal_tree->node, opacity_iter, &a);
	}
	wlr_scene_node_raise_to_top(&server->cal_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	server->cal_active = true;
}

static void toggle_calendar_panel(struct wm_server *server) {
	if (server->cal_active) {
		hide_calendar_panel(server);
	} else {
		hide_volume_panel(server);
		hide_sys_panel(server);
		hide_control_center(server);
		hide_power_menu(server);
		time_t now = time(NULL);
		struct tm tm_now;
		localtime_r(&now, &tm_now);
		server->cal_year = tm_now.tm_year + 1900;
		server->cal_month = tm_now.tm_mon + 1;
		render_calendar_panel_ui(server);
	}
}

static void poll_sys_async(struct wm_server *server) {
	struct wm_task *t = calloc(1, sizeof(*t));
	if (!t) return;
	t->type = TASK_POLL_SYS;
	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = t;
	else server->task_head = t;
	server->task_tail = t;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

static void hide_sys_panel(struct wm_server *server) {
	if (!server->sys_active && !server->sys_closing) return;
	server->sys_active = false;
	server->sys_output = NULL;
	if (server->sys_tree && !server->sys_closing) {
		server->sys_closing = true;
		server->sys_target_y = server->sys_y - 14.0;
		server->sys_vel_y = 0.0;
		server->sys_animating = true;
		server->sys_vel_alpha = 0.0;
		server->sys_animating_alpha = true;
		start_anim_loop(server);
	}
}

static void render_sys_panel_ui(struct wm_server *server) {
	if (server->sys_tree) {
		wlr_scene_node_destroy(&server->sys_tree->node);
		server->sys_tree = NULL;
	}
	struct wm_output *out = wm_pin_output(server, &server->sys_output, server->sys_active);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	pthread_mutex_lock(&server->cc_mutex);
	int cpu_pct = server->sys_cpu_pct;
	double ram_u = server->sys_ram_used, ram_t = server->sys_ram_total;
	double sw_u = server->sys_swap_used, sw_t = server->sys_swap_total;
	int gpu_pct = server->sys_gpu_pct;
	bool gpu_avail = server->sys_gpu_avail;
	long up_s = server->sys_uptime_s;
	pthread_mutex_unlock(&server->cc_mutex);

	int n_bars = 3 + (sw_t > 0.05 ? 1 : 0);
	int w = 330;
	int h = 44 + n_bars * 42 + 8;
	int bx = ob.x + 12;
	int by = ob.y + (out->bar_enabled ? BAR_H + 6 : 10);
	server->sys_x = bx; server->sys_y = by; server->sys_w = w; server->sys_h = h;

	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return;
	uint32_t *px = (uint32_t *)raw;

	draw_rounded_panel_bg(px, w, h, server->cfg.canvas_color, server->cfg.accent_color, server->cfg.corner_radius);
	uint32_t acc_col = ((uint32_t)0xFFu << 24) |
		((uint32_t)llround(server->cfg.accent_color[0] * 255.0f) << 16) |
		((uint32_t)llround(server->cfg.accent_color[1] * 255.0f) << 8) |
		(uint32_t)llround(server->cfg.accent_color[2] * 255.0f);
	uint32_t track_col = 0xFF282522;

	struct { char lbl[16]; char val[24]; int pct; } bars[5];
	int bi = 0;
	snprintf(bars[bi].lbl, 16, "CPU");
	snprintf(bars[bi].val, 24, "%d%%", cpu_pct);
	bars[bi].pct = cpu_pct;
	bi++;

	int ram_pct = (ram_t > 0.01) ? (int)llround(ram_u * 100.0 / ram_t) : 0;
	snprintf(bars[bi].lbl, 16, "RAM");
	snprintf(bars[bi].val, 24, "%.1f/%.1fG", ram_u, ram_t);
	bars[bi].pct = ram_pct;
	bi++;

	if (sw_t > 0.05) {
		int sw_pct = (int)llround(sw_u * 100.0 / sw_t);
		snprintf(bars[bi].lbl, 16, "Swap");
		snprintf(bars[bi].val, 24, "%.1f/%.1fG", sw_u, sw_t);
		bars[bi].pct = sw_pct;
		bi++;
	}

	snprintf(bars[bi].lbl, 16, "GPU");
	if (gpu_avail) {
		snprintf(bars[bi].val, 24, "%d%%", gpu_pct);
		bars[bi].pct = gpu_pct;
	} else {
		snprintf(bars[bi].val, 24, "N/A");
		bars[bi].pct = 0;
	}
	bi++;

	for (int i = 0; i < bi; i++) {
		int ry = 44 + i * 42;
		int sy = ry + 22;
		int sw = w - 32;
		int pct = bars[i].pct;
		if (pct < 0) pct = 0;
		if (pct > 100) pct = 100;
		ui_fill_rounded_rect(px, w, h, 16, sy, sw, 8, 4, track_col);
		int fw = (sw * pct) / 100;
		if (fw > 0) ui_fill_rounded_rect(px, w, h, 16, sy, fw, 8, 4, acc_col);
	}

	long uh = up_s / 3600;
	long um = (up_s % 3600) / 60;
	char up_txt[32];
	snprintf(up_txt, sizeof(up_txt), "Up %ldh %ldm", uh, um);

#ifndef HAVE_PANGO
	fb_draw_text(px, w, w, h, 16, 14, 2, 0xFFF2F0EC, "System");
	int uw = (int)strlen(up_txt) * 12;
	fb_draw_text(px, w, w, h, w - 16 - uw, 14, 2, 0xFF9C9892, up_txt);
	for (int i = 0; i < bi; i++) {
		int ry = 44 + i * 42;
		fb_draw_text(px, w, w, h, 16, ry, 2, 0xFFE6E4E0, bars[i].lbl);
		int vw = (int)strlen(bars[i].val) * 12;
		fb_draw_text(px, w, w, h, w - 16 - vw, ry, 2, 0xFFB8B4AE, bars[i].val);
	}
#else
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(16.5, false);
	pango_layout_set_font_description(layout, desc);
	cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
	pango_layout_set_text(layout, "System", -1); cairo_move_to(cr, 16, 12); pango_cairo_show_layout(cr, layout);
	cairo_set_source_rgba(cr, 0.65, 0.63, 0.60, 1.0);
	pango_layout_set_text(layout, up_txt, -1);
	int uw = 0, uh2 = 0; pango_layout_get_pixel_size(layout, &uw, &uh2);
	cairo_move_to(cr, w - 16 - uw, 12); pango_cairo_show_layout(cr, layout);
	for (int i = 0; i < bi; i++) {
		int ry = 42 + i * 42;
		cairo_set_source_rgba(cr, 0.90, 0.89, 0.88, 1.0);
		pango_layout_set_text(layout, bars[i].lbl, -1); cairo_move_to(cr, 16, ry); pango_cairo_show_layout(cr, layout);
		cairo_set_source_rgba(cr, 0.72, 0.70, 0.68, 1.0);
		pango_layout_set_text(layout, bars[i].val, -1);
		int vw = 0, vh = 0; pango_layout_get_pixel_size(layout, &vw, &vh);
		cairo_move_to(cr, w - 16 - vw, ry); pango_cairo_show_layout(cr, layout);
	}
	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw; buf->width = w; buf->height = h; buf->stride = stride;
	bool first_open = !server->sys_active || server->sys_closing;
	server->sys_closing = false;
	server->sys_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_buffer_create(server->sys_tree, &buf->base);
	wlr_buffer_drop(&buf->base);
	if (first_open) {
		server->sys_anim_y = by - 14.0;
		server->sys_target_y = by;
		server->sys_vel_y = 0.0;
		server->sys_animating = true;
		server->sys_alpha = 0.0;
		server->sys_vel_alpha = 0.0;
		server->sys_animating_alpha = true;
		wlr_scene_node_set_position(&server->sys_tree->node, bx, (int)server->sys_anim_y);
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->sys_tree->node, opacity_iter, &a0);
		start_anim_loop(server);
	} else {
		wlr_scene_node_set_position(&server->sys_tree->node, bx, (int)llround(server->sys_anim_y));
		float a = (float)server->sys_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->sys_animating_alpha) wlr_scene_node_for_each_buffer(&server->sys_tree->node, opacity_iter, &a);
	}
	wlr_scene_node_raise_to_top(&server->sys_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	server->sys_active = true;
}

static void toggle_sys_panel(struct wm_server *server) {
	if (server->sys_active) {
		hide_sys_panel(server);
	} else {
		hide_volume_panel(server);
		hide_calendar_panel(server);
		hide_control_center(server);
		hide_power_menu(server);
		render_sys_panel_ui(server);
		poll_sys_async(server);
	}
}

static void hide_minimized_menu(struct wm_server *server) {
	if (!server->min_active && !server->min_closing) return;
	server->min_active = false;
	server->min_output = NULL;
	if (server->min_tree && !server->min_closing) {
		server->min_closing = true;
		server->min_target_y = server->min_y - 14.0;
		server->min_vel_y = 0.0;
		server->min_animating = true;
		server->min_vel_alpha = 0.0;
		server->min_animating_alpha = true;
		start_anim_loop(server);
	}
}

static int collect_minimized_toplevels(struct wm_server *server, struct wm_toplevel **out_list, int max_n) {
	int cnt = 0;
	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->minimized && !t->closing && cnt < max_n) out_list[cnt++] = t;
	}
	return cnt;
}

static void render_minimized_menu_ui(struct wm_server *server) {
	if (server->min_tree) {
		wlr_scene_node_destroy(&server->min_tree->node);
		server->min_tree = NULL;
	}
	struct wm_output *out = wm_pin_output(server, &server->min_output, server->min_active);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	struct wm_toplevel *items[16];
	int cnt = collect_minimized_toplevels(server, items, 16);
	int show_cnt = cnt > 8 ? 8 : cnt;
	if (server->min_sel >= show_cnt) server->min_sel = show_cnt > 0 ? show_cnt - 1 : 0;
	if (server->min_sel < 0) server->min_sel = 0;

	int w = 380;
	int row_h = 34;
	int h = 48 + (show_cnt > 0 ? show_cnt * row_h : 34) + 10;
	int bx = ob.x + (ob.width - w) / 2;
	int by = ob.y + (ob.height - h) / 2;
	server->min_x = bx; server->min_y = by; server->min_w = w; server->min_h = h;

	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return;
	uint32_t *px = (uint32_t *)raw;

	draw_rounded_panel_bg(px, w, h, server->cfg.canvas_color, server->cfg.accent_color, server->cfg.corner_radius);
	uint32_t hl_col = ((uint32_t)0xF5u << 24) |
		((uint32_t)llround((server->cfg.canvas_color[0]*0.45f + server->cfg.accent_color[0]*0.55f) * 245.0f) << 16) |
		((uint32_t)llround((server->cfg.canvas_color[1]*0.45f + server->cfg.accent_color[1]*0.55f) * 245.0f) << 8) |
		(uint32_t)llround((server->cfg.canvas_color[2]*0.45f + server->cfg.accent_color[2]*0.55f) * 245.0f);

	for (int i = 0; i < show_cnt; i++) {
		int ry = 42 + i * row_h;
		if (i == server->min_sel) {
			ui_fill_rounded_rect(px, w, h, 12, ry, w - 24, row_h - 4, 6, hl_col);
			ui_stroke_rounded_rect(px, w, h, 12, ry, w - 24, row_h - 4, 6, 0x44FFFFFF);
		}
		struct wm_toplevel *t = items[i];
		if (!t->icon_buf && !t->icon_searched && t->xdg_toplevel && t->xdg_toplevel->app_id) {
			t->icon_buf = load_app_icon_buffer(t->xdg_toplevel->app_id);
			t->icon_searched = true;
		}
		int ix0 = 20, iy0 = ry + (row_h - 4 - 18) / 2;
		if (t->icon_buf && t->icon_buf->impl == &pixel_buffer_impl) {
			struct wm_pixel_buffer *pb = wl_container_of(t->icon_buf, pb, base);
			const uint8_t *src_px = pb->data;
			for (int dy = 0; dy < 18; dy++) {
				int sy = (dy * pb->height) / 18;
				for (int dx = 0; dx < 18; dx++) {
					int sx = (dx * pb->width) / 18;
					const uint8_t *sp = src_px + (size_t)sy * pb->stride + (size_t)sx * 4;
					uint8_t sa = sp[3];
					if (sa == 0) continue;
					int px_x = ix0 + dx, px_y = iy0 + dy;
					uint32_t dst = px[px_y * w + px_x];
					uint8_t da = (dst >> 24) & 0xFF, dr = (dst >> 16) & 0xFF, dg = (dst >> 8) & 0xFF, db = dst & 0xFF;
					uint8_t inv = (uint8_t)(255 - sa);
					px[px_y * w + px_x] = ((uint32_t)((uint8_t)(sa + wm_div255((uint32_t)da * inv))) << 24) |
						((uint32_t)((uint8_t)(sp[2] + wm_div255((uint32_t)dr * inv))) << 16) |
						((uint32_t)((uint8_t)(sp[1] + wm_div255((uint32_t)dg * inv))) << 8) |
						(uint8_t)(sp[0] + wm_div255((uint32_t)db * inv));
				}
			}
		} else {
			draw_placeholder_app_icon(px, w, h, ix0, iy0, 18);
		}
	}

#ifndef HAVE_PANGO
	char hdr[32];
	snprintf(hdr, sizeof(hdr), "Tray Windows (%d)", cnt);
	fb_draw_text(px, w, w, h, 16, 14, 2, 0xFFF2F0EC, hdr);
	if (show_cnt == 0) {
		fb_draw_text(px, w, w, h, 16, 48, 2, 0xFF88847E, "No minimized windows");
	} else {
		for (int i = 0; i < show_cnt; i++) {
			int ry = 42 + i * row_h;
			struct wm_toplevel *t = items[i];
			const char *ttl = (t->xdg_toplevel && t->xdg_toplevel->title && t->xdg_toplevel->title[0]) ? t->xdg_toplevel->title :
				((t->xdg_toplevel && t->xdg_toplevel->app_id && t->xdg_toplevel->app_id[0]) ? t->xdg_toplevel->app_id : "Window");
			char line[48];
			snprintf(line, sizeof(line), "%.22s [W%d]", ttl, t->workspace + 1);
			fb_draw_text(px, w, w, h, 46, ry + 8, 2, (i == server->min_sel) ? 0xFFF2F0EC : 0xFFD0CCC6, line);
		}
	}
#else
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = wm_pango_font_px(16.5, false);
	pango_layout_set_font_description(layout, desc);
	char hdr[32];
	snprintf(hdr, sizeof(hdr), "Tray Windows (%d)", cnt);
	cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
	pango_layout_set_text(layout, hdr, -1); cairo_move_to(cr, 16, 12); pango_cairo_show_layout(cr, layout);
	if (show_cnt == 0) {
		cairo_set_source_rgba(cr, 0.55, 0.53, 0.50, 1.0);
		pango_layout_set_text(layout, "No minimized windows", -1); cairo_move_to(cr, 16, 48); pango_cairo_show_layout(cr, layout);
	} else {
		pango_layout_set_width(layout, (w - 64) * PANGO_SCALE);
		pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
		for (int i = 0; i < show_cnt; i++) {
			int ry = 42 + i * row_h;
			struct wm_toplevel *t = items[i];
			const char *ttl = (t->xdg_toplevel && t->xdg_toplevel->title && t->xdg_toplevel->title[0]) ? t->xdg_toplevel->title :
				((t->xdg_toplevel && t->xdg_toplevel->app_id && t->xdg_toplevel->app_id[0]) ? t->xdg_toplevel->app_id : "Window");
			char line[64];
			snprintf(line, sizeof(line), "%.48s [W%d]", ttl, t->workspace + 1);
			cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
			pango_layout_set_text(layout, line, -1); cairo_move_to(cr, 46, ry + 6); pango_cairo_show_layout(cr, layout);
		}
	}
	pango_font_description_free(desc);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw; buf->width = w; buf->height = h; buf->stride = stride;
	bool first_open = !server->min_active || server->min_closing;
	server->min_closing = false;
	server->min_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_buffer_create(server->min_tree, &buf->base);
	wlr_buffer_drop(&buf->base);
	if (first_open) {
		server->min_anim_y = by - 14.0;
		server->min_target_y = by;
		server->min_vel_y = 0.0;
		server->min_animating = true;
		server->min_alpha = 0.0;
		server->min_vel_alpha = 0.0;
		server->min_animating_alpha = true;
		wlr_scene_node_set_position(&server->min_tree->node, bx, (int)server->min_anim_y);
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->min_tree->node, opacity_iter, &a0);
		start_anim_loop(server);
	} else {
		wlr_scene_node_set_position(&server->min_tree->node, bx, (int)llround(server->min_anim_y));
		float a = (float)server->min_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->min_animating_alpha) wlr_scene_node_for_each_buffer(&server->min_tree->node, opacity_iter, &a);
	}
	wlr_scene_node_raise_to_top(&server->min_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	server->min_active = true;
}

static void toggle_minimized_menu(struct wm_server *server) {
	if (server->min_active) {
		hide_minimized_menu(server);
	} else {
		hide_sys_panel(server);
		hide_volume_panel(server);
		hide_calendar_panel(server);
		hide_control_center(server);
		hide_power_menu(server);
		server->min_sel = 0;
		render_minimized_menu_ui(server);
	}
}

static void render_polkit_modal(struct wm_server *server) {
	if (server->pk_tree) {
		wlr_scene_node_destroy(&server->pk_tree->node);
		server->pk_tree = NULL;
	}
	struct wm_output *out = wm_pin_output(server, &server->pk_output, server->pk_active);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;

	int w = 460, h = 224;
	int bx = ob.x + (ob.width - w) / 2;
	int by = ob.y + (ob.height - h) / 2;
	server->pk_x = bx; server->pk_y = by; server->pk_w = w; server->pk_h = h;

	size_t stride = (size_t)w * 4;
	uint8_t *raw = calloc((size_t)h, stride);
	if (!raw) return;
	uint32_t *px = (uint32_t *)raw;

	int r = server->cfg.corner_radius > 0 ? server->cfg.corner_radius : 8;
	if (r > 12) r = 12;
	float bg[4] = {server->cfg.canvas_color[0], server->cfg.canvas_color[1], server->cfg.canvas_color[2], 0.97f};
	float bdr[4] = {server->cfg.accent_color[0], server->cfg.accent_color[1], server->cfg.accent_color[2], 0.86f};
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
				double inner_cov = dist - (double)(r - 1) + 0.5;
				if (inner_cov < 0.0) inner_cov = 0.0;
				if (inner_cov > 1.0) inner_cov = 1.0;
				bdr_cov = outer_cov < inner_cov ? outer_cov : inner_cov;
			} else if (x == 0 || x == w - 1 || y == 0 || y == h - 1) bdr_cov = 1.0;
			if (outer_cov > 0.001) {
				double bg_cov = outer_cov - bdr_cov;
				if (bg_cov < 0.0) bg_cov = 0.0;
				uint8_t A = (uint8_t)llround(fmin(1.0, bg[3]*bg_cov + bdr[3]*bdr_cov) * 255.0);
				uint8_t R = (uint8_t)llround(fmin(1.0, bg[0]*bg[3]*bg_cov + bdr[0]*bdr[3]*bdr_cov) * 255.0);
				uint8_t G = (uint8_t)llround(fmin(1.0, bg[1]*bg[3]*bg_cov + bdr[1]*bdr[3]*bdr_cov) * 255.0);
				uint8_t B = (uint8_t)llround(fmin(1.0, bg[2]*bg[3]*bg_cov + bdr[2]*bdr[3]*bdr_cov) * 255.0);
				px[y * w + x] = ((uint32_t)A << 24) | ((uint32_t)R << 16) | ((uint32_t)G << 8) | B;
			}
		}
	}

	ui_fill_rounded_rect(px, w, h, 18, 114, w - 36, 36, 7, 0xFF242220);
	ui_stroke_rounded_rect(px, w, h, 18, 114, w - 36, 36, 7, 0x33FFFFFF);
	uint32_t btn_cancel = 0xFF2E2A27;
	uint32_t btn_ok = ((uint32_t)0xF5u << 24) |
		((uint32_t)llround((bg[0]*0.45f + server->cfg.accent_color[0]*0.55f) * 245.0f) << 16) |
		((uint32_t)llround((bg[1]*0.45f + server->cfg.accent_color[1]*0.55f) * 245.0f) << 8) |
		(uint32_t)llround((bg[2]*0.45f + server->cfg.accent_color[2]*0.55f) * 245.0f);
	ui_fill_rounded_rect(px, w, h, 18, 174, 110, 32, 7, btn_cancel);
	ui_stroke_rounded_rect(px, w, h, 18, 174, 110, 32, 7, 0x18FFFFFF);
	ui_fill_rounded_rect(px, w, h, w - 186, 174, 168, 32, 7, btn_ok);
	ui_stroke_rounded_rect(px, w, h, w - 186, 174, 168, 32, 7, 0x44FFFFFF);

	char user_line[96];
	snprintf(user_line, sizeof(user_line), "User: %s", server->pk_user[0] ? server->pk_user : "root");
	char masked[136];
	size_t plen = strlen(server->pk_pw_buf);
	if (server->pk_verifying) {
		snprintf(masked, sizeof(masked), "Verifying...");
	} else if (plen == 0) {
		snprintf(masked, sizeof(masked), "Password_");
	} else if (server->pk_pw_show) {
		snprintf(masked, sizeof(masked), "%.32s_", server->pk_pw_buf);
	} else {
		size_t show_n = plen > 32 ? 32 : plen;
		memset(masked, '*', show_n);
		masked[show_n] = '_';
		masked[show_n + 1] = '\0';
	}

#ifndef HAVE_PANGO
	const char *raw_msg = server->pk_message[0] ? server->pk_message : server->pk_action_id;
	char msg1[40] = "", msg2[40] = "";
	size_t mlen = strlen(raw_msg);
	if (mlen <= 35) {
		snprintf(msg1, sizeof(msg1), "%s", raw_msg);
	} else {
		size_t brk = 35;
		while (brk > 18 && raw_msg[brk] != ' ') brk--;
		if (raw_msg[brk] != ' ') brk = 35;
		memcpy(msg1, raw_msg, brk);
		msg1[brk] = '\0';
		const char *rest = raw_msg + brk;
		while (*rest == ' ') rest++;
		if (strlen(rest) <= 35) {
			snprintf(msg2, sizeof(msg2), "%s", rest);
		} else {
			snprintf(msg2, sizeof(msg2), "%.32s...", rest);
		}
	}
	char user_short[40], err_short[40];
	snprintf(user_short, sizeof(user_short), "%.35s", user_line);
	snprintf(err_short, sizeof(err_short), "%.35s", server->pk_err);
	fb_draw_text(px, w, w, h, 18, 16, 2, 0xFFF2F0EC, "Authentication Required");
	fb_draw_text(px, w, w, h, 18, 42, 2, 0xFFB8B4AE, msg1);
	if (msg2[0]) fb_draw_text(px, w, w, h, 18, 62, 2, 0xFFB8B4AE, msg2);
	fb_draw_text(px, w, w, h, 18, 88, 2, 0xFFB8B4AE, user_short);
	fb_draw_text(px, w, w, h, 26, 124, 2, plen ? 0xFFE6E4E0 : 0xFF88847E, masked);
	if (err_short[0]) fb_draw_text(px, w, w, h, 18, 154, 2, 0xFFE66B80, err_short);
	fb_draw_text(px, w, w, h, 38, 183, 2, 0xFFE6E4E0, "Cancel");
	fb_draw_text(px, w, w, h, w - 173, 183, 2, 0xFFF2F0EC, "Authenticate");
#else
	cairo_surface_t *surf = cairo_image_surface_create_for_data(raw, CAIRO_FORMAT_ARGB32, w, h, (int)stride);
	cairo_t *cr = cairo_create(surf);
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *bdesc = wm_pango_font_px(16.5, true);
	pango_layout_set_font_description(layout, bdesc);
	pango_layout_set_width(layout, (w - 36) * PANGO_SCALE);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
	cairo_set_source_rgba(cr, 0.95, 0.94, 0.92, 1.0);
	pango_layout_set_text(layout, "Authentication Required", -1); cairo_move_to(cr, 18, 14); pango_cairo_show_layout(cr, layout);
	pango_font_description_free(bdesc);

	PangoFontDescription *desc = wm_pango_font_px(15.5, false);
	pango_layout_set_font_description(layout, desc);
	cairo_set_source_rgba(cr, 0.78, 0.76, 0.74, 1.0);
	pango_layout_set_text(layout, server->pk_message[0] ? server->pk_message : server->pk_action_id, -1);
	cairo_move_to(cr, 18, 42); pango_cairo_show_layout(cr, layout);
	pango_layout_set_text(layout, user_line, -1); cairo_move_to(cr, 18, 86); pango_cairo_show_layout(cr, layout);
	pango_font_description_free(desc);

	PangoFontDescription *idesc = wm_pango_font_px(16.5, false);
	pango_layout_set_font_description(layout, idesc);
	pango_layout_set_width(layout, (w - 56) * PANGO_SCALE);
	cairo_set_source_rgba(cr, plen ? 0.94 : 0.55, plen ? 0.93 : 0.53, plen ? 0.91 : 0.50, 1.0);
	pango_layout_set_text(layout, masked, -1); cairo_move_to(cr, 28, 122); pango_cairo_show_layout(cr, layout);
	pango_layout_set_width(layout, (w - 36) * PANGO_SCALE);
	if (server->pk_err[0]) {
		cairo_set_source_rgba(cr, 0.92, 0.42, 0.48, 1.0);
		pango_layout_set_text(layout, server->pk_err, -1); cairo_move_to(cr, 18, 152); pango_cairo_show_layout(cr, layout);
	}
	cairo_set_source_rgba(cr, 0.94, 0.93, 0.91, 1.0);
	pango_layout_set_width(layout, -1);
	int bw1 = 0, bh1 = 0;
	pango_layout_set_text(layout, "Cancel", -1);
	pango_layout_get_pixel_size(layout, &bw1, &bh1);
	cairo_move_to(cr, 18 + (110 - bw1) / 2.0, 174 + (32 - bh1) / 2.0);
	pango_cairo_show_layout(cr, layout);
	int bw2 = 0, bh2 = 0;
	pango_layout_set_text(layout, "Authenticate", -1);
	pango_layout_get_pixel_size(layout, &bw2, &bh2);
	cairo_move_to(cr, (w - 186) + (168 - bw2) / 2.0, 174 + (32 - bh2) / 2.0);
	pango_cairo_show_layout(cr, layout);
	pango_font_description_free(idesc);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
#endif

	struct wm_pixel_buffer *buf = calloc(1, sizeof(*buf));
	wlr_buffer_init(&buf->base, &pixel_buffer_impl, w, h);
	buf->data = raw; buf->width = w; buf->height = h; buf->stride = stride;
	bool first_open = !server->pk_active || server->pk_closing;
	server->pk_closing = false;
	server->pk_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_buffer_create(server->pk_tree, &buf->base);
	wlr_buffer_drop(&buf->base);
	if (first_open) {
		server->pk_anim_y = by - 14.0;
		server->pk_target_y = by;
		server->pk_vel_y = 0.0;
		server->pk_animating = true;
		server->pk_alpha = 0.0;
		server->pk_vel_alpha = 0.0;
		server->pk_animating_alpha = true;
		wlr_scene_node_set_position(&server->pk_tree->node, bx, (int)server->pk_anim_y);
		float a0 = 0.0f;
		wlr_scene_node_for_each_buffer(&server->pk_tree->node, opacity_iter, &a0);
		start_anim_loop(server);
	} else {
		wlr_scene_node_set_position(&server->pk_tree->node, bx, (int)llround(server->pk_anim_y));
		float a = (float)server->pk_alpha;
		if (a < 0.0f) a = 0.0f;
		if (a > 1.0f) a = 1.0f;
		if (server->pk_animating_alpha) wlr_scene_node_for_each_buffer(&server->pk_tree->node, opacity_iter, &a);
	}
	wlr_scene_node_raise_to_top(&server->pk_tree->node);
	if (server->warmth_tree && server->warmth_tree->node.enabled) {
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
	server->pk_active = true;
}

static void submit_polkit_auth(struct wm_server *server) {
	if (server->pk_verifying || !server->pk_msg) return;
	if (getenv("DISPLAY")) spawn_command_async(server, "xhost +SI:localuser:root 2>/dev/null || true");
	server->pk_verifying = true;
	server->pk_err[0] = '\0';
	render_polkit_modal(server);
	struct wm_task *t = calloc(1, sizeof(*t));
	if (!t) { server->pk_verifying = false; return; }
	t->type = TASK_POLKIT_AUTH;
	snprintf(t->cmd, sizeof(t->cmd), "%s", server->pk_user[0] ? server->pk_user : "root");
	t->payload = strdup(server->pk_pw_buf);
	pthread_mutex_lock(&server->queue_mutex);
	if (server->task_tail) server->task_tail->next = t;
	else server->task_head = t;
	server->task_tail = t;
	pthread_cond_signal(&server->queue_cond);
	pthread_mutex_unlock(&server->queue_mutex);
}

static int polkit_agent_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect")) {
		static const char *xml =
			"<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\" "
			"\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">"
			"<node><interface name=\"org.freedesktop.PolicyKit1.AuthenticationAgent\">"
			"<method name=\"BeginAuthentication\">"
			"<arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/>"
			"<arg type=\"s\" direction=\"in\"/><arg type=\"a{ss}\" direction=\"in\"/>"
			"<arg type=\"s\" direction=\"in\"/><arg type=\"a(sa{sv})\" direction=\"in\"/>"
			"</method>"
			"<method name=\"CancelAuthentication\"><arg type=\"s\" direction=\"in\"/></method>"
			"</interface></node>";
		p_sd_bus_reply_method_return(m, "s", xml);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.PolicyKit1.AuthenticationAgent", "CancelAuthentication")) {
		const char *cookie = NULL;
		p_sd_bus_message_read_basic(m, 's', &cookie);
		p_sd_bus_reply_method_return(m, "");
		if (cookie && strcmp(cookie, server->pk_cookie) == 0) {
			cancel_polkit_auth(server);
		}
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.PolicyKit1.AuthenticationAgent", "BeginAuthentication")) {
		const char *aid = NULL, *msg = NULL, *icon = NULL, *cookie = NULL;
		p_sd_bus_message_read_basic(m, 's', &aid);
		p_sd_bus_message_read_basic(m, 's', &msg);
		p_sd_bus_message_read_basic(m, 's', &icon);
		(void)icon;
		if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "a{ss}");
		p_sd_bus_message_read_basic(m, 's', &cookie);
		char picked_user[64] = "";
		if (p_sd_bus_message_enter_container(m, 'a', "(sa{sv})") >= 0) {
			while (p_sd_bus_message_enter_container(m, 'r', "sa{sv}") > 0) {
				const char *kind = NULL;
				p_sd_bus_message_read_basic(m, 's', &kind);
				if (p_sd_bus_message_enter_container(m, 'a', "{sv}") >= 0) {
					while (p_sd_bus_message_enter_container(m, 'e', "sv") > 0) {
						const char *k = NULL;
						p_sd_bus_message_read_basic(m, 's', &k);
						if (!picked_user[0] && kind && strcmp(kind, "unix-user") == 0 && k && strcmp(k, "uid") == 0) {
							if (p_sd_bus_message_enter_container(m, 'v', "u") >= 0) {
								uint32_t uid = 0;
								p_sd_bus_message_read_basic(m, 'u', &uid);
								struct passwd *pw = getpwuid((uid_t)uid);
								if (pw && pw->pw_name) snprintf(picked_user, sizeof(picked_user), "%s", pw->pw_name);
								p_sd_bus_message_exit_container(m);
							} else if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "v");
						} else if (p_sd_bus_message_skip) {
							p_sd_bus_message_skip(m, "v");
						}
						p_sd_bus_message_exit_container(m);
					}
					p_sd_bus_message_exit_container(m);
				}
				p_sd_bus_message_exit_container(m);
			}
			p_sd_bus_message_exit_container(m);
		}
		if (!picked_user[0]) {
			struct passwd *pw = getpwuid(getuid());
			snprintf(picked_user, sizeof(picked_user), "%s", (pw && pw->pw_name) ? pw->pw_name : "root");
		}
		if (server->pk_msg) cancel_polkit_auth(server);
		server->pk_msg = p_sd_bus_message_ref ? p_sd_bus_message_ref(m) : NULL;
		snprintf(server->pk_action_id, sizeof(server->pk_action_id), "%s", aid ? aid : "");
		snprintf(server->pk_message, sizeof(server->pk_message), "%s", msg ? msg : "");
		snprintf(server->pk_cookie, sizeof(server->pk_cookie), "%s", cookie ? cookie : "");
		snprintf(server->pk_user, sizeof(server->pk_user), "%s", picked_user);
		server->pk_pw_buf[0] = '\0';
		server->pk_pw_show = false;
		server->pk_verifying = false;
		server->pk_err[0] = '\0';
		render_polkit_modal(server);
		return 1;
	}
	return 0;
}

static int handle_sys_dbus_fd(int fd, uint32_t mask, void *data) {
	(void)fd; (void)mask;
	struct wm_server *server = data;
	if (!server->sys_bus) return 0;
	while (p_sd_bus_process(server->sys_bus, NULL) > 0) {}
	if (p_sd_bus_flush) p_sd_bus_flush(server->sys_bus);
	return 0;
}

static void init_polkit_agent(struct wm_server *server) {
	if (!server->sdbus_dl || !p_sd_bus_open_system || !p_sd_bus_add_object || !p_sd_bus_call_method_async) return;
	void *sbus = NULL;
	if (p_sd_bus_open_system(&sbus) < 0 || !sbus) {
		wlr_log(WLR_ERROR, "Polkit agent disabled: sd_bus_open_system failed");
		return;
	}
	server->sys_bus = sbus;
	p_sd_bus_add_object(sbus, NULL, "/org/freedesktop/PolicyKit1/AuthenticationAgent", polkit_agent_cb, server);

	char *sid_alloc = NULL;
	const char *sid = getenv("XDG_SESSION_ID");
	if ((!sid || !sid[0]) && p_sd_pid_get_session) {
		if (p_sd_pid_get_session(0, &sid_alloc) >= 0 && sid_alloc) sid = sid_alloc;
	}

	const char *loc = getenv("LANG");
	if (!loc || !loc[0]) loc = "en_US.UTF-8";

	if (sid && sid[0]) {
		p_sd_bus_call_method_async(sbus, NULL,
			"org.freedesktop.PolicyKit1", "/org/freedesktop/PolicyKit1/Authority",
			"org.freedesktop.PolicyKit1.Authority", "RegisterAuthenticationAgent",
			NULL, NULL, "(sa{sv})ss",
			"unix-session", 1, "session-id", "s", sid,
			loc, "/org/freedesktop/PolicyKit1/AuthenticationAgent");
		wlr_log(WLR_INFO, "Polkit agent registered for session=%s", sid);
	} else {
		uint32_t pid = (uint32_t)getpid();
		uint64_t st = 0;
		p_sd_bus_call_method_async(sbus, NULL,
			"org.freedesktop.PolicyKit1", "/org/freedesktop/PolicyKit1/Authority",
			"org.freedesktop.PolicyKit1.Authority", "RegisterAuthenticationAgent",
			NULL, NULL, "(sa{sv})ss",
			"unix-process", 2, "pid", "u", pid, "start-time", "t", st,
			loc, "/org/freedesktop/PolicyKit1/AuthenticationAgent");
		wlr_log(WLR_INFO, "Polkit agent registered for pid=%u", pid);
	}
	free(sid_alloc);

	int fd = p_sd_bus_get_fd(sbus);
	if (fd >= 0) {
		server->sys_bus_source = wl_event_loop_add_fd(
			wl_display_get_event_loop(server->wl_display),
			fd, WL_EVENT_READABLE, handle_sys_dbus_fd, server);
	}
	while (p_sd_bus_process(sbus, NULL) > 0) {}
	if (p_sd_bus_flush) p_sd_bus_flush(sbus);
}

static void toggle_control_center(struct wm_server *server) {
	if (server->cc_active) {
		hide_control_center(server);
		return;
	}
	render_control_center_ui(server);
	poll_cc_async(server);
}

static int sni_watcher_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect")) {
		static const char *xml =
			"<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\" "
			"\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">"
			"<node>"
			"<interface name=\"org.kde.StatusNotifierWatcher\">"
			"<method name=\"RegisterStatusNotifierItem\"><arg name=\"service\" type=\"s\" direction=\"in\"/></method>"
			"<method name=\"RegisterStatusNotifierHost\"><arg name=\"service\" type=\"s\" direction=\"in\"/></method>"
			"<property name=\"RegisteredStatusNotifierItems\" type=\"as\" access=\"read\"/>"
			"<property name=\"IsStatusNotifierHostRegistered\" type=\"b\" access=\"read\"/>"
			"<property name=\"ProtocolVersion\" type=\"i\" access=\"read\"/>"
			"<signal name=\"StatusNotifierItemRegistered\"><arg type=\"s\"/></signal>"
			"<signal name=\"StatusNotifierItemUnregistered\"><arg type=\"s\"/></signal>"
			"</interface>"
			"</node>";
		p_sd_bus_reply_method_return(m, "s", xml);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem")) {
		const char *arg = NULL;
		if (p_sd_bus_message_read_basic(m, 's', &arg) < 0 || !arg) return 0;
		const char *sender = p_sd_bus_message_get_sender(m);
		char svc[128] = "", path[128] = "/StatusNotifierItem";
		if (arg[0] == '/') {
			snprintf(svc, sizeof(svc), "%s", sender ? sender : "");
			snprintf(path, sizeof(path), "%s", arg);
		} else {
			snprintf(svc, sizeof(svc), "%s", arg);
		}
		p_sd_bus_reply_method_return(m, "");
		if (svc[0]) {
			tray_add_item(server, svc, sender, path);
			char full[260];
			snprintf(full, sizeof(full), "%s%s", svc, path);
			p_sd_bus_emit_signal(server->tray_bus, "/StatusNotifierWatcher",
				"org.kde.StatusNotifierWatcher", "StatusNotifierItemRegistered", "s", full);
		}
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierHost")) {
		p_sd_bus_reply_method_return(m, "");
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "Get")) {
		const char *iface = NULL, *prop = NULL;
		p_sd_bus_message_read_basic(m, 's', &iface);
		p_sd_bus_message_read_basic(m, 's', &prop);
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		if (prop && strcmp(prop, "IsStatusNotifierHostRegistered") == 0) {
			int bval = 1;
			p_sd_bus_message_open_container(reply, 'v', "b");
			p_sd_bus_message_append_basic(reply, 'b', &bval);
			p_sd_bus_message_close_container(reply);
		} else if (prop && strcmp(prop, "ProtocolVersion") == 0) {
			int32_t pv = 0;
			p_sd_bus_message_open_container(reply, 'v', "i");
			p_sd_bus_message_append_basic(reply, 'i', &pv);
			p_sd_bus_message_close_container(reply);
		} else {
			p_sd_bus_message_open_container(reply, 'v', "as");
			p_sd_bus_message_open_container(reply, 'a', "s");
			for (int i = 0; i < server->tray_count; i++) {
				char full[260];
				snprintf(full, sizeof(full), "%s%s", server->tray_items[i].service, server->tray_items[i].path);
				p_sd_bus_message_append_basic(reply, 's', full);
			}
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
		}
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "GetAll")) {
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		p_sd_bus_message_open_container(reply, 'a', "{sv}");
		p_sd_bus_message_open_container(reply, 'e', "sv");
		p_sd_bus_message_append_basic(reply, 's', "IsStatusNotifierHostRegistered");
		int bval = 1;
		p_sd_bus_message_open_container(reply, 'v', "b");
		p_sd_bus_message_append_basic(reply, 'b', &bval);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_open_container(reply, 'e', "sv");
		p_sd_bus_message_append_basic(reply, 's', "ProtocolVersion");
		int32_t pv = 0;
		p_sd_bus_message_open_container(reply, 'v', "i");
		p_sd_bus_message_append_basic(reply, 'i', &pv);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_open_container(reply, 'e', "sv");
		p_sd_bus_message_append_basic(reply, 's', "RegisteredStatusNotifierItems");
		p_sd_bus_message_open_container(reply, 'v', "as");
		p_sd_bus_message_open_container(reply, 'a', "s");
		for (int i = 0; i < server->tray_count; i++) {
			char full[260];
			snprintf(full, sizeof(full), "%s%s", server->tray_items[i].service, server->tray_items[i].path);
			p_sd_bus_message_append_basic(reply, 's', full);
		}
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	return 0;
}

static int sni_registered_items_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_enter_container(m, 'v', "as") < 0) return 0;
	if (p_sd_bus_message_enter_container(m, 'a', "s") < 0) {
		p_sd_bus_message_exit_container(m);
		return 0;
	}
	const char *item = NULL;
	while (p_sd_bus_message_read_basic(m, 's', &item) > 0) {
		if (item && item[0]) tray_add_full_id(server, item);
	}
	p_sd_bus_message_exit_container(m);
	p_sd_bus_message_exit_container(m);
	return 0;
}

static int sni_list_names_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_enter_container(m, 'a', "s") < 0) return 0;
	const char *name = NULL;
	while (p_sd_bus_message_read_basic(m, 's', &name) > 0) {
		if (!name) continue;
		if (strstr(name, "StatusNotifierItem") != NULL ||
		    strstr(name, "NotificationItem") != NULL) {
			tray_add_item(server, name, name, "/StatusNotifierItem");
		}
	}
	p_sd_bus_message_exit_container(m);
	return 0;
}

static int sni_item_signal_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_is_signal(m, "org.kde.StatusNotifierWatcher", "StatusNotifierItemRegistered")) {
		const char *full = NULL;
		if (p_sd_bus_message_read_basic(m, 's', &full) >= 0 && full) {
			tray_add_full_id(server, full);
		}
	} else if (p_sd_bus_message_is_signal(m, "org.kde.StatusNotifierWatcher", "StatusNotifierItemUnregistered")) {
		const char *full = NULL;
		if (p_sd_bus_message_read_basic(m, 's', &full) >= 0 && full) {
			bool removed = false;
			for (int i = 0; i < server->tray_count; ) {
				char cur[260];
				snprintf(cur, sizeof(cur), "%s%s", server->tray_items[i].service, server->tray_items[i].path);
				if (strcmp(cur, full) == 0 || strcmp(server->tray_items[i].service, full) == 0) {
					if (server->tray_items[i].icon_buf) wlr_buffer_drop(server->tray_items[i].icon_buf);
					memmove(&server->tray_items[i], &server->tray_items[i + 1],
						(size_t)(server->tray_count - i - 1) * sizeof(server->tray_items[0]));
					server->tray_count--;
					removed = true;
				} else i++;
			}
			if (removed) tray_redraw_bars(server);
		}
	}
	return 0;
}

static int sni_name_owner_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (!p_sd_bus_message_is_signal(m, "org.freedesktop.DBus", "NameOwnerChanged")) return 0;
	const char *name = NULL, *old_o = NULL, *new_o = NULL;
	p_sd_bus_message_read_basic(m, 's', &name);
	p_sd_bus_message_read_basic(m, 's', &old_o);
	p_sd_bus_message_read_basic(m, 's', &new_o);
	if (name && (!new_o || !new_o[0])) {
		bool removed = false;
		for (int i = 0; i < server->tray_count; ) {
			if (strcmp(server->tray_items[i].unique_name, name) == 0 || strcmp(server->tray_items[i].service, name) == 0) {
				if (server->tray_items[i].icon_buf) wlr_buffer_drop(server->tray_items[i].icon_buf);
				memmove(&server->tray_items[i], &server->tray_items[i + 1],
					(size_t)(server->tray_count - i - 1) * sizeof(server->tray_items[0]));
				server->tray_count--;
				removed = true;
			} else i++;
		}
		if (removed) tray_redraw_bars(server);
	}
	return 0;
}

static int handle_tray_dbus_fd(int fd, uint32_t mask, void *data) {
	(void)fd; (void)mask;
	struct wm_server *server = data;
	if (!server->tray_bus) return 0;
	while (p_sd_bus_process(server->tray_bus, NULL) > 0) {}
	if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
	return 0;
}

struct pw_spa_chunk_min {
	uint32_t offset;
	uint32_t size;
	int32_t stride;
	int32_t flags;
};

struct pw_spa_data_min {
	uint32_t type;
	uint32_t flags;
	int64_t fd;
	uint32_t mapoffset;
	uint32_t maxsize;
	void *data;
	struct pw_spa_chunk_min *chunk;
};

struct pw_spa_buffer_min {
	uint32_t n_metas;
	uint32_t n_datas;
	void *metas;
	struct pw_spa_data_min *datas;
};

struct pw_buffer_min {
	struct pw_spa_buffer_min *buffer;
	void *user_data;
	uint64_t size;
	uint64_t requested;
};

struct pw_stream_events_min {
	uint32_t version;
	void (*destroy)(void *data);
	void (*state_changed)(void *data, int old_state, int state, const char *error);
	void (*control_info)(void *data, uint32_t id, const void *control);
	void (*io_changed)(void *data, uint32_t id, void *area, uint32_t size);
	void (*param_changed)(void *data, uint32_t id, const void *param);
	void (*add_buffer)(void *data, void *buffer);
	void (*remove_buffer)(void *data, void *buffer);
	void (*process)(void *data);
	void (*drained)(void *data);
	void (*command)(void *data, const void *command);
	void (*trigger_done)(void *data);
};

static void (*p_pw_init)(int *argc, char **argv[]);
static void *(*p_pw_thread_loop_new)(const char *name, const void *props);
static int (*p_pw_thread_loop_start)(void *loop);
static void (*p_pw_thread_loop_stop)(void *loop);
static void (*p_pw_thread_loop_destroy)(void *loop);
static void (*p_pw_thread_loop_lock)(void *loop);
static void (*p_pw_thread_loop_unlock)(void *loop);
static void *(*p_pw_thread_loop_get_loop)(void *loop);
static void *(*p_pw_properties_new)(const char *key, ...);
static void *(*p_pw_stream_new_simple)(void *loop, const char *name, void *props, const struct pw_stream_events_min *events, void *data);
static int (*p_pw_stream_connect)(void *stream, int direction, uint32_t target_id, int flags, const void **params, uint32_t n_params);
static int (*p_pw_stream_update_params)(void *stream, const void **params, uint32_t n_params);
static uint32_t (*p_pw_stream_get_node_id)(void *stream);
static struct pw_buffer_min *(*p_pw_stream_dequeue_buffer)(void *stream);
static int (*p_pw_stream_queue_buffer)(void *stream, struct pw_buffer_min *buffer);
static int (*p_pw_stream_trigger_process)(void *stream);
static void (*p_pw_stream_destroy)(void *stream);

static size_t spa_pod_build_format(uint8_t *buf, int w, int h) {
	uint32_t *p = (uint32_t *)buf;

	p[0] = 0; p[1] = 15; p[2] = 0x40003; p[3] = 3;
	size_t idx = 4;

	p[idx++] = 1; p[idx++] = 0; p[idx++] = 4; p[idx++] = 3; p[idx++] = 2; p[idx++] = 0;

	p[idx++] = 2; p[idx++] = 0; p[idx++] = 4; p[idx++] = 3; p[idx++] = 1; p[idx++] = 0;

	p[idx++] = 0x20001; p[idx++] = 0; p[idx++] = 4; p[idx++] = 3; p[idx++] = 8; p[idx++] = 0;

	p[idx++] = 0x20003; p[idx++] = 0; p[idx++] = 8; p[idx++] = 10; p[idx++] = (uint32_t)w; p[idx++] = (uint32_t)h;

	p[idx++] = 0x20004; p[idx++] = 0; p[idx++] = 8; p[idx++] = 11; p[idx++] = 60; p[idx++] = 1;
	p[0] = (uint32_t)((idx - 2) * 4);
	return idx * 4;
}

static size_t spa_pod_build_buffers(uint8_t *buf, int w, int h) {
	uint32_t stride = (uint32_t)(w * 4);
	uint32_t bsize = stride * (uint32_t)h;
	uint32_t *p = (uint32_t *)buf;

	p[0] = 0; p[1] = 15; p[2] = 0x40004; p[3] = 5;
	size_t idx = 4;

	p[idx++] = 1; p[idx++] = 0; p[idx++] = 28; p[idx++] = 19;
	p[idx++] = 1; p[idx++] = 0; p[idx++] = 4; p[idx++] = 4;
	p[idx++] = 4; p[idx++] = 2; p[idx++] = 8; p[idx++] = 0;

	p[idx++] = 2; p[idx++] = 0; p[idx++] = 4; p[idx++] = 4; p[idx++] = 1; p[idx++] = 0;

	p[idx++] = 3; p[idx++] = 0; p[idx++] = 4; p[idx++] = 4; p[idx++] = bsize; p[idx++] = 0;

	p[idx++] = 4; p[idx++] = 0; p[idx++] = 4; p[idx++] = 4; p[idx++] = stride; p[idx++] = 0;

	p[idx++] = 5; p[idx++] = 0; p[idx++] = 4; p[idx++] = 4; p[idx++] = 16; p[idx++] = 0;

	p[idx++] = 6; p[idx++] = 0; p[idx++] = 20; p[idx++] = 19;
	p[idx++] = 4; p[idx++] = 0; p[idx++] = 4; p[idx++] = 4;
	p[idx++] = 6; p[idx++] = 0;
	p[0] = (uint32_t)((idx - 2) * 4);
	return idx * 4;
}

struct sc_pw_ctx {
	struct wm_server *server;
	int slot;
};

static void sc_pw_state_changed(void *data, int old_state, int state, const char *error) {
	(void)old_state; (void)error;
	struct sc_pw_ctx *ctx = data;
	struct wm_server *server = ctx->server;
	int slot = ctx->slot;
	if (slot < 0 || slot >= 8) return;
	if (state >= 2 && server->sc_sessions[slot].pw_stream) {
		uint32_t nid = p_pw_stream_get_node_id(server->sc_sessions[slot].pw_stream);
		if (nid != 0 && nid != 0xffffffffu) {
			__atomic_store_n(&server->sc_sessions[slot].pw_node_id, nid, __ATOMIC_RELEASE);
			if (server->sc_notify_fd >= 0) {
				uint64_t one = 1;
				ssize_t ignored = write(server->sc_notify_fd, &one, sizeof(one));
				(void)ignored;
			}
		}
	}
}

static void sc_pw_param_changed(void *data, uint32_t id, const void *param) {
	struct sc_pw_ctx *ctx = data;
	struct wm_server *server = ctx->server;
	int slot = ctx->slot;
	if (slot < 0 || slot >= 8 || !param || id != 4) return;
	uint8_t bpod[256];
	spa_pod_build_buffers(bpod, server->sc_sessions[slot].w, server->sc_sessions[slot].h);
	const void *params[1] = { bpod };
	int r = p_pw_stream_update_params(server->sc_sessions[slot].pw_stream, params, 1);
	wlr_log(WLR_INFO, "ScreenCast format negotiated (id=%u) buffers update_params=%d", id, r);
}

static const struct pw_stream_events_min sc_pw_events = {
	.version = 2,
	.state_changed = sc_pw_state_changed,
	.param_changed = sc_pw_param_changed,
};

static bool ensure_pipewire_loaded(struct wm_server *server) {
	if (server->pw_loop) return true;
	void *dl = dlopen("libpipewire-0.3.so.0", RTLD_LAZY);
	if (!dl) {
		wlr_log(WLR_ERROR, "ScreenCast: failed to dlopen libpipewire-0.3.so.0: %s", dlerror());
		return false;
	}
	p_pw_init = dlsym(dl, "pw_init");
	p_pw_thread_loop_new = dlsym(dl, "pw_thread_loop_new");
	p_pw_thread_loop_start = dlsym(dl, "pw_thread_loop_start");
	p_pw_thread_loop_stop = dlsym(dl, "pw_thread_loop_stop");
	p_pw_thread_loop_destroy = dlsym(dl, "pw_thread_loop_destroy");
	p_pw_thread_loop_lock = dlsym(dl, "pw_thread_loop_lock");
	p_pw_thread_loop_unlock = dlsym(dl, "pw_thread_loop_unlock");
	p_pw_thread_loop_get_loop = dlsym(dl, "pw_thread_loop_get_loop");
	p_pw_properties_new = dlsym(dl, "pw_properties_new");
	p_pw_stream_new_simple = dlsym(dl, "pw_stream_new_simple");
	p_pw_stream_connect = dlsym(dl, "pw_stream_connect");
	p_pw_stream_update_params = dlsym(dl, "pw_stream_update_params");
	p_pw_stream_get_node_id = dlsym(dl, "pw_stream_get_node_id");
	p_pw_stream_dequeue_buffer = dlsym(dl, "pw_stream_dequeue_buffer");
	p_pw_stream_queue_buffer = dlsym(dl, "pw_stream_queue_buffer");
	p_pw_stream_trigger_process = dlsym(dl, "pw_stream_trigger_process");
	p_pw_stream_destroy = dlsym(dl, "pw_stream_destroy");
	if (!p_pw_init || !p_pw_thread_loop_new || !p_pw_thread_loop_start ||
	    !p_pw_stream_new_simple || !p_pw_stream_connect || !p_pw_stream_get_node_id ||
	    !p_pw_stream_dequeue_buffer || !p_pw_stream_queue_buffer || !p_pw_stream_destroy) {
		dlclose(dl);
		return false;
	}
	p_pw_init(NULL, NULL);
	void *loop = p_pw_thread_loop_new("win-screencast", NULL);
	if (!loop || p_pw_thread_loop_start(loop) < 0) {
		if (loop && p_pw_thread_loop_destroy) p_pw_thread_loop_destroy(loop);
		dlclose(dl);
		return false;
	}
	server->pw_dl = dl;
	server->pw_loop = loop;
	return true;
}

typedef struct {
	bool active;
	char session_handle[256];
	char app_id[128];
	char restore_output[128];
	char selected_output[128];
	uint32_t persist_mode;
	int sc_slot;
	void *pending_start_msg;
	struct wm_server *server;
	pid_t picker_pid;
	int picker_fd;
	struct wl_event_source *picker_src;
	char picker_buf[256];
	size_t picker_len;
} WinPortalSession;

static WinPortalSession win_portal_sessions[8];

static bool win_portal_output_exists(struct wm_server *server, const char *name) {
	if (!name || !name[0]) return false;
	struct wm_output *o;
	wl_list_for_each(o, &server->outputs, link) {
		if (o->wlr_output && o->wlr_output->name && strcmp(o->wlr_output->name, name) == 0) return true;
	}
	return false;
}

static void win_portal_send_empty_reply(struct wm_server *server, void *m, uint32_t code) {
	if (!server || !server->tray_bus || !m) return;
	void *reply = NULL;
	p_sd_bus_message_new_method_return(m, &reply);
	p_sd_bus_message_append_basic(reply, 'u', &code);
	p_sd_bus_message_open_container(reply, 'a', "{sv}");
	p_sd_bus_message_close_container(reply);
	p_sd_bus_send(server->tray_bus, reply, NULL);
	p_sd_bus_message_unref(reply);
	if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
}

static void win_portal_send_start_reply(struct wm_server *server, void *m, uint32_t node_id, WinPortalSession *ps) {
	if (!server || !server->tray_bus || !m) return;
	void *reply = NULL;
	uint32_t code = 0;
	uint32_t src_type = 1;
	p_sd_bus_message_new_method_return(m, &reply);
	p_sd_bus_message_append_basic(reply, 'u', &code);
	p_sd_bus_message_open_container(reply, 'a', "{sv}");
	p_sd_bus_message_open_container(reply, 'e', "sv");
	p_sd_bus_message_append_basic(reply, 's', "streams");
	p_sd_bus_message_open_container(reply, 'v', "a(ua{sv})");
	p_sd_bus_message_open_container(reply, 'a', "(ua{sv})");
	p_sd_bus_message_open_container(reply, 'r', "ua{sv}");
	p_sd_bus_message_append_basic(reply, 'u', &node_id);
	p_sd_bus_message_open_container(reply, 'a', "{sv}");
	p_sd_bus_message_open_container(reply, 'e', "sv");
	p_sd_bus_message_append_basic(reply, 's', "source_type");
	p_sd_bus_message_open_container(reply, 'v', "u");
	p_sd_bus_message_append_basic(reply, 'u', &src_type);
	p_sd_bus_message_close_container(reply);
	p_sd_bus_message_close_container(reply);
	p_sd_bus_message_close_container(reply);
	p_sd_bus_message_close_container(reply);
	p_sd_bus_message_close_container(reply);
	p_sd_bus_message_close_container(reply);
	p_sd_bus_message_close_container(reply);
	if (ps && ps->persist_mode > 0 && ps->selected_output[0]) {
		uint32_t ver = 1;
		const char *vendor = "WIN";
		const char *out_name = ps->selected_output;
		uint32_t pm = ps->persist_mode;
		p_sd_bus_message_open_container(reply, 'e', "sv");
		p_sd_bus_message_append_basic(reply, 's', "persist_mode");
		p_sd_bus_message_open_container(reply, 'v', "u");
		p_sd_bus_message_append_basic(reply, 'u', &pm);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_open_container(reply, 'e', "sv");
		p_sd_bus_message_append_basic(reply, 's', "restore_data");
		p_sd_bus_message_open_container(reply, 'v', "(suv)");
		p_sd_bus_message_open_container(reply, 'r', "suv");
		p_sd_bus_message_append_basic(reply, 's', vendor);
		p_sd_bus_message_append_basic(reply, 'u', &ver);
		p_sd_bus_message_open_container(reply, 'v', "s");
		p_sd_bus_message_append_basic(reply, 's', out_name);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
	}
	p_sd_bus_message_close_container(reply);
	p_sd_bus_send(server->tray_bus, reply, NULL);
	p_sd_bus_message_unref(reply);
	if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
}

static WinPortalSession *win_portal_find(const char *session_handle) {
	if (!session_handle || !session_handle[0]) return NULL;
	for (int i = 0; i < 8; i++) {
		if (win_portal_sessions[i].active &&
		    strcmp(win_portal_sessions[i].session_handle, session_handle) == 0) {
			return &win_portal_sessions[i];
		}
	}
	return NULL;
}

static WinPortalSession *win_portal_alloc(struct wm_server *server, const char *session_handle) {
	WinPortalSession *ps = win_portal_find(session_handle);
	if (ps) return ps;
	for (int i = 0; i < 8; i++) {
		if (!win_portal_sessions[i].active) {
			memset(&win_portal_sessions[i], 0, sizeof(win_portal_sessions[i]));
			win_portal_sessions[i].active = true;
			win_portal_sessions[i].sc_slot = -1;
			win_portal_sessions[i].picker_fd = -1;
			win_portal_sessions[i].server = server;
			snprintf(win_portal_sessions[i].session_handle,
			         sizeof(win_portal_sessions[i].session_handle), "%s", session_handle);
			return &win_portal_sessions[i];
		}
	}
	return NULL;
}

static void win_portal_notify_node(struct wm_server *server, int sc_slot, uint32_t nid) {
	for (int i = 0; i < 8; i++) {
		WinPortalSession *ps = &win_portal_sessions[i];
		if (ps->active && ps->sc_slot == sc_slot && ps->pending_start_msg) {
			void *msg = ps->pending_start_msg;
			ps->pending_start_msg = NULL;
			win_portal_send_start_reply(server, msg, nid, ps);
			if (p_sd_bus_message_unref) p_sd_bus_message_unref(msg);
		}
	}
}

static int handle_sc_notify(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct wm_server *server = data;
	uint64_t cnt = 0;
	while (read(fd, &cnt, sizeof(cnt)) > 0) {}
	for (int i = 0; i < 8; i++) {
		if (!server->sc_sessions[i].active || server->sc_sessions[i].stream_added_emitted) continue;
		uint32_t nid = __atomic_load_n(&server->sc_sessions[i].pw_node_id, __ATOMIC_ACQUIRE);
		if (nid != 0 && server->tray_bus) {
			server->sc_sessions[i].stream_added_emitted = true;
			p_sd_bus_emit_signal(server->tray_bus, server->sc_sessions[i].stream_path,
				"org.gnome.Mutter.ScreenCast.Stream", "PipeWireStreamAdded", "u", nid);
			if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
			wlr_log(WLR_INFO, "ScreenCast emitted PipeWireStreamAdded(%u) on %s",
				nid, server->sc_sessions[i].stream_path);
			win_portal_notify_node(server, i, nid);
		}
	}
	return 0;
}

static void sc_stop_session(struct wm_server *server, int slot) {
	if (slot < 0 || slot >= 8 || !server->sc_sessions[slot].active) return;
	if (server->sc_sessions[slot].pw_stream && server->pw_loop) {
		p_pw_thread_loop_lock(server->pw_loop);
		p_pw_stream_destroy(server->sc_sessions[slot].pw_stream);
		server->sc_sessions[slot].pw_stream = NULL;
		p_pw_thread_loop_unlock(server->pw_loop);
	}
	if (server->tray_bus && server->sc_sessions[slot].session_path[0]) {
		p_sd_bus_emit_signal(server->tray_bus, server->sc_sessions[slot].session_path,
			"org.gnome.Mutter.ScreenCast.Session", "Closed", "");
	}
	memset(&server->sc_sessions[slot], 0, sizeof(server->sc_sessions[slot]));
}

static void output_commit_screencast(struct wm_output *output, struct wlr_buffer *buf) {
	if (!output || !buf) return;
	struct wm_server *server = output->server;
	if (!server->pw_loop) return;
	bool any = false;
	for (int i = 0; i < 8; i++) {
		if (server->sc_sessions[i].active && server->sc_sessions[i].started &&
		    server->sc_sessions[i].output == output && server->sc_sessions[i].pw_stream &&
		    __atomic_load_n(&server->sc_sessions[i].pw_node_id, __ATOMIC_ACQUIRE) != 0) {
			any = true;
			break;
		}
	}
	if (!any) return;
	static bool logged_once = false;
	struct wlr_texture *tex = wlr_texture_from_buffer(server->renderer, buf);
	if (!tex) {
		if (!logged_once) {
			wlr_log(WLR_ERROR, "ScreenCast: wlr_texture_from_buffer returned NULL");
			logged_once = true;
		}
		return;
	}

	for (int i = 0; i < 8; i++) {
		if (!server->sc_sessions[i].active || !server->sc_sessions[i].started ||
		    server->sc_sessions[i].output != output || !server->sc_sessions[i].pw_stream) continue;
		if (__atomic_load_n(&server->sc_sessions[i].pw_node_id, __ATOMIC_ACQUIRE) == 0) continue;

		p_pw_thread_loop_lock(server->pw_loop);
		struct pw_buffer_min *pw_buf = p_pw_stream_dequeue_buffer(server->sc_sessions[i].pw_stream);
		if (pw_buf && pw_buf->buffer && pw_buf->buffer->n_datas > 0) {
			struct pw_spa_data_min *d = &pw_buf->buffer->datas[0];
			int w = server->sc_sessions[i].w;
			int h = server->sc_sessions[i].h;
			uint32_t stride = (uint32_t)(w * 4);
			if (d->data && d->maxsize >= stride * (uint32_t)h) {
				struct wlr_texture_read_pixels_options opts = {
					.data = d->data,
					.format = DRM_FORMAT_XRGB8888,
					.stride = stride,
				};
				bool ok = wlr_texture_read_pixels(tex, &opts);
				if (!ok) {
					opts.format = DRM_FORMAT_ARGB8888;
					ok = wlr_texture_read_pixels(tex, &opts);
				}
				if (ok) {
					if (d->chunk) {
						d->chunk->offset = 0;
						d->chunk->size = stride * (uint32_t)h;
						d->chunk->stride = (int32_t)stride;
						d->chunk->flags = 0;
					}
					if (!logged_once) {
						wlr_log(WLR_INFO, "ScreenCast: pushed first frame %dx%d", w, h);
						logged_once = true;
					}
				} else if (!logged_once) {
					wlr_log(WLR_ERROR, "ScreenCast: wlr_texture_read_pixels failed");
					logged_once = true;
				}
			} else if (!logged_once) {
				wlr_log(WLR_ERROR, "ScreenCast: bad pw buffer type=%u flags=%u fd=%lld data=%p maxsize=%u need=%u",
					d->type, d->flags, (long long)d->fd, d->data, d->maxsize, stride * (uint32_t)h);
				logged_once = true;
			}
			p_pw_stream_queue_buffer(server->sc_sessions[i].pw_stream, pw_buf);
			if (p_pw_stream_trigger_process) p_pw_stream_trigger_process(server->sc_sessions[i].pw_stream);
		} else if (!logged_once) {
			wlr_log(WLR_INFO, "ScreenCast: pw_stream_dequeue_buffer returned NULL");
		}
		p_pw_thread_loop_unlock(server->pw_loop);
	}
	wlr_texture_destroy(tex);
}

static int mutter_display_config_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect")) {
		static const char *xml =
			"<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\" "
			"\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">"
			"<node><interface name=\"org.gnome.Mutter.DisplayConfig\">"
			"<method name=\"GetCurrentState\">"
			"<arg name=\"serial\" type=\"u\" direction=\"out\"/>"
			"<arg name=\"monitors\" type=\"a((ssss)a(siiddada{sv})a{sv})\" direction=\"out\"/>"
			"<arg name=\"logical_monitors\" type=\"a(iiduba(ssss)a{sv})\" direction=\"out\"/>"
			"<arg name=\"properties\" type=\"a{sv}\" direction=\"out\"/>"
			"</method>"
			"<property name=\"PowerSaveMode\" type=\"i\" access=\"read\"/>"
			"<property name=\"ApplyMonitorsConfigAllowed\" type=\"b\" access=\"read\"/>"
			"</interface></node>";
		p_sd_bus_reply_method_return(m, "s", xml);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "GetAll")) {
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		p_sd_bus_message_open_container(reply, 'a', "{sv}");
		p_sd_bus_message_open_container(reply, 'e', "sv");
		p_sd_bus_message_append_basic(reply, 's', "PowerSaveMode");
		int32_t psm = 0;
		p_sd_bus_message_open_container(reply, 'v', "i");
		p_sd_bus_message_append_basic(reply, 'i', &psm);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_open_container(reply, 'e', "sv");
		p_sd_bus_message_append_basic(reply, 's', "ApplyMonitorsConfigAllowed");
		int bval = 0;
		p_sd_bus_message_open_container(reply, 'v', "b");
		p_sd_bus_message_append_basic(reply, 'b', &bval);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "Get")) {
		const char *iface = NULL, *prop = NULL;
		p_sd_bus_message_read_basic(m, 's', &iface);
		p_sd_bus_message_read_basic(m, 's', &prop);
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		if (prop && strcmp(prop, "ApplyMonitorsConfigAllowed") == 0) {
			int bval = 0;
			p_sd_bus_message_open_container(reply, 'v', "b");
			p_sd_bus_message_append_basic(reply, 'b', &bval);
			p_sd_bus_message_close_container(reply);
		} else {
			int32_t psm = 0;
			p_sd_bus_message_open_container(reply, 'v', "i");
			p_sd_bus_message_append_basic(reply, 'i', &psm);
			p_sd_bus_message_close_container(reply);
		}
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.gnome.Mutter.DisplayConfig", "GetCurrentState")) {
		wlr_log(WLR_INFO, "Mutter.DisplayConfig.GetCurrentState called");
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		uint32_t serial = 1;
		p_sd_bus_message_append_basic(reply, 'u', &serial);

		p_sd_bus_message_open_container(reply, 'a', "((ssss)a(siiddada{sv})a{sv})");
		struct wm_output *out;
		wl_list_for_each(out, &server->outputs, link) {
			struct wlr_output *wo = out->wlr_output;
			const char *conn = wo->name ? wo->name : "WL-1";
			const char *make = wo->make ? wo->make : "Generic";
			const char *model = wo->model ? wo->model : "Display";
			const char *ser = wo->serial ? wo->serial : "0";
			p_sd_bus_message_open_container(reply, 'r', "(ssss)a(siiddada{sv})a{sv}");
			p_sd_bus_message_open_container(reply, 'r', "ssss");
			p_sd_bus_message_append_basic(reply, 's', conn);
			p_sd_bus_message_append_basic(reply, 's', make);
			p_sd_bus_message_append_basic(reply, 's', model);
			p_sd_bus_message_append_basic(reply, 's', ser);
			p_sd_bus_message_close_container(reply);

			p_sd_bus_message_open_container(reply, 'a', "(siiddada{sv})");
			int32_t mw = wo->width > 0 ? wo->width : 1920;
			int32_t mh = wo->height > 0 ? wo->height : 1080;
			double mhz = wo->refresh > 0 ? (wo->refresh / 1000.0) : 60.0;
			double pscale = wo->scale > 0.0f ? (double)wo->scale : 1.0;
			char mid[64];
			snprintf(mid, sizeof(mid), "%dx%d@%.0f", mw, mh, mhz);
			p_sd_bus_message_open_container(reply, 'r', "siiddada{sv}");
			p_sd_bus_message_append_basic(reply, 's', mid);
			p_sd_bus_message_append_basic(reply, 'i', &mw);
			p_sd_bus_message_append_basic(reply, 'i', &mh);
			p_sd_bus_message_append_basic(reply, 'd', &mhz);
			p_sd_bus_message_append_basic(reply, 'd', &pscale);
			p_sd_bus_message_open_container(reply, 'a', "d");
			p_sd_bus_message_append_basic(reply, 'd', &pscale);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_open_container(reply, 'a', "{sv}");
			p_sd_bus_message_open_container(reply, 'e', "sv");
			p_sd_bus_message_append_basic(reply, 's', "is-current");
			int is_cur = 1;
			p_sd_bus_message_open_container(reply, 'v', "b");
			p_sd_bus_message_append_basic(reply, 'b', &is_cur);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);

			p_sd_bus_message_open_container(reply, 'a', "{sv}");
			p_sd_bus_message_open_container(reply, 'e', "sv");
			p_sd_bus_message_append_basic(reply, 's', "display-name");
			p_sd_bus_message_open_container(reply, 'v', "s");
			p_sd_bus_message_append_basic(reply, 's', conn);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
		}
		p_sd_bus_message_close_container(reply);

		p_sd_bus_message_open_container(reply, 'a', "(iiduba(ssss)a{sv})");
		bool first_mon = true;
		wl_list_for_each(out, &server->outputs, link) {
			struct wlr_output *wo = out->wlr_output;
			struct wlr_box ob;
			wlr_output_layout_get_box(server->output_layout, wo, &ob);
			int32_t lx = ob.x, ly = ob.y;
			double lsc = wo->scale > 0.0f ? (double)wo->scale : 1.0;
			uint32_t ltr = 0;
			int is_prim = first_mon ? 1 : 0;
			first_mon = false;
			const char *conn = wo->name ? wo->name : "WL-1";
			const char *make = wo->make ? wo->make : "Generic";
			const char *model = wo->model ? wo->model : "Display";
			const char *ser = wo->serial ? wo->serial : "0";
			p_sd_bus_message_open_container(reply, 'r', "iiduba(ssss)a{sv}");
			p_sd_bus_message_append_basic(reply, 'i', &lx);
			p_sd_bus_message_append_basic(reply, 'i', &ly);
			p_sd_bus_message_append_basic(reply, 'd', &lsc);
			p_sd_bus_message_append_basic(reply, 'u', &ltr);
			p_sd_bus_message_append_basic(reply, 'b', &is_prim);
			p_sd_bus_message_open_container(reply, 'a', "(ssss)");
			p_sd_bus_message_open_container(reply, 'r', "ssss");
			p_sd_bus_message_append_basic(reply, 's', conn);
			p_sd_bus_message_append_basic(reply, 's', make);
			p_sd_bus_message_append_basic(reply, 's', model);
			p_sd_bus_message_append_basic(reply, 's', ser);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_open_container(reply, 'a', "{sv}");
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
		}
		p_sd_bus_message_close_container(reply);

		p_sd_bus_message_open_container(reply, 'a', "{sv}");
		p_sd_bus_message_close_container(reply);

		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	return 0;
}

static int mutter_screencast_session_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct sc_pw_ctx *ctx = userdata;
	struct wm_server *server = ctx->server;
	int slot = ctx->slot;
	if (slot < 0 || slot >= 8 || !server->sc_sessions[slot].active) return 0;

	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect")) {
		static const char *xml =
			"<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\" "
			"\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">"
			"<node><interface name=\"org.gnome.Mutter.ScreenCast.Session\">"
			"<method name=\"Start\"/>"
			"<method name=\"Stop\"/>"
			"<method name=\"RecordMonitor\">"
			"<arg name=\"connector\" type=\"s\" direction=\"in\"/>"
			"<arg name=\"properties\" type=\"a{sv}\" direction=\"in\"/>"
			"<arg name=\"stream_path\" type=\"o\" direction=\"out\"/>"
			"</method>"
			"<signal name=\"Closed\"/>"
			"</interface></node>";
		p_sd_bus_reply_method_return(m, "s", xml);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "GetAll")) {
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		p_sd_bus_message_open_container(reply, 'a', "{sv}");
		p_sd_bus_message_close_container(reply);
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.gnome.Mutter.ScreenCast.Session", "RecordMonitor")) {
		wlr_log(WLR_INFO, "Mutter.ScreenCast.Session.RecordMonitor called");
		const char *conn = NULL;
		p_sd_bus_message_read_basic(m, 's', &conn);
		if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "a{sv}");
		struct wm_output *target = NULL, *o;
		wl_list_for_each(o, &server->outputs, link) {
			if (!conn || !conn[0] || (o->wlr_output->name && strcmp(o->wlr_output->name, conn) == 0)) {
				target = o;
				break;
			}
		}
		if (!target && !wl_list_empty(&server->outputs)) {
			target = wl_container_of(server->outputs.next, target, link);
		}
		server->sc_sessions[slot].output = target;
		if (target) {
			snprintf(server->sc_sessions[slot].connector, sizeof(server->sc_sessions[slot].connector),
				"%s", target->wlr_output->name ? target->wlr_output->name : "WL-1");
			server->sc_sessions[slot].w = target->wlr_output->width > 0 ? target->wlr_output->width : 1920;
			server->sc_sessions[slot].h = target->wlr_output->height > 0 ? target->wlr_output->height : 1080;
		}
		p_sd_bus_reply_method_return(m, "o", server->sc_sessions[slot].stream_path);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.gnome.Mutter.ScreenCast.Session", "Start")) {
		p_sd_bus_reply_method_return(m, "");
		if (!server->sc_sessions[slot].started && server->sc_sessions[slot].output &&
		    ensure_pipewire_loaded(server)) {
			server->sc_sessions[slot].started = true;
			p_pw_thread_loop_lock(server->pw_loop);
			void *props = p_pw_properties_new(
				"media.type", "Video",
				"media.category", "Capture",
				"media.role", "Screen",
				NULL);
			void *stream = p_pw_stream_new_simple(
				p_pw_thread_loop_get_loop(server->pw_loop),
				"win-screencast",
				props,
				&sc_pw_events,
				ctx);
			if (stream) {
				server->sc_sessions[slot].pw_stream = stream;
				uint8_t fpod[256], bpod[256];
				spa_pod_build_format(fpod, server->sc_sessions[slot].w, server->sc_sessions[slot].h);
				spa_pod_build_buffers(bpod, server->sc_sessions[slot].w, server->sc_sessions[slot].h);
				const void *params[2] = { fpod, bpod };
				p_pw_stream_connect(stream, 1 , 0xffffffffu ,
					(1 << 2) | (1 << 3) , params, 2);
			}
			p_pw_thread_loop_unlock(server->pw_loop);
			wlr_output_schedule_frame(server->sc_sessions[slot].output->wlr_output);
		}
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.gnome.Mutter.ScreenCast.Session", "Stop")) {
		p_sd_bus_reply_method_return(m, "");
		sc_stop_session(server, slot);
		return 1;
	}
	return 0;
}

static int mutter_screencast_stream_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct sc_pw_ctx *ctx = userdata;
	struct wm_server *server = ctx->server;
	int slot = ctx->slot;
	if (slot < 0 || slot >= 8 || !server->sc_sessions[slot].active) return 0;

	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect")) {
		static const char *xml =
			"<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\" "
			"\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">"
			"<node><interface name=\"org.gnome.Mutter.ScreenCast.Stream\">"
			"<method name=\"Start\"/>"
			"<method name=\"Stop\"/>"
			"<signal name=\"PipeWireStreamAdded\"><arg name=\"node_id\" type=\"u\"/></signal>"
			"<property name=\"Parameters\" type=\"a{sv}\" access=\"read\"/>"
			"</interface></node>";
		p_sd_bus_reply_method_return(m, "s", xml);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.gnome.Mutter.ScreenCast.Stream", "Start")) {
		p_sd_bus_reply_method_return(m, "");
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.gnome.Mutter.ScreenCast.Stream", "Stop")) {
		p_sd_bus_reply_method_return(m, "");
		sc_stop_session(server, slot);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "Get") ||
	    p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "GetAll")) {
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "Get")) {
			p_sd_bus_message_open_container(reply, 'v', "a{sv}");
			p_sd_bus_message_open_container(reply, 'a', "{sv}");
			p_sd_bus_message_close_container(reply);
			p_sd_bus_message_close_container(reply);
		} else {
			p_sd_bus_message_open_container(reply, 'a', "{sv}");
			p_sd_bus_message_close_container(reply);
		}
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	return 0;
}

static struct sc_pw_ctx sc_pw_contexts[8];

static int mutter_screencast_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect")) {
		static const char *xml =
			"<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\" "
			"\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">"
			"<node><interface name=\"org.gnome.Mutter.ScreenCast\">"
			"<method name=\"CreateSession\">"
			"<arg name=\"properties\" type=\"a{sv}\" direction=\"in\"/>"
			"<arg name=\"session_path\" type=\"o\" direction=\"out\"/>"
			"</method>"
			"<property name=\"Version\" type=\"i\" access=\"read\"/>"
			"</interface></node>";
		p_sd_bus_reply_method_return(m, "s", xml);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "GetAll")) {
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		p_sd_bus_message_open_container(reply, 'a', "{sv}");
		p_sd_bus_message_open_container(reply, 'e', "sv");
		p_sd_bus_message_append_basic(reply, 's', "Version");
		int32_t ver = 4;
		p_sd_bus_message_open_container(reply, 'v', "i");
		p_sd_bus_message_append_basic(reply, 'i', &ver);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "Get")) {
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		int32_t ver = 4;
		p_sd_bus_message_open_container(reply, 'v', "i");
		p_sd_bus_message_append_basic(reply, 'i', &ver);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.gnome.Mutter.ScreenCast", "CreateSession")) {
		wlr_log(WLR_INFO, "Mutter.ScreenCast.CreateSession called");
		if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "a{sv}");
		int slot = -1;
		for (int i = 0; i < 8; i++) {
			if (!server->sc_sessions[i].active) { slot = i; break; }
		}
		if (slot < 0) return 0;
		uint32_t sid = ++server->sc_next_id;
		memset(&server->sc_sessions[slot], 0, sizeof(server->sc_sessions[slot]));
		server->sc_sessions[slot].active = true;
		server->sc_sessions[slot].id = sid;
		snprintf(server->sc_sessions[slot].session_path, sizeof(server->sc_sessions[slot].session_path),
			"/org/gnome/Mutter/ScreenCast/Session/u%u", sid);
		snprintf(server->sc_sessions[slot].stream_path, sizeof(server->sc_sessions[slot].stream_path),
			"/org/gnome/Mutter/ScreenCast/Stream/u%u", sid);
		sc_pw_contexts[slot].server = server;
		sc_pw_contexts[slot].slot = slot;
		p_sd_bus_add_object(server->tray_bus, NULL,
			server->sc_sessions[slot].session_path, mutter_screencast_session_cb, &sc_pw_contexts[slot]);
		p_sd_bus_add_object(server->tray_bus, NULL,
			server->sc_sessions[slot].stream_path, mutter_screencast_stream_cb, &sc_pw_contexts[slot]);
		p_sd_bus_reply_method_return(m, "o", server->sc_sessions[slot].session_path);
		return 1;
	}
	return 0;
}

static void win_portal_start_on_output(struct wm_server *server, WinPortalSession *ps, const char *conn) {
	if (ps && conn && conn[0]) {
		snprintf(ps->selected_output, sizeof(ps->selected_output), "%s", conn);
	}
	if (!ps || !ps->pending_start_msg) return;
	struct wm_output *target = NULL, *o;
	wl_list_for_each(o, &server->outputs, link) {
		if (!conn || !conn[0] || (o->wlr_output->name && strcmp(o->wlr_output->name, conn) == 0)) {
			target = o;
			break;
		}
	}
	if (!target && !wl_list_empty(&server->outputs)) {
		target = wl_container_of(server->outputs.next, target, link);
	}
	if (!target || !ensure_pipewire_loaded(server)) {
		void *msg = ps->pending_start_msg;
		ps->pending_start_msg = NULL;
		win_portal_send_empty_reply(server, msg, 2);
		if (p_sd_bus_message_unref) p_sd_bus_message_unref(msg);
		return;
	}
	int slot = -1;
	for (int i = 0; i < 8; i++) {
		if (!server->sc_sessions[i].active) { slot = i; break; }
	}
	if (slot < 0) {
		void *msg = ps->pending_start_msg;
		ps->pending_start_msg = NULL;
		win_portal_send_empty_reply(server, msg, 2);
		if (p_sd_bus_message_unref) p_sd_bus_message_unref(msg);
		return;
	}
	uint32_t sid = ++server->sc_next_id;
	memset(&server->sc_sessions[slot], 0, sizeof(server->sc_sessions[slot]));
	server->sc_sessions[slot].active = true;
	server->sc_sessions[slot].id = sid;
	server->sc_sessions[slot].output = target;
	snprintf(server->sc_sessions[slot].session_path, sizeof(server->sc_sessions[slot].session_path),
	         "/org/gnome/Mutter/ScreenCast/Session/u%u", sid);
	snprintf(server->sc_sessions[slot].stream_path, sizeof(server->sc_sessions[slot].stream_path),
	         "/org/gnome/Mutter/ScreenCast/Stream/u%u", sid);
	snprintf(server->sc_sessions[slot].connector, sizeof(server->sc_sessions[slot].connector),
	         "%s", target->wlr_output->name ? target->wlr_output->name : "WL-1");
	server->sc_sessions[slot].w = target->wlr_output->width > 0 ? target->wlr_output->width : 1920;
	server->sc_sessions[slot].h = target->wlr_output->height > 0 ? target->wlr_output->height : 1080;
	sc_pw_contexts[slot].server = server;
	sc_pw_contexts[slot].slot = slot;
	ps->sc_slot = slot;
	server->sc_sessions[slot].started = true;
	p_pw_thread_loop_lock(server->pw_loop);
	void *props = p_pw_properties_new(
		"media.type", "Video",
		"media.category", "Capture",
		"media.role", "Screen",
		NULL);
	void *stream = p_pw_stream_new_simple(
		p_pw_thread_loop_get_loop(server->pw_loop),
		"win-screencast",
		props,
		&sc_pw_events,
		&sc_pw_contexts[slot]);
	if (stream) {
		server->sc_sessions[slot].pw_stream = stream;
		uint8_t fpod[256], bpod[256];
		spa_pod_build_format(fpod, server->sc_sessions[slot].w, server->sc_sessions[slot].h);
		spa_pod_build_buffers(bpod, server->sc_sessions[slot].w, server->sc_sessions[slot].h);
		const void *params[2] = { fpod, bpod };
		p_pw_stream_connect(stream, 1, 0xffffffffu, (1 << 2) | (1 << 3), params, 2);
	}
	p_pw_thread_loop_unlock(server->pw_loop);
	if (!stream) {
		sc_stop_session(server, slot);
		ps->sc_slot = -1;
		void *msg = ps->pending_start_msg;
		ps->pending_start_msg = NULL;
		win_portal_send_empty_reply(server, msg, 2);
		if (p_sd_bus_message_unref) p_sd_bus_message_unref(msg);
		return;
	}
	wlr_output_schedule_frame(target->wlr_output);
}

static int win_portal_picker_cb(int fd, uint32_t mask, void *data) {
	WinPortalSession *ps = data;
	struct wm_server *server = ps->server;
	ssize_t n = 0;
	if (mask & WL_EVENT_READABLE) {
		while (ps->picker_len + 1 < sizeof(ps->picker_buf)) {
			n = read(fd, ps->picker_buf + ps->picker_len, sizeof(ps->picker_buf) - 1 - ps->picker_len);
			if (n > 0) {
				ps->picker_len += (size_t)n;
				ps->picker_buf[ps->picker_len] = '\0';
			} else {
				break;
			}
		}
	}
	if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && !(mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR))) {
		return 0;
	}
	if (ps->picker_src) {
		wl_event_source_remove(ps->picker_src);
		ps->picker_src = NULL;
	}
	if (ps->picker_fd >= 0) {
		close(ps->picker_fd);
		ps->picker_fd = -1;
	}
	int status = 0;
	if (ps->picker_pid > 0) {
		waitpid(ps->picker_pid, &status, 0);
		ps->picker_pid = 0;
	}
	while (ps->picker_len > 0 &&
	       (ps->picker_buf[ps->picker_len - 1] == '\n' || ps->picker_buf[ps->picker_len - 1] == '\r')) {
		ps->picker_buf[--ps->picker_len] = '\0';
	}
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || ps->picker_len == 0) {
		if (ps->pending_start_msg) {
			void *msg = ps->pending_start_msg;
			ps->pending_start_msg = NULL;
			win_portal_send_empty_reply(server, msg, 1);
			if (p_sd_bus_message_unref) p_sd_bus_message_unref(msg);
		}
		return 0;
	}
	win_portal_start_on_output(server, ps, ps->picker_buf);
	return 0;
}

static void win_portal_cleanup_picker(WinPortalSession *ps) {
	if (!ps) return;
	if (ps->picker_src) {
		wl_event_source_remove(ps->picker_src);
		ps->picker_src = NULL;
	}
	if (ps->picker_fd >= 0) {
		close(ps->picker_fd);
		ps->picker_fd = -1;
	}
	if (ps->picker_pid > 0) {
		kill(ps->picker_pid, SIGTERM);
		waitpid(ps->picker_pid, NULL, WNOHANG);
		ps->picker_pid = 0;
	}
}

static void win_portal_launch_picker(struct wm_server *server, WinPortalSession *ps) {
	if (ps->restore_output[0] && win_portal_output_exists(server, ps->restore_output)) {
		win_portal_start_on_output(server, ps, ps->restore_output);
		return;
	}
	char names[16][128];
	int count = 0;
	struct wm_output *o;
	wl_list_for_each(o, &server->outputs, link) {
		if (count < 16 && o->wlr_output && o->wlr_output->name && o->wlr_output->name[0]) {
			snprintf(names[count], sizeof(names[count]), "%s", o->wlr_output->name);
			count++;
		}
	}
	if (count <= 1) {
		win_portal_start_on_output(server, ps, count == 1 ? names[0] : "");
		return;
	}
	int in_pipe[2], out_pipe[2];
	if (pipe(in_pipe) != 0) {
		win_portal_start_on_output(server, ps, names[0]);
		return;
	}
	if (pipe(out_pipe) != 0) {
		close(in_pipe[0]);
		close(in_pipe[1]);
		win_portal_start_on_output(server, ps, names[0]);
		return;
	}
	pid_t pid = fork();
	if (pid == 0) {
		struct sigaction dfl = {0};
		dfl.sa_handler = SIG_DFL;
		sigaction(SIGCHLD, &dfl, NULL);
		dup2(in_pipe[0], STDIN_FILENO);
		dup2(out_pipe[1], STDOUT_FILENO);
		close(in_pipe[0]);
		close(in_pipe[1]);
		close(out_pipe[0]);
		close(out_pipe[1]);
		execlp("fm", "fm", "--dmenu", "-p", "Select monitor", (char *)NULL);
		_exit(127);
	}
	close(in_pipe[0]);
	close(out_pipe[1]);
	if (pid < 0) {
		close(in_pipe[1]);
		close(out_pipe[0]);
		win_portal_start_on_output(server, ps, names[0]);
		return;
	}
	for (int i = 0; i < count; i++) {
		size_t len = strlen(names[i]);
		ssize_t w1 = write(in_pipe[1], names[i], len);
		ssize_t w2 = write(in_pipe[1], "\n", 1);
		(void)w1;
		(void)w2;
	}
	close(in_pipe[1]);
	int fl = fcntl(out_pipe[0], F_GETFL, 0);
	if (fl >= 0) fcntl(out_pipe[0], F_SETFL, fl | O_NONBLOCK | O_CLOEXEC);
	ps->picker_pid = pid;
	ps->picker_fd = out_pipe[0];
	ps->picker_len = 0;
	ps->picker_buf[0] = '\0';
	ps->picker_src = wl_event_loop_add_fd(
		wl_display_get_event_loop(server->wl_display),
		ps->picker_fd,
		WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR,
		win_portal_picker_cb,
		ps);
	if (!ps->picker_src) {
		win_portal_cleanup_picker(ps);
		win_portal_start_on_output(server, ps, names[0]);
	}
}

static void win_portal_append_u32_prop(void *reply, const char *name, uint32_t val) {
	p_sd_bus_message_open_container(reply, 'e', "sv");
	p_sd_bus_message_append_basic(reply, 's', name);
	p_sd_bus_message_open_container(reply, 'v', "u");
	p_sd_bus_message_append_basic(reply, 'u', &val);
	p_sd_bus_message_close_container(reply);
	p_sd_bus_message_close_container(reply);
}

static int win_portal_session_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.impl.portal.Session", "Close")) {
		const char *path = p_sd_bus_message_get_path ? p_sd_bus_message_get_path(m) : NULL;
		WinPortalSession *ps = win_portal_find(path);
		p_sd_bus_reply_method_return(m, "");
		if (ps) {
			win_portal_cleanup_picker(ps);
			if (ps->pending_start_msg) {
				void *pm = ps->pending_start_msg;
				ps->pending_start_msg = NULL;
				win_portal_send_empty_reply(server, pm, 1);
				if (p_sd_bus_message_unref) p_sd_bus_message_unref(pm);
			}
			if (ps->sc_slot >= 0) {
				sc_stop_session(server, ps->sc_slot);
				ps->sc_slot = -1;
			}
			if (p_sd_bus_emit_signal) {
				p_sd_bus_emit_signal(server->tray_bus, ps->session_handle,
				                     "org.freedesktop.impl.portal.Session", "Closed", "");
				if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
			}
			memset(ps, 0, sizeof(*ps));
			ps->sc_slot = -1;
			ps->picker_fd = -1;
		}
		return 1;
	}
	return 0;
}

typedef struct {
	bool active;
	struct wm_server *server;
	void *pending_msg;
	pid_t pid;
	int fd;
	struct wl_event_source *src;
	char out_path[640];
} WinPortalScreenshotReq;

static WinPortalScreenshotReq win_portal_ss_reqs[8];

static void win_portal_path_to_file_uri(const char *path, char *out, size_t out_sz) {
	static const char hex[] = "0123456789ABCDEF";
	size_t o = 0;
	const char *pfx = "file://";
	while (*pfx && o + 1 < out_sz) out[o++] = *pfx++;
	for (const unsigned char *p = (const unsigned char *)path; *p && o + 4 < out_sz; p++) {
		unsigned char c = *p;
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
		    c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
			out[o++] = (char)c;
		} else {
			out[o++] = '%';
			out[o++] = hex[(c >> 4) & 0xF];
			out[o++] = hex[c & 0xF];
		}
	}
	out[o] = '\0';
}

static void win_portal_send_screenshot_reply(struct wm_server *server, void *m, uint32_t code, const char *uri) {
	void *reply = NULL;
	if (p_sd_bus_message_new_method_return(m, &reply) < 0 || !reply) return;
	p_sd_bus_message_append_basic(reply, 'u', &code);
	p_sd_bus_message_open_container(reply, 'a', "{sv}");
	if (code == 0 && uri && uri[0]) {
		p_sd_bus_message_open_container(reply, 'e', "sv");
		p_sd_bus_message_append_basic(reply, 's', "uri");
		p_sd_bus_message_open_container(reply, 'v', "s");
		p_sd_bus_message_append_basic(reply, 's', uri);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_message_close_container(reply);
	}
	p_sd_bus_message_close_container(reply);
	p_sd_bus_send(server->tray_bus, reply, NULL);
	if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
	p_sd_bus_message_unref(reply);
}

static int win_portal_ss_cb(int fd, uint32_t mask, void *data) {
	WinPortalScreenshotReq *req = data;
	char tmp[128];
	ssize_t n;
	bool eof = false;
	while ((n = read(fd, tmp, sizeof(tmp))) > 0) {}
	if (n == 0 || (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR))) eof = true;
	if (!eof) return 0;
	int st = 0;
	bool ok = false;
	if (req->pid > 0) {
		pid_t w = waitpid(req->pid, &st, 0);
		if (w > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0) ok = true;
		req->pid = 0;
	}
	struct wm_server *server = req->server;
	void *msg = req->pending_msg;
	req->pending_msg = NULL;
	if (req->src) {
		wl_event_source_remove(req->src);
		req->src = NULL;
	}
	if (req->fd >= 0) {
		close(req->fd);
		req->fd = -1;
	}
	if (msg) {
		if (ok && access(req->out_path, R_OK) == 0) {
			char uri[2048];
			win_portal_path_to_file_uri(req->out_path, uri, sizeof(uri));
			win_portal_send_screenshot_reply(server, msg, 0, uri);
		} else {
			win_portal_send_screenshot_reply(server, msg, 2, NULL);
		}
		if (p_sd_bus_message_unref) p_sd_bus_message_unref(msg);
	}
	req->active = false;
	req->out_path[0] = '\0';
	return 0;
}

static void win_portal_launch_screenshot(struct wm_server *server, void *m) {
	WinPortalScreenshotReq *req = NULL;
	for (int i = 0; i < 8; i++) {
		if (!win_portal_ss_reqs[i].active) {
			req = &win_portal_ss_reqs[i];
			break;
		}
	}
	if (!req || !p_sd_bus_message_ref) {
		win_portal_send_screenshot_reply(server, m, 2, NULL);
		return;
	}
	const char *home = getenv("HOME");
	if (!home || !home[0]) {
		win_portal_send_screenshot_reply(server, m, 2, NULL);
		return;
	}
	char dir1[512], dir2[512];
	snprintf(dir1, sizeof(dir1), "%s/Pictures", home);
	snprintf(dir2, sizeof(dir2), "%s/Pictures/Screenshots", home);
	mkdir(dir1, 0755);
	mkdir(dir2, 0755);
	time_t now_t = time(NULL);
	struct tm tm_now;
	localtime_r(&now_t, &tm_now);
	char ts[64];
	strftime(ts, sizeof(ts), "%Y-%m-%d_%H-%M-%S", &tm_now);
	char out_path[640];
	snprintf(out_path, sizeof(out_path), "%s/sc-portal-%s-%d.png", dir2, ts, (int)(req - win_portal_ss_reqs));
	int pfd[2];
	if (pipe(pfd) != 0) {
		win_portal_send_screenshot_reply(server, m, 2, NULL);
		return;
	}
	pid_t pid = fork();
	if (pid == 0) {
		struct sigaction dfl = {0};
		dfl.sa_handler = SIG_DFL;
		sigaction(SIGCHLD, &dfl, NULL);
		close(pfd[0]);
		int devnull = open("/dev/null", O_RDWR);
		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDOUT_FILENO);
			dup2(devnull, STDERR_FILENO);
			if (devnull > 2) close(devnull);
		}
		execlp("grim", "grim", out_path, (char *)NULL);
		_exit(127);
	}
	close(pfd[1]);
	if (pid < 0) {
		close(pfd[0]);
		win_portal_send_screenshot_reply(server, m, 2, NULL);
		return;
	}
	int fl = fcntl(pfd[0], F_GETFL, 0);
	if (fl >= 0) fcntl(pfd[0], F_SETFL, fl | O_NONBLOCK | O_CLOEXEC);
	memset(req, 0, sizeof(*req));
	req->active = true;
	req->server = server;
	req->pending_msg = p_sd_bus_message_ref(m);
	req->pid = pid;
	req->fd = pfd[0];
	snprintf(req->out_path, sizeof(req->out_path), "%s", out_path);
	req->src = wl_event_loop_add_fd(
		wl_display_get_event_loop(server->wl_display),
		req->fd,
		WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR,
		win_portal_ss_cb,
		req);
	if (!req->src) {
		if (req->pending_msg) {
			p_sd_bus_message_unref(req->pending_msg);
			req->pending_msg = NULL;
		}
		close(req->fd);
		req->fd = -1;
		kill(req->pid, SIGTERM);
		waitpid(req->pid, NULL, 0);
		req->pid = 0;
		req->active = false;
		win_portal_send_screenshot_reply(server, m, 2, NULL);
	}
}

static int win_portal_screencast_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "GetAll")) {
		const char *iface = NULL;
		p_sd_bus_message_read_basic(m, 's', &iface);
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		p_sd_bus_message_open_container(reply, 'a', "{sv}");
		if (iface && strcmp(iface, "org.freedesktop.impl.portal.Screenshot") == 0) {
			win_portal_append_u32_prop(reply, "version", 2);
		} else {
			win_portal_append_u32_prop(reply, "AvailableSourceTypes", 1);
			win_portal_append_u32_prop(reply, "AvailableCursorModes", 3);
			win_portal_append_u32_prop(reply, "version", 4);
		}
		p_sd_bus_message_close_container(reply);
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "Get")) {
		const char *iface = NULL, *prop = NULL;
		p_sd_bus_message_read_basic(m, 's', &iface);
		p_sd_bus_message_read_basic(m, 's', &prop);
		uint32_t val = 0;
		if (iface && strcmp(iface, "org.freedesktop.impl.portal.Screenshot") == 0) {
			if (prop && strcmp(prop, "version") == 0) val = 2;
		} else {
			if (prop && strcmp(prop, "AvailableSourceTypes") == 0) val = 1;
			else if (prop && strcmp(prop, "AvailableCursorModes") == 0) val = 3;
			else if (prop && strcmp(prop, "version") == 0) val = 4;
		}
		void *reply = NULL;
		p_sd_bus_message_new_method_return(m, &reply);
		p_sd_bus_message_open_container(reply, 'v', "u");
		p_sd_bus_message_append_basic(reply, 'u', &val);
		p_sd_bus_message_close_container(reply);
		p_sd_bus_send(server->tray_bus, reply, NULL);
		p_sd_bus_message_unref(reply);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.impl.portal.Screenshot", "Screenshot")) {
		const char *handle = NULL, *app_id = NULL, *parent = NULL;
		p_sd_bus_message_read_basic(m, 'o', &handle);
		p_sd_bus_message_read_basic(m, 's', &app_id);
		p_sd_bus_message_read_basic(m, 's', &parent);
		if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "a{sv}");
		win_portal_launch_screenshot(server, m);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.impl.portal.Screenshot", "PickColor")) {
		win_portal_send_screenshot_reply(server, m, 2, NULL);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.impl.portal.ScreenCast", "CreateSession")) {
		const char *handle = NULL, *sess_handle = NULL, *app_id = NULL;
		p_sd_bus_message_read_basic(m, 'o', &handle);
		p_sd_bus_message_read_basic(m, 'o', &sess_handle);
		p_sd_bus_message_read_basic(m, 's', &app_id);
		if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "a{sv}");
		if (sess_handle && sess_handle[0]) win_portal_alloc(server, sess_handle);
		win_portal_send_empty_reply(server, m, 0);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.impl.portal.ScreenCast", "SelectSources")) {
		const char *handle = NULL, *sess_handle = NULL, *app_id = NULL;
		p_sd_bus_message_read_basic(m, 'o', &handle);
		p_sd_bus_message_read_basic(m, 'o', &sess_handle);
		p_sd_bus_message_read_basic(m, 's', &app_id);
		WinPortalSession *ps = (sess_handle && sess_handle[0]) ? win_portal_alloc(server, sess_handle) : NULL;
		if (ps && app_id && app_id[0]) {
			snprintf(ps->app_id, sizeof(ps->app_id), "%s", app_id);
		}
		if (p_sd_bus_message_enter_container && p_sd_bus_message_exit_container &&
		    p_sd_bus_message_enter_container(m, 'a', "{sv}") >= 0) {
			while (p_sd_bus_message_enter_container(m, 'e', "sv") > 0) {
				const char *opt = NULL;
				if (p_sd_bus_message_read_basic(m, 's', &opt) > 0 && opt && ps) {
					if (strcmp(opt, "persist_mode") == 0) {
						if (p_sd_bus_message_enter_container(m, 'v', "u") >= 0) {
							uint32_t pm = 0;
							if (p_sd_bus_message_read_basic(m, 'u', &pm) > 0) ps->persist_mode = pm;
							p_sd_bus_message_exit_container(m);
						} else if (p_sd_bus_message_skip) {
							p_sd_bus_message_skip(m, "v");
						}
					} else if (strcmp(opt, "restore_data") == 0) {
						if (p_sd_bus_message_enter_container(m, 'v', "(suv)") >= 0) {
							if (p_sd_bus_message_enter_container(m, 'r', "suv") >= 0) {
								const char *vendor = NULL;
								uint32_t ver = 0;
								p_sd_bus_message_read_basic(m, 's', &vendor);
								p_sd_bus_message_read_basic(m, 'u', &ver);
								if (vendor && strcmp(vendor, "WIN") == 0 &&
								    p_sd_bus_message_enter_container(m, 'v', "s") >= 0) {
									const char *rname = NULL;
									if (p_sd_bus_message_read_basic(m, 's', &rname) > 0 && rname && rname[0]) {
										snprintf(ps->restore_output, sizeof(ps->restore_output), "%s", rname);
									}
									p_sd_bus_message_exit_container(m);
								} else if (p_sd_bus_message_skip) {
									p_sd_bus_message_skip(m, "v");
								}
								p_sd_bus_message_exit_container(m);
							}
							p_sd_bus_message_exit_container(m);
						} else if (p_sd_bus_message_skip) {
							p_sd_bus_message_skip(m, "v");
						}
					} else if (p_sd_bus_message_skip) {
						p_sd_bus_message_skip(m, "v");
					}
				} else if (p_sd_bus_message_skip) {
					p_sd_bus_message_skip(m, "v");
				}
				p_sd_bus_message_exit_container(m);
			}
			p_sd_bus_message_exit_container(m);
		} else if (p_sd_bus_message_skip) {
			p_sd_bus_message_skip(m, "a{sv}");
		}
		win_portal_send_empty_reply(server, m, 0);
		return 1;
	}
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.impl.portal.ScreenCast", "Start")) {
		const char *handle = NULL, *sess_handle = NULL, *app_id = NULL, *parent = NULL;
		p_sd_bus_message_read_basic(m, 'o', &handle);
		p_sd_bus_message_read_basic(m, 'o', &sess_handle);
		p_sd_bus_message_read_basic(m, 's', &app_id);
		p_sd_bus_message_read_basic(m, 's', &parent);
		if (p_sd_bus_message_skip) p_sd_bus_message_skip(m, "a{sv}");
		WinPortalSession *ps = win_portal_alloc(server, sess_handle ? sess_handle : "");
		if (ps && !ps->app_id[0] && app_id && app_id[0]) {
			snprintf(ps->app_id, sizeof(ps->app_id), "%s", app_id);
		}
		if (!ps || !p_sd_bus_message_ref) {
			win_portal_send_empty_reply(server, m, 2);
			return 1;
		}
		win_portal_cleanup_picker(ps);
		if (ps->pending_start_msg) {
			p_sd_bus_message_unref(ps->pending_start_msg);
			ps->pending_start_msg = NULL;
		}
		ps->pending_start_msg = p_sd_bus_message_ref(m);
		win_portal_launch_picker(server, ps);
		return 1;
	}
	return 0;
}

static void filemanager1_launch_uri(struct wm_server *server, const char *uri, bool parent_if_file) {
	if (!uri || !uri[0]) return;
	char decoded[1024];
	if (strncmp(uri, "file://", 7) == 0) {
		const char *p = uri + 7;
		if (strncmp(p, "localhost/", 10) == 0) p += 9;
		if (p[0] != '/') return;
		desktop_url_decode(p, decoded, sizeof(decoded));
	} else if (uri[0] == '/') {
		snprintf(decoded, sizeof(decoded), "%s", uri);
	} else {
		return;
	}
	size_t len = strlen(decoded);
	while (len > 1 && decoded[len - 1] == '/') {
		decoded[--len] = '\0';
	}
	if (parent_if_file) {
		struct stat st;
		if (stat(decoded, &st) != 0 || !S_ISDIR(st.st_mode)) {
			char *slash = strrchr(decoded, '/');
			if (slash) {
				if (slash == decoded) decoded[1] = '\0';
				else *slash = '\0';
			}
		}
	}
	char escaped[1200];
	desktop_shell_escape(decoded, escaped, sizeof(escaped));
	char cmd[1280];
	snprintf(cmd, sizeof(cmd), "fm '%s'", escaped);
	spawn_command_async(server, cmd);
}

static int filemanager1_dbus_cb(void *m, void *userdata, void *ret_error) {
	(void)ret_error;
	struct wm_server *server = userdata;
	if (p_sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect")) {
		static const char *xml =
			"<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\" "
			"\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">"
			"<node><interface name=\"org.freedesktop.FileManager1\">"
			"<method name=\"ShowFolders\">"
			"<arg name=\"URIs\" type=\"as\" direction=\"in\"/>"
			"<arg name=\"StartupId\" type=\"s\" direction=\"in\"/>"
			"</method>"
			"<method name=\"ShowItems\">"
			"<arg name=\"URIs\" type=\"as\" direction=\"in\"/>"
			"<arg name=\"StartupId\" type=\"s\" direction=\"in\"/>"
			"</method>"
			"<method name=\"ShowItemProperties\">"
			"<arg name=\"URIs\" type=\"as\" direction=\"in\"/>"
			"<arg name=\"StartupId\" type=\"s\" direction=\"in\"/>"
			"</method>"
			"</interface></node>";
		p_sd_bus_reply_method_return(m, "s", xml);
		return 1;
	}
	int is_folders = p_sd_bus_message_is_method_call(m, "org.freedesktop.FileManager1", "ShowFolders");
	int is_items = p_sd_bus_message_is_method_call(m, "org.freedesktop.FileManager1", "ShowItems");
	int is_props = p_sd_bus_message_is_method_call(m, "org.freedesktop.FileManager1", "ShowItemProperties");
	if (is_folders || is_items || is_props) {
		bool opened = false;
		if (p_sd_bus_message_enter_container && p_sd_bus_message_read_basic &&
		    p_sd_bus_message_exit_container) {
			if (p_sd_bus_message_enter_container(m, 'a', "s") > 0) {
				const char *uri = NULL;
				while (p_sd_bus_message_read_basic(m, 's', &uri) > 0) {
					if (uri && uri[0]) {
						filemanager1_launch_uri(server, uri, !is_folders);
						opened = true;
					}
				}
				p_sd_bus_message_exit_container(m);
			}
		}
		if (!opened) {
			const char *hm = getenv("HOME");
			if (hm && hm[0]) filemanager1_launch_uri(server, hm, false);
		}
		p_sd_bus_reply_method_return(m, "");
		return 1;
	}
	return 0;
}

static void init_tray_watcher(struct wm_server *server) {
	void *dl = dlopen("libelogind.so.0", RTLD_LAZY);
	if (!dl) dl = dlopen("libsystemd.so.0", RTLD_LAZY);
	if (!dl) {
		wlr_log(WLR_ERROR, "Tray disabled: failed to dlopen libelogind/libsystemd (%s)", dlerror());
		return;
	}
	p_sd_bus_open_user = dlsym(dl, "sd_bus_open_user");
	p_sd_bus_unref = dlsym(dl, "sd_bus_unref");
	p_sd_bus_request_name = dlsym(dl, "sd_bus_request_name");
	p_sd_bus_add_object = dlsym(dl, "sd_bus_add_object");
	p_sd_bus_add_fallback = dlsym(dl, "sd_bus_add_fallback");
	p_sd_bus_message_get_path = dlsym(dl, "sd_bus_message_get_path");
	p_sd_bus_add_match = dlsym(dl, "sd_bus_add_match");
	p_sd_bus_get_fd = dlsym(dl, "sd_bus_get_fd");
	p_sd_bus_process = dlsym(dl, "sd_bus_process");
	p_sd_bus_flush = dlsym(dl, "sd_bus_flush");
	p_sd_bus_call_method_async = dlsym(dl, "sd_bus_call_method_async");
	p_sd_bus_reply_method_return = dlsym(dl, "sd_bus_reply_method_return");
	p_sd_bus_emit_signal = dlsym(dl, "sd_bus_emit_signal");
	p_sd_bus_message_is_method_call = dlsym(dl, "sd_bus_message_is_method_call");
	p_sd_bus_message_is_signal = dlsym(dl, "sd_bus_message_is_signal");
	p_sd_bus_message_get_sender = dlsym(dl, "sd_bus_message_get_sender");
	p_sd_bus_message_read_basic = dlsym(dl, "sd_bus_message_read_basic");
	p_sd_bus_message_enter_container = dlsym(dl, "sd_bus_message_enter_container");
	p_sd_bus_message_exit_container = dlsym(dl, "sd_bus_message_exit_container");
	p_sd_bus_message_read_array = dlsym(dl, "sd_bus_message_read_array");
	p_sd_bus_message_skip = dlsym(dl, "sd_bus_message_skip");
	p_sd_bus_message_new_method_return = dlsym(dl, "sd_bus_message_new_method_return");
	p_sd_bus_message_append_basic = dlsym(dl, "sd_bus_message_append_basic");
	p_sd_bus_message_open_container = dlsym(dl, "sd_bus_message_open_container");
	p_sd_bus_message_close_container = dlsym(dl, "sd_bus_message_close_container");
	p_sd_bus_send = dlsym(dl, "sd_bus_send");
	p_sd_bus_message_unref = dlsym(dl, "sd_bus_message_unref");
	p_sd_bus_message_ref = dlsym(dl, "sd_bus_message_ref");
	p_sd_bus_open_system = dlsym(dl, "sd_bus_open_system");
	p_sd_bus_reply_method_errorf = dlsym(dl, "sd_bus_reply_method_errorf");
	p_sd_pid_get_session = dlsym(dl, "sd_pid_get_session");
	if (!p_sd_bus_open_user || !p_sd_bus_request_name || !p_sd_bus_add_object ||
	    !p_sd_bus_get_fd || !p_sd_bus_process || !p_sd_bus_call_method_async) {
		dlclose(dl);
		return;
	}
	void *bus = NULL;
	int ob = p_sd_bus_open_user(&bus);
	if (ob < 0 || !bus) {
		wlr_log(WLR_ERROR, "Tray disabled: sd_bus_open_user failed (%d)", ob);
		dlclose(dl);
		return;
	}
	server->sdbus_dl = dl;
	server->tray_bus = bus;
	p_sd_bus_add_object(bus, NULL, "/StatusNotifierWatcher", sni_watcher_cb, server);
	int rname = p_sd_bus_request_name(bus, "org.kde.StatusNotifierWatcher", 0);
	wlr_log(WLR_INFO, "SNI StatusNotifierWatcher request_name=%d", rname);
	char host_name[64];
	snprintf(host_name, sizeof(host_name), "org.kde.StatusNotifierHost-%d", (int)getpid());
	p_sd_bus_request_name(bus, host_name, 0);
	if (p_sd_bus_add_match) {
		p_sd_bus_add_match(bus, NULL,
			"type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged'",
			sni_name_owner_cb, server);
		p_sd_bus_add_match(bus, NULL,
			"type='signal',interface='org.kde.StatusNotifierWatcher'",
			sni_item_signal_cb, server);
	}
	if (rname < 0) {

		p_sd_bus_call_method_async(bus, NULL,
			"org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
			"org.kde.StatusNotifierWatcher", "RegisterStatusNotifierHost",
			NULL, NULL, "s", host_name);
		p_sd_bus_call_method_async(bus, NULL,
			"org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
			"org.freedesktop.DBus.Properties", "Get",
			sni_registered_items_cb, server, "ss",
			"org.kde.StatusNotifierWatcher", "RegisteredStatusNotifierItems");
	} else {
		p_sd_bus_call_method_async(bus, NULL,
			"org.freedesktop.DBus", "/org/freedesktop/DBus",
			"org.freedesktop.DBus", "ListNames",
			sni_list_names_cb, server, "");
	}
	p_sd_bus_add_object(bus, NULL, "/org/freedesktop/Notifications", notif_dbus_cb, server);
	int nret = p_sd_bus_request_name(bus, "org.freedesktop.Notifications", 3);
	wlr_log(WLR_INFO, "org.freedesktop.Notifications request_name=%d", nret);
	p_sd_bus_add_object(bus, NULL, "/org/gnome/Mutter/DisplayConfig", mutter_display_config_cb, server);
	p_sd_bus_request_name(bus, "org.gnome.Mutter.DisplayConfig", 0);
	p_sd_bus_add_object(bus, NULL, "/org/gnome/Mutter/ScreenCast", mutter_screencast_cb, server);
	p_sd_bus_request_name(bus, "org.gnome.Mutter.ScreenCast", 0);
	p_sd_bus_add_object(bus, NULL, "/org/freedesktop/FileManager1", filemanager1_dbus_cb, server);
	int fmret = p_sd_bus_request_name(bus, "org.freedesktop.FileManager1", 3);
	wlr_log(WLR_INFO, "org.freedesktop.FileManager1 request_name=%d", fmret);
	p_sd_bus_add_object(bus, NULL, "/org/freedesktop/portal/desktop", win_portal_screencast_cb, server);
	if (p_sd_bus_add_fallback) {
		p_sd_bus_add_fallback(bus, NULL, "/org/freedesktop/portal/desktop/session", win_portal_session_cb, server);
	}
	int pscret = p_sd_bus_request_name(bus, "org.freedesktop.impl.portal.desktop.win", 3);
	wlr_log(WLR_INFO, "org.freedesktop.impl.portal.desktop.win request_name=%d", pscret);
	server->sc_notify_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
	if (server->sc_notify_fd >= 0) {
		server->sc_notify_source = wl_event_loop_add_fd(
			wl_display_get_event_loop(server->wl_display),
			server->sc_notify_fd, WL_EVENT_READABLE, handle_sc_notify, server);
	}
	int fd = p_sd_bus_get_fd(bus);
	if (fd >= 0) {
		server->tray_source = wl_event_loop_add_fd(
			wl_display_get_event_loop(server->wl_display),
			fd, WL_EVENT_READABLE, handle_tray_dbus_fd, server);
	}
	while (p_sd_bus_process(bus, NULL) > 0) {}
	if (p_sd_bus_flush) p_sd_bus_flush(bus);
	init_polkit_agent(server);
}

static void detect_cursor_theme(char *theme_out, size_t theme_sz, int *size_out) {
	snprintf(theme_out, theme_sz, "Breeze_Light");
	*size_out = 26;
	const char *env_t = getenv("XCURSOR_THEME");
	const char *env_s = getenv("XCURSOR_SIZE");
	if (env_t && env_t[0]) {
		snprintf(theme_out, theme_sz, "%s", env_t);
	} else {
		const char *home = getenv("HOME");
		char p1[512] = "", p2[512] = "";
		if (home && home[0]) {
			snprintf(p1, sizeof(p1), "%s/.icons/default/index.theme", home);
			snprintf(p2, sizeof(p2), "%s/.local/share/icons/default/index.theme", home);
		}
		const char *paths[] = { p1, p2, "/usr/share/icons/default/index.theme" };
		bool found = false;
		for (size_t i = 0; i < 3; i++) {
			if (!paths[i][0]) continue;
			FILE *f = fopen(paths[i], "r");
			if (!f) continue;
			char line[256];
			while (fgets(line, sizeof(line), f)) {
				char *p = trim_str(line);
				if (strncasecmp(p, "Inherits=", 9) == 0) {
					char *val = trim_str(p + 9);
					char *comma = strchr(val, ',');
					if (comma) *comma = '\0';
					val = trim_str(val);
					if (val[0] && strcasecmp(val, "hicolor") != 0) {
						snprintf(theme_out, theme_sz, "%s", val);
						found = true;
					}
				} else if (strncasecmp(p, "Size=", 5) == 0) {
					int sz = atoi(trim_str(p + 5));
					if (sz >= 8 && sz <= 128) *size_out = sz;
				}
			}
			fclose(f);
			if (found) break;
		}
		if (!found && home && home[0]) {
			char g3[512], g4[512];
			snprintf(g3, sizeof(g3), "%s/.config/gtk-3.0/settings.ini", home);
			snprintf(g4, sizeof(g4), "%s/.config/gtk-4.0/settings.ini", home);
			const char *gpaths[] = { g3, g4 };
			for (size_t i = 0; i < 2; i++) {
				FILE *f = fopen(gpaths[i], "r");
				if (!f) continue;
				char line[256];
				while (fgets(line, sizeof(line), f)) {
					char *p = trim_str(line);
					if (strncasecmp(p, "gtk-cursor-theme-name", 21) == 0) {
						char *eq = strchr(p, '=');
						if (eq) {
							char *val = trim_str(eq + 1);
							if (val[0]) { snprintf(theme_out, theme_sz, "%s", val); found = true; }
						}
					} else if (strncasecmp(p, "gtk-cursor-theme-size", 21) == 0) {
						char *eq = strchr(p, '=');
						if (eq) {
							int sz = atoi(trim_str(eq + 1));
							if (sz >= 8 && sz <= 128) *size_out = sz;
						}
					}
				}
				fclose(f);
				if (found) break;
			}
		}
	}
	if (env_s && env_s[0]) {
		int sz = atoi(env_s);
		if (sz >= 8 && sz <= 128) *size_out = sz;
	}
}

static void start_xwayland_satellite(struct wm_server *server) {
	char disp[16] = "";
	for (int n = 0; n < 32; n++) {
		char xs[64], xl[64];
		snprintf(xs, sizeof(xs), "/tmp/.X11-unix/X%d", n);
		snprintf(xl, sizeof(xl), "/tmp/.X%d-lock", n);
		if (access(xs, F_OK) != 0 && access(xl, F_OK) != 0) {
			snprintf(disp, sizeof(disp), ":%d", n);
			break;
		}
	}
	if (!disp[0]) return;
	pid_t pid = fork();
	if (pid == 0) {
		setpriority(PRIO_PROCESS, 0, 0);
		struct sigaction dfl = {0};
		dfl.sa_handler = SIG_DFL;
		sigaction(SIGCHLD, &dfl, NULL);
		setsid();
		execlp("xwayland-satellite", "xwayland-satellite", disp, (char *)NULL);
		_exit(127);
	}
	if (pid > 0) {
		server->xwayland_pid = pid;
		setenv("DISPLAY", disp, 1);
		char xs[64];
		snprintf(xs, sizeof(xs), "/tmp/.X11-unix/X%s", disp + 1);
		for (int w = 0; w < 20; w++) {
			if (access(xs, F_OK) == 0) break;
			usleep(20000);
		}
		const char *ct = getenv("XCURSOR_THEME");
		const char *cs = getenv("XCURSOR_SIZE");
		char xrcmd[640];
		snprintf(xrcmd, sizeof(xrcmd),
			"for i in 1 2 3 4 5 6; do xhost +SI:localuser:root 2>/dev/null && break; sleep 0.2; done; "
			"printf 'Xcursor.theme: %s\\nXcursor.size: %s\\n' | xrdb -merge 2>/dev/null || true",
			(ct && ct[0]) ? ct : "Breeze_Light", (cs && cs[0]) ? cs : "26");
		spawn_command_async(server, xrcmd);
		wlr_log(WLR_INFO, "Started xwayland-satellite on DISPLAY=%s (pid=%d)", disp, (int)pid);
	}
}

static void server_cursor_button(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, cursor_button);
	struct wlr_pointer_button_event *event = data;
	server->user_pointer_active = true;
	if (server->lock_active || server->lock_closing) return;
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
	if (server->color_picker_mode) {
		if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
			double cur_x = server->cursor->x;
			double cur_y = server->cursor->y;
			int px_x = (int)floor(cur_x);
			int px_y = (int)floor(cur_y);
			server->color_picker_mode = false;
			if (event->button == BTN_LEFT) {
				struct wlr_output *hit_out = wlr_output_layout_output_at(
					server->output_layout, cur_x, cur_y
				);
				struct wm_output *target_out = NULL;
				struct wm_output *o;
				wl_list_for_each(o, &server->outputs, link) {
					o->cp_pick_pending = false;
					if (o->wlr_output && o->wlr_output->enabled && o->wlr_output == hit_out) {
						target_out = o;
					}
				}
				if (target_out) {
					server->cp_pick_x = px_x;
					server->cp_pick_y = px_y;
					server->cp_capturing = true;
					server->ss_cursor_hidden = true;
					target_out->cp_pick_pending = true;
					wlr_cursor_unset_image(server->cursor);
					if (!server->cp_timer) {
						server->cp_timer = wl_event_loop_add_timer(
							wl_display_get_event_loop(server->wl_display),
							cp_timeout_cb, server
						);
					}
					if (server->cp_timer) {
						wl_event_source_timer_update(server->cp_timer, 250);
					}
					wlr_output_schedule_frame(target_out->wlr_output);
				} else {
					restore_cursor_after_screenshot(server);
					push_wm_notification(server, "Color Picker", "No output under cursor");
				}
			} else {
				restore_cursor_after_screenshot(server);
			}
		}
		return;
	}
	if (server->pk_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->pk_x && mx < server->pk_x + server->pk_w &&
		    my >= server->pk_y && my < server->pk_y + server->pk_h) {
			int lx = mx - server->pk_x;
			int ly = my - server->pk_y;
			if (ly >= 174 && ly < 206) {
				if (lx >= 18 && lx < 128) cancel_polkit_auth(server);
				else if (lx >= server->pk_w - 186 && lx < server->pk_w - 18) submit_polkit_auth(server);
			}
			return;
		}
		return;
	}
	if (server->pm_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->pm_x && mx < server->pm_x + server->pm_w &&
		    my >= server->pm_y && my < server->pm_y + server->pm_h) {
			if (mx >= server->pm_x + 12 && mx < server->pm_x + server->pm_w - 12 &&
			    my >= server->pm_y + 44 && my < server->pm_y + 44 + 3 * 42) {
				int row = (my - (server->pm_y + 44)) / 42;
				if (row >= 0 && row < 3) execute_power_menu_choice(server, row);
			}
			return;
		}
		hide_power_menu(server);
		return;
	}
	if (server->wifi_pw_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->wifi_pw_x && mx < server->wifi_pw_x + server->wifi_pw_w &&
		    my >= server->wifi_pw_y && my < server->wifi_pw_y + server->wifi_pw_h) {
			int lx = mx - server->wifi_pw_x;
			int ly = my - server->wifi_pw_y;
			if (ly >= 102 && ly < 134) {
				if (lx >= 16 && lx < 116) hide_wifi_pw_modal(server);
				else if (lx >= server->wifi_pw_w - 126 && lx < server->wifi_pw_w - 16) submit_wifi_pw(server);
			}
			return;
		}
		hide_wifi_pw_modal(server);
	}
	if (server->vol_drag_row >= 0 && event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		server->vol_drag_row = -1;
		return;
	}
	if (server->cc_scroll_drag != 0 && event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		server->cc_scroll_drag = 0;
		if (server->cc_active) render_control_center_ui(server);
		return;
	}
	if (server->vol_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->vol_x && mx < server->vol_x + server->vol_w &&
		    my >= server->vol_y && my < server->vol_y + server->vol_h) {
			int lx = mx - server->vol_x;
			int ly = my - server->vol_y;
			pthread_mutex_lock(&server->cc_mutex);
			int sc = server->vol_stream_count;
			pthread_mutex_unlock(&server->cc_mutex);
			int row_cnt = 2 + sc;
			for (int r = 0; r < row_cnt; r++) {
				int ry = 42 + r * 46;
				if (ly >= ry - 4 && ly < ry + 20 && lx >= server->vol_w - 44 && lx < server->vol_w - 14) {
					toggle_mixer_row_mute(server, r);
					return;
				}
				int sy = ry + 24;
				if (ly >= sy - 8 && ly <= sy + 16 && lx >= 12 && lx <= server->vol_w - 12) {
					server->vol_drag_row = r;
					int sw = server->vol_w - 32;
					int pct = sw > 0 ? ((lx - 16) * 100) / sw : 0;
					apply_mixer_row_volume(server, r, pct);
					return;
				}
			}
			pthread_mutex_lock(&server->cc_mutex);
			int oc = server->vol_out_count;
			pthread_mutex_unlock(&server->cc_mutex);
			int apps_h = (sc > 0 ? sc * 46 : 26);
			int out_y0 = 138 + apps_h + 6;
			for (int i = 0; i < oc; i++) {
				int dy = out_y0 + 22 + i * 32;
				if (ly >= dy && ly < dy + 22 && lx >= 14 && lx < server->vol_w - 14) {
					select_mixer_output_device(server, i);
					return;
				}
			}
			return;
		}
		hide_volume_panel(server);
		return;
	}
	if (server->min_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->min_x && mx < server->min_x + server->min_w &&
		    my >= server->min_y && my < server->min_y + server->min_h) {
			int row = (my - (server->min_y + 42)) / 34;
			struct wm_toplevel *items[16];
			int cnt = collect_minimized_toplevels(server, items, 16);
			int show_cnt = cnt > 8 ? 8 : cnt;
			if (row >= 0 && row < show_cnt) {
				struct wm_toplevel *target = items[row];
				if (event->button == BTN_RIGHT) {
					close_toplevel_animated(target);
					render_minimized_menu_ui(server);
				} else {
					hide_minimized_menu(server);
					struct wm_output *tout = output_for_toplevel(target);
					if (tout && target->workspace != tout->active_ws) switch_workspace(server, tout, target->workspace);
					focus_toplevel(target);
				}
			}
			return;
		}
		hide_minimized_menu(server);
		return;
	}
	if (server->sys_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->sys_x && mx < server->sys_x + server->sys_w &&
		    my >= server->sys_y && my < server->sys_y + server->sys_h) {
			return;
		}
		hide_sys_panel(server);
		return;
	}
	if (server->cal_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->cal_x && mx < server->cal_x + server->cal_w &&
		    my >= server->cal_y && my < server->cal_y + server->cal_h) {
			int lx = mx - server->cal_x;
			int ly = my - server->cal_y;
			if (ly >= 11 && ly < 43) {
				if (lx >= 12 && lx < 50) {
					server->cal_month--;
					if (server->cal_month < 1) { server->cal_month = 12; server->cal_year--; }
					render_calendar_panel_ui(server);
				} else if (lx >= server->cal_w - 50 && lx < server->cal_w - 12) {
					server->cal_month++;
					if (server->cal_month > 12) { server->cal_month = 1; server->cal_year++; }
					render_calendar_panel_ui(server);
				} else {
					time_t now = time(NULL);
					struct tm tm_now;
					localtime_r(&now, &tm_now);
					server->cal_year = tm_now.tm_year + 1900;
					server->cal_month = tm_now.tm_mon + 1;
					render_calendar_panel_ui(server);
				}
			}
			return;
		}
		hide_calendar_panel(server);
		return;
	}
	if (server->cc_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->cc_x && mx < server->cc_x + server->cc_w &&
		    my >= server->cc_y && my < server->cc_y + server->cc_h) {
			int lx = mx - server->cc_x;
			int ly = my - server->cc_y;
			int half_w = (server->cc_w - 36) / 2;
			int col2_x = 14 + half_w + 8;
			if (ly >= 42 && ly < 80) {
				if (lx >= 14 && lx < 14 + half_w) {
					server->cc_btn_press[0] = 1.0; start_anim_loop(server);
					pthread_mutex_lock(&server->cc_mutex);
					bool next = !server->wifi_enabled;
					server->wifi_enabled = next;
					if (!next) server->wifi_count = 0;
					server->wifi_lock_ms = monotonic_ms() + 2500;
					pthread_mutex_unlock(&server->cc_mutex);
					spawn_command_async(server, next ? "nmcli radio wifi on" : "nmcli radio wifi off");
					render_control_center_ui(server);
				} else if (lx >= col2_x && lx < col2_x + half_w) {
					server->cc_btn_press[1] = 1.0; start_anim_loop(server);
					pthread_mutex_lock(&server->cc_mutex);
					const char *next_pm = "balanced";
					if (strcmp(server->power_mode, "balanced") == 0) next_pm = "performance";
					else if (strcmp(server->power_mode, "performance") == 0) next_pm = "power-saver";
					snprintf(server->power_mode, sizeof(server->power_mode), "%s", next_pm);
					server->power_lock_ms = monotonic_ms() + 2000;
					pthread_mutex_unlock(&server->cc_mutex);
					char cmd[128];
					snprintf(cmd, sizeof(cmd), "powerprofilesctl set %s 2>/dev/null", next_pm);
					spawn_command_async(server, cmd);
					render_control_center_ui(server);
				}
			} else if (ly >= 88 && ly < 126) {
				if (lx >= 14 && lx < 14 + half_w) {
					server->cc_btn_press[2] = 1.0; start_anim_loop(server);
					int wt = (server->cfg.cc_warm_temp >= 2000 && server->cfg.cc_warm_temp < 6500) ? server->cfg.cc_warm_temp : 4500;
					server->cfg.color_temp = (server->cfg.color_temp < 6500) ? 6500 : wt;
					struct wm_output *o;
					wl_list_for_each(o, &server->outputs, link) apply_output_warmth(server, o);
					render_control_center_ui(server);
				} else if (lx >= col2_x && lx < col2_x + half_w) {
					server->cc_btn_press[3] = 1.0; start_anim_loop(server);
					server->dnd = !server->dnd;
					render_notif_toasts(server);
					render_control_center_ui(server);
				}
			} else if (ly >= 164 && ly < 320) {
				pthread_mutex_lock(&server->cc_mutex);
				int wc_sb = server->wifi_count;
				pthread_mutex_unlock(&server->cc_mutex);
				if (wc_sb > 4 && lx >= server->cc_w - 16) {
					int track_y = 168, track_h = 146;
					int thumb_h = (track_h * 4) / wc_sb;
					if (thumb_h < 16) thumb_h = 16;
					int max_ws = wc_sb - 4;
					int thumb_y = track_y + ((track_h - thumb_h) * server->wifi_scroll) / max_ws;
					server->cc_scroll_drag = 1;
					if (ly >= thumb_y - 2 && ly <= thumb_y + thumb_h + 2) {
						server->cc_scroll_drag_off = ly - thumb_y;
					} else {
						server->cc_scroll_drag_off = thumb_h / 2;
						cc_update_scroll_from_y(server, 1, ly);
					}
					render_control_center_ui(server);
					return;
				}
				if (ly < 168) return;
				int row = (ly - 168) / 38;
				int wi = server->wifi_scroll + row;
				pthread_mutex_lock(&server->cc_mutex);
				if (row >= 0 && row < 4 && wi >= 0 && wi < server->wifi_count) {
					if (server->wifi_nets[wi].active) {
						char cmd[256];
						snprintf(cmd, sizeof(cmd), "nmcli con down \"%s\" 2>/dev/null || nmcli dev disconnect $(nmcli -t -f DEVICE,TYPE dev | awk -F: '$2==\"wifi\"{print $1;exit}') 2>/dev/null", server->wifi_nets[wi].ssid);
						server->wifi_nets[wi].active = false;
						server->wifi_lock_ms = monotonic_ms() + 2500;
						pthread_mutex_unlock(&server->cc_mutex);
						spawn_command_async(server, cmd);
						render_control_center_ui(server);
						return;
					} else if (server->wifi_nets[wi].saved) {
						char cmd[320];
						snprintf(cmd, sizeof(cmd), "nmcli con up \"%s\" 2>/dev/null || nmcli dev wifi connect \"%s\" 2>/dev/null",
							server->wifi_nets[wi].ssid, server->wifi_nets[wi].ssid);
						for (int k = 0; k < server->wifi_count; k++) server->wifi_nets[k].active = (k == wi);
						server->wifi_lock_ms = monotonic_ms() + 2500;
						pthread_mutex_unlock(&server->cc_mutex);
						spawn_command_async(server, cmd);
						render_control_center_ui(server);
						return;
					} else {
						memcpy(server->wifi_pw_ssid, server->wifi_nets[wi].ssid, 64);
						server->wifi_pw_buf[0] = '\0';
						server->wifi_pw_show = false;
						pthread_mutex_unlock(&server->cc_mutex);
						render_wifi_pw_modal(server);
						return;
					}
				}
				pthread_mutex_unlock(&server->cc_mutex);
				poll_cc_async(server);
			} else if (ly >= 330 && ly < 354 && lx >= server->cc_w - 90) {
				server->notif_count = 0;
				render_notif_toasts(server);
				render_control_center_ui(server);
			} else if (ly >= 354 && ly < 520) {
				if (server->notif_count > 3 && lx >= server->cc_w - 16) {
					int track_y = 358, track_h = 156;
					int thumb_h = (track_h * 3) / server->notif_count;
					if (thumb_h < 18) thumb_h = 18;
					int max_ns = server->notif_count - 3;
					int thumb_y = track_y + ((track_h - thumb_h) * server->notif_scroll) / max_ns;
					server->cc_scroll_drag = 2;
					if (ly >= thumb_y - 2 && ly <= thumb_y + thumb_h + 2) {
						server->cc_scroll_drag_off = ly - thumb_y;
					} else {
						server->cc_scroll_drag_off = thumb_h / 2;
						cc_update_scroll_from_y(server, 2, ly);
					}
					render_control_center_ui(server);
					return;
				}
				if (ly < 358) return;
				int row = (ly - 358) / 54;
				int ni = server->notif_count - 1 - (server->notif_scroll + row);
				if (ni >= 0 && ni < server->notif_count) {
					uint32_t nid = server->notifs[ni].id;
					if (event->button == BTN_RIGHT) {
						dismiss_notification(server, nid, true);
					} else {
						hide_control_center(server);
						activate_notification(server, nid, NULL, true);
					}
				}
			}
			return;
		}
		hide_control_center(server);
		return;
	}
	if (server->desktop_menu_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->desktop_menu_x && mx < server->desktop_menu_x + server->desktop_menu_w &&
		    my >= server->desktop_menu_y && my < server->desktop_menu_y + server->desktop_menu_h) {
			int row = (my - (server->desktop_menu_y + 8)) / 32;
			if (row >= 0 && row < server->desktop_menu_count && server->desktop_menu_enabled[row]) {
				desktop_execute_menu_action(server, server->desktop_menu_actions[row]);
			}
			return;
		}
		hide_desktop_menu(server);
		return;
	}
	if (server->desktop_rename_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		hide_desktop_rename(server);
	}
	if (server->tray_menu_active && event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->tray_menu_x && mx < server->tray_menu_x + server->tray_menu_w &&
		    my >= server->tray_menu_y && my < server->tray_menu_y + server->tray_menu_h) {
			int row = (my - (server->tray_menu_y + 8)) / 32;
			if (row >= 0 && row < server->tray_menu_count &&
			    !server->tray_menu_items[row].separator &&
			    server->tray_menu_items[row].enabled) {
				if (server->tray_menu_is_min) {
					struct wm_toplevel *target = server->tray_menu_toplevel;
					hide_tray_menu(server);
					if (target) {
						if (row == 0) {
							struct wm_output *tout = output_for_toplevel(target);
							if (tout && target->workspace != tout->active_ws) switch_workspace(server, tout, target->workspace);
							focus_toplevel(target);
						} else {
							close_toplevel_animated(target);
						}
					}
				} else if (server->tray_bus) {
					int32_t item_id = server->tray_menu_items[row].id;
					p_sd_bus_call_method_async(server->tray_bus, NULL,
						server->tray_menu_svc, server->tray_menu_path,
						"com.canonical.dbusmenu", "Event",
						NULL, NULL, "isvu", item_id, "clicked", "i", (int32_t)0, (uint32_t)time(NULL));
					if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
					hide_tray_menu(server);
				}
			}
			return;
		}
		hide_tray_menu(server);
	}
	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int min_count = 0;
		struct wm_toplevel *mt;
		wl_list_for_each(mt, &server->toplevels, link) { if (mt->minimized) min_count++; }
		int total_tray = server->tray_count + min_count;
		{
			struct wm_output *out;
			wl_list_for_each(out, &server->outputs, link) {
				if (!out->bar_enabled || !out->bar_node) continue;
				struct wlr_box ob;
				wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
				if (server->cursor->x >= ob.x && server->cursor->x < ob.x + ob.width &&
				    server->cursor->y >= ob.y && server->cursor->y < ob.y + BAR_H) {
					int lx = (int)llround(server->cursor->x) - ob.x;
					int tray_w = total_tray > 0 ? (total_tray * 22 + 8) : 0;
					int vol_right = ob.width - tray_w - 10;
					int vol_left = vol_right - 64;
					if (event->button == BTN_LEFT && lx >= vol_left && lx <= vol_right) {
						toggle_volume_panel(server);
						return;
					}
					int cx0 = (ob.width - 108) / 2 + BAR_CENTER_OFFSET;
					if (event->button == BTN_LEFT && lx >= cx0 - 8 && lx < cx0 + 66) {
						toggle_calendar_panel(server);
						return;
					}
					if (event->button == BTN_LEFT && lx >= cx0 + 66 && lx <= cx0 + 116) {
						execute_wm_action(server, ACT_SWITCH_LAYOUT, "");
						return;
					}
					if (event->button == BTN_LEFT && lx >= 12 && lx <= 155) {
						toggle_sys_panel(server);
						return;
					}
					int slot_i = 0;
					for (int ti = 0; ti < server->tray_count; ti++, slot_i++) {
						int ix0 = ob.width - 14 - (total_tray - slot_i) * 22 + 4;
						if (lx >= ix0 && lx < ix0 + 20 && server->tray_bus) {
							if (event->button == BTN_RIGHT && server->tray_items[ti].menu_path[0]) {
								int mx0 = ob.x + ix0 - 200;
								if (mx0 < ob.x + 4) mx0 = ob.x + 4;
								if (mx0 + 220 > ob.x + ob.width - 4) mx0 = ob.x + ob.width - 224;
								server->tray_menu_x = mx0;
								server->tray_menu_y = ob.y + BAR_H + 4;
								snprintf(server->tray_menu_svc, sizeof(server->tray_menu_svc), "%s", server->tray_items[ti].service);
								snprintf(server->tray_menu_path, sizeof(server->tray_menu_path), "%s", server->tray_items[ti].menu_path);
								p_sd_bus_call_method_async(server->tray_bus, NULL,
									server->tray_items[ti].service, server->tray_items[ti].menu_path,
									"com.canonical.dbusmenu", "GetLayout",
									sni_get_layout_cb, server, "iias", (int32_t)0, (int32_t)-1, (const char *)NULL);
								if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
								return;
							}
							const char *meth = (event->button == BTN_RIGHT) ? "ContextMenu" : "Activate";
							p_sd_bus_call_method_async(server->tray_bus, NULL,
								server->tray_items[ti].service, server->tray_items[ti].path,
								"org.kde.StatusNotifierItem", meth,
								NULL, NULL, "ii", (int32_t)server->cursor->x, (int32_t)server->cursor->y);
							if (p_sd_bus_flush) p_sd_bus_flush(server->tray_bus);
							return;
						}
					}
					wl_list_for_each(mt, &server->toplevels, link) {
						if (!mt->minimized) continue;
						int ix0 = ob.width - 14 - (total_tray - slot_i) * 22 + 4;
						if (lx >= ix0 && lx < ix0 + 20) {
							if (event->button == BTN_RIGHT) {
								int mx0 = ob.x + ix0 - 200;
								if (mx0 < ob.x + 4) mx0 = ob.x + 4;
								if (mx0 + 220 > ob.x + ob.width - 4) mx0 = ob.x + ob.width - 224;
								server->tray_menu_x = mx0;
								server->tray_menu_y = ob.y + BAR_H + 4;
								server->tray_menu_is_min = true;
								server->tray_menu_toplevel = mt;
								server->tray_menu_count = 2;
								snprintf(server->tray_menu_items[0].label, 128, "Restore");
								server->tray_menu_items[0].enabled = true;
								server->tray_menu_items[0].separator = false;
								snprintf(server->tray_menu_items[1].label, 128, "Close");
								server->tray_menu_items[1].enabled = true;
								server->tray_menu_items[1].separator = false;
								server->tray_menu_sel = -1;
								render_tray_menu_ui(server);
							} else {
								struct wm_output *tout = output_for_toplevel(mt);
								if (tout && mt->workspace != tout->active_ws) switch_workspace(server, tout, mt->workspace);
								focus_toplevel(mt);
							}
							return;
						}
						slot_i++;
					}
					return;
				}
			}
		}
	}
	if (server->switcher_active) return;
	if (!server->screenshot_mode && !server->color_picker_mode &&
	    server->notif_tree && !server->notif_closing && server->notif_hit_count > 0 &&
	    event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		for (int k = 0; k < server->notif_hit_count; k++) {
			if (mx >= server->notif_hits[k].x && mx < server->notif_hits[k].x + server->notif_hits[k].w &&
			    my >= server->notif_hits[k].y && my < server->notif_hits[k].y + server->notif_hits[k].h) {
				uint32_t nid = server->notif_hits[k].id;
				if (event->button == BTN_RIGHT) {
					dismiss_notification(server, nid, false);
					return;
				}
				for (int b = 0; b < server->notif_hits[k].btn_count; b++) {
					if (mx >= server->notif_hits[k].btns[b].x &&
					    mx < server->notif_hits[k].btns[b].x + server->notif_hits[k].btns[b].w &&
					    my >= server->notif_hits[k].btns[b].y &&
					    my < server->notif_hits[k].btns[b].y + server->notif_hits[k].btns[b].h) {
						activate_notification(server, nid, server->notif_hits[k].btns[b].key, false);
						return;
					}
				}
				activate_notification(server, nid, NULL, false);
				return;
			}
		}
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
						if (launcher_is_emoji_mode(server)) launcher_copy_emoji(server, all_m[idx]);
						else spawn_command_async(server, server->apps[all_m[idx]].exec);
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
		if (server->desktop_dragging) {
			server->desktop_dragging = false;
			desktop_clear_drag_previews(server);
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
			double dsx, dsy;
			struct wlr_surface *dsurf = NULL;
			struct wm_toplevel *dtl = desktop_toplevel_at(server, server->cursor->x, server->cursor->y, &dsurf, &dsx, &dsy);
			if (dtl != NULL && dsurf != NULL) {
				server->desktop_drop_hover_idx = -1;
				int cur_ws = desktop_current_ws(server);
				int orig_ws = server->desktop_drag_start_ws;
				if (orig_ws >= 0 && orig_ws < MAX_WORKSPACES && orig_ws != cur_ws) {
					char orig_dir[512];
					desktop_get_ws_dir_for(server, orig_ws, orig_dir, sizeof(orig_dir));
					mkdir(orig_dir, 0755);
					for (int i = 0; i < server->desktop_item_count; i++) {
						if (!server->desktop_items[i].selected || server->desktop_items[i].is_trash) continue;
						char rp[768];
						snprintf(rp, sizeof(rp), "%s/%s", orig_dir, server->desktop_items[i].name);
						if (rename(server->desktop_items[i].full_path, rp) == 0) {
							snprintf(server->desktop_items[i].full_path, sizeof(server->desktop_items[i].full_path), "%s", rp);
						}
					}
					desktop_copy_selected(server, false);
					desktop_rescan_ws(server, orig_ws);
					desktop_rescan_ws(server, cur_ws);
				} else {
					for (int i = 0; i < server->desktop_item_count; i++) {
						if (!server->desktop_items[i].selected) continue;
						server->desktop_items[i].x = server->desktop_drag_orig_x[i];
						server->desktop_items[i].y = server->desktop_drag_orig_y[i];
						if (server->desktop_items[i].tree) {
							wlr_scene_node_set_position(&server->desktop_items[i].tree->node,
								server->desktop_items[i].x, server->desktop_items[i].y);
						}
					}
					desktop_copy_selected(server, false);
				}
				focus_toplevel(dtl);
				wlr_seat_pointer_notify_enter(server->seat, dsurf, dsx, dsy);
				struct wlr_keyboard *pkb = wlr_seat_get_keyboard(server->seat);
				if (pkb) {
					struct wlr_keyboard_modifiers saved_mods = pkb->modifiers;
					struct wlr_keyboard_modifiers ctrl_mods = saved_mods;
					ctrl_mods.depressed |= WLR_MODIFIER_CTRL;
					wlr_seat_keyboard_notify_modifiers(server->seat, &ctrl_mods);
					wlr_seat_keyboard_notify_key(server->seat, event->time_msec, KEY_V, WL_KEYBOARD_KEY_STATE_PRESSED);
					wlr_seat_keyboard_notify_key(server->seat, event->time_msec + 1, KEY_V, WL_KEYBOARD_KEY_STATE_RELEASED);
					wlr_seat_keyboard_notify_modifiers(server->seat, &saved_mods);
				}
				return;
			}
			int drop_dir_idx = server->desktop_drop_hover_idx;
			server->desktop_drop_hover_idx = -1;
			if (drop_dir_idx >= 0 && drop_dir_idx < server->desktop_item_count &&
			    server->desktop_items[drop_dir_idx].is_dir &&
			    !server->desktop_items[drop_dir_idx].selected) {
				int moved = 0;
				if (server->desktop_items[drop_dir_idx].is_trash) {
					for (int i = 0; i < server->desktop_item_count; i++) {
						if (!server->desktop_items[i].selected || server->desktop_items[i].is_trash) continue;
						if (desktop_trash_path(server->desktop_items[i].full_path)) moved++;
					}
				} else {
					const char *dest_dir = server->desktop_items[drop_dir_idx].full_path;
					for (int i = 0; i < server->desktop_item_count; i++) {
						if (!server->desktop_items[i].selected || server->desktop_items[i].is_trash) continue;
						char np[1024];
						snprintf(np, sizeof(np), "%s/%s", dest_dir, server->desktop_items[i].name);
						if (rename(server->desktop_items[i].full_path, np) == 0) {
							moved++;
						}
					}
				}
				if (moved > 0) {
					desktop_rescan_and_render(server);
					return;
				}
			}
			struct wlr_box fallback_ob = {0, 0, 1280, 720};
			if (!wl_list_empty(&server->outputs)) {
				struct wm_output *first = wl_container_of(server->outputs.next, first, link);
				if (first->wlr_output) {
					wlr_output_layout_get_box(server->output_layout, first->wlr_output, &fallback_ob);
				}
			}
			bool need_rescan = false;
			for (int i = 0; i < server->desktop_item_count; i++) {
				if (!server->desktop_items[i].selected) continue;
				int cw = server->desktop_items[i].cell_w;
				int ch = server->desktop_items[i].cell_h;
				int nx = server->desktop_items[i].x;
				int ny = server->desktop_items[i].y;
				struct wlr_box ob = fallback_ob;
				double icx = nx + cw / 2.0, icy = ny + ch / 2.0;
				struct wlr_output *item_wlr = wlr_output_layout_output_at(server->output_layout, icx, icy);
				if (!item_wlr) {
					double clx = 0.0, cly = 0.0;
					wlr_output_layout_closest_point(server->output_layout, NULL, icx, icy, &clx, &cly);
					item_wlr = wlr_output_layout_output_at(server->output_layout, clx, cly);
				}
				if (item_wlr) {
					wlr_output_layout_get_box(server->output_layout, item_wlr, &ob);
				}
				if (server->cfg.desktop_grid) {
					struct wm_output *grid_out = output_for_wlr_output(server, item_wlr);
					int grid_ws = (grid_out && !server->desktop_items[i].is_trash) ? grid_out->active_ws : server->desktop_items[i].ws;
					if (!desktop_snap_to_free_grid(server, grid_out, grid_ws, i, cw, ch, &nx, &ny, NULL, NULL, 0)) {
						nx = server->desktop_drag_orig_x[i];
						ny = server->desktop_drag_orig_y[i];
					}
				} else {
					if (nx < ob.x + 8) nx = ob.x + 8;
					if (nx > ob.x + ob.width - cw - 8) nx = ob.x + ob.width - cw - 8;
					if (ny < ob.y + BAR_H + 8) ny = ob.y + BAR_H + 8;
					if (ny > ob.y + ob.height - ch - 8) ny = ob.y + ob.height - ch - 8;
				}
				server->desktop_items[i].x = nx;
				server->desktop_items[i].y = ny;
				if (server->desktop_items[i].tree) {
					wlr_scene_node_set_position(&server->desktop_items[i].tree->node, nx, ny);
				}
				struct wm_output *new_out = desktop_output_for_point(server, nx + cw / 2.0, ny + ch / 2.0);
				if (new_out && new_out != server->desktop_items[i].output) {
					if (!server->desktop_items[i].is_trash && new_out->active_ws != server->desktop_items[i].ws) {
						char ndir[512];
						desktop_get_ws_dir_for(server, new_out->active_ws, ndir, sizeof(ndir));
						mkdir(ndir, 0755);
						char np[1024];
						snprintf(np, sizeof(np), "%s/%s", ndir, server->desktop_items[i].name);
						if (rename(server->desktop_items[i].full_path, np) == 0) {
							snprintf(server->desktop_items[i].full_path, sizeof(server->desktop_items[i].full_path), "%.*s", (int)sizeof(server->desktop_items[i].full_path) - 1, np);
							server->desktop_items[i].ws = new_out->active_ws;
						}
					}
					server->desktop_items[i].output = new_out;
					need_rescan = true;
				}
			}
			desktop_save_positions(server);
			if (need_rescan) desktop_rescan_and_render(server);
			return;
		}
		if (server->desktop_rubber_banding) {
			server->desktop_rubber_banding = false;
			if (server->desktop_rb_fill) wlr_scene_node_set_enabled(&server->desktop_rb_fill->node, false);
			for (int b = 0; b < 4; b++) {
				if (server->desktop_rb_bdr[b]) wlr_scene_node_set_enabled(&server->desktop_rb_bdr[b]->node, false);
			}
			return;
		}
		if (server->cursor_mode != CURSOR_PASSTHROUGH) {
			reset_cursor_mode(server);
			return;
		}
		if (server->overview_mode) return;
		if (server->seat && server->seat->drag && server->seat->drag->source &&
		    server->cfg.desktop_icons_enabled && !server->desktop_icons_hidden) {
			double dsx, dsy;
			struct wlr_surface *dsurf = NULL;
			struct wm_toplevel *dtl = desktop_toplevel_at(
				server, server->cursor->x, server->cursor->y, &dsurf, &dsx, &dsy);
			if (dtl == NULL && dsurf == NULL) {
				bool has_uri = false;
				char **pmime;
				wl_array_for_each(pmime, &server->seat->drag->source->mime_types) {
					if (*pmime && strcmp(*pmime, "text/uri-list") == 0) {
						has_uri = true;
						break;
					}
				}
				if (has_uri) {
					int pfd[2];
					if (pipe(pfd) == 0) {
						fcntl(pfd[0], F_SETFL, O_NONBLOCK);
						struct desktop_drop_ctx *dctx = calloc(1, sizeof(*dctx));
						if (dctx) {
							dctx->server = server;
							dctx->is_move = (server->seat->drag->source->current_dnd_action ==
							                 WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
							dctx->has_release = true;
							dctx->release_time = event->time_msec;
							dctx->release_btn = event->button;
							dctx->has_drop_pos = true;
							dctx->drop_x = (int)llround(server->cursor->x);
							dctx->drop_y = (int)llround(server->cursor->y);
							dctx->dnd_source = server->seat->drag->source;
							dctx->dnd_source_destroy.notify = desktop_drop_source_destroy;
							wl_signal_add(&dctx->dnd_source->events.destroy, &dctx->dnd_source_destroy);
							dctx->ev = wl_event_loop_add_fd(wl_display_get_event_loop(server->wl_display), pfd[0],
							                                WL_EVENT_READABLE, desktop_drop_pipe_cb, dctx);
							wlr_data_source_send(server->seat->drag->source, "text/uri-list", pfd[1]);
							wlr_data_source_dnd_drop(server->seat->drag->source);
							close(pfd[1]);
							wl_display_flush_clients(server->wl_display);
							return;
						} else {
							close(pfd[0]);
							close(pfd[1]);
						}
					}
				}
			}
		}
		bool was_dragging = (server->seat && server->seat->drag != NULL);
		wlr_seat_pointer_notify_button(server->seat, event->time_msec, event->button, event->state);
		if (was_dragging) {
			double dsx, dsy;
			struct wlr_surface *dsurf = NULL;
			struct wm_toplevel *drop_tl = desktop_toplevel_at(
				server, server->cursor->x, server->cursor->y, &dsurf, &dsx, &dsy);
			if (drop_tl != NULL && !drop_tl->closing && !drop_tl->minimized) {
				focus_toplevel(drop_tl);
				server->last_hover_toplevel = drop_tl;
			}
		}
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

	if (toplevel != NULL) {
		for (int i = 0; i < server->desktop_item_count; i++) {
			if (server->desktop_items[i].selected) {
				server->desktop_items[i].selected = false;
				desktop_update_item_selection(server, i);
			}
		}
		if (server->desktop_menu_active) hide_desktop_menu(server);
		if (server->desktop_rename_active) hide_desktop_rename(server);
	}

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
	if (server->overview_mode) return;
	if (toplevel == NULL && surface == NULL) {
		clear_window_focus(server);
	}
	if (toplevel == NULL &&
	    server->cfg.desktop_icons_enabled && !server->desktop_icons_hidden) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		struct wm_output *cur_desk_out = desktop_output_for_point(server, mx, my);
		int hit_idx = -1;
		for (int i = server->desktop_item_count - 1; i >= 0; i--) {
			if (cur_desk_out && (server->desktop_items[i].output != cur_desk_out ||
			    server->desktop_items[i].ws != cur_desk_out->active_ws)) continue;
			if (mx >= server->desktop_items[i].x &&
			    mx < server->desktop_items[i].x + server->desktop_items[i].cell_w &&
			    my >= server->desktop_items[i].y &&
			    my < server->desktop_items[i].y + server->desktop_items[i].cell_h) {
				hit_idx = i;
				break;
			}
		}
		if (event->button == BTN_RIGHT) {
			if (hit_idx >= 0 && !server->desktop_items[hit_idx].selected) {
				for (int i = 0; i < server->desktop_item_count; i++) {
					server->desktop_items[i].selected = (i == hit_idx);
					desktop_update_item_selection(server, i);
				}
			}
			show_desktop_menu(server, mx, my, hit_idx >= 0);
			return;
		}
		if (event->button == BTN_LEFT) {
			if (hit_idx >= 0) {
				int64_t now_ms = monotonic_ms();
				if (hit_idx == server->desktop_last_click_idx &&
				    (now_ms - server->desktop_last_click_ms) < 400) {
					server->desktop_last_click_idx = -1;
					desktop_open_item(server, server->desktop_items[hit_idx].full_path);
					return;
				}
				server->desktop_last_click_idx = hit_idx;
				server->desktop_last_click_ms = now_ms;
				bool multi = (modifiers & (WLR_MODIFIER_CTRL | WLR_MODIFIER_SHIFT)) != 0;
				if (multi) {
					server->desktop_items[hit_idx].selected = !server->desktop_items[hit_idx].selected;
					desktop_update_item_selection(server, hit_idx);
				} else if (!server->desktop_items[hit_idx].selected) {
					for (int i = 0; i < server->desktop_item_count; i++) {
						server->desktop_items[i].selected = (i == hit_idx);
						desktop_update_item_selection(server, i);
					}
				}
				server->desktop_dragging = true;
				server->desktop_drag_start_ws = desktop_current_ws(server);
				for (int i = 0; i < server->desktop_item_count; i++) {
					server->desktop_drag_orig_x[i] = server->desktop_items[i].x;
					server->desktop_drag_orig_y[i] = server->desktop_items[i].y;
				}
				desktop_rebuild_drag_previews(server);
				server->desktop_drag_last_x = server->cursor->x;
				server->desktop_drag_last_y = server->cursor->y;
				server->desktop_drag_acc_x = 0.0;
				server->desktop_drag_acc_y = 0.0;
				return;
			} else {
				bool multi = (modifiers & (WLR_MODIFIER_CTRL | WLR_MODIFIER_SHIFT)) != 0;
				if (!multi) {
					for (int i = 0; i < server->desktop_item_count; i++) {
						if (server->desktop_items[i].selected) {
							server->desktop_items[i].selected = false;
							desktop_update_item_selection(server, i);
						}
					}
				}
				server->desktop_rubber_banding = true;
				server->desktop_rb_x1 = server->desktop_rb_x2 = mx;
				server->desktop_rb_y1 = server->desktop_rb_y2 = my;
				desktop_update_rubber_band(server);
				return;
			}
		}
	}

	wlr_seat_pointer_notify_button(server->seat, event->time_msec, event->button, event->state);
}

static void adjust_bar_volume(struct wm_server *server, int delta_pct) {
	int cur = __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE);
	if (cur < 0) cur = 50;
	cur += delta_pct;
	if (cur < 0) cur = 0;
	if (cur > 100) cur = 100;
	apply_mixer_row_volume(server, 0, cur);
}

static void server_cursor_axis(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, cursor_axis);
	struct wlr_pointer_axis_event *event = data;
	if (event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL && event->delta != 0.0) {
		struct wm_output *out;
		wl_list_for_each(out, &server->outputs, link) {
			if (!out->bar_enabled || !out->bar_node) continue;
			struct wlr_box ob;
			wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
			if (server->cursor->x >= ob.x && server->cursor->x < ob.x + ob.width &&
			    server->cursor->y >= ob.y && server->cursor->y < ob.y + BAR_H) {
				adjust_bar_volume(server, event->delta < 0 ? 5 : -5);
				return;
			}
		}
	}
	if (server->vol_active && event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL && event->delta != 0.0) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->vol_x && mx < server->vol_x + server->vol_w &&
		    my >= server->vol_y && my < server->vol_y + server->vol_h) {
			int ly = my - server->vol_y;
			int row = (ly >= 42) ? ((ly - 42) / 46) : 0;
			pthread_mutex_lock(&server->cc_mutex);
			int sc = server->vol_stream_count;
			int cur_v = (row == 0) ? __atomic_load_n(&server->bar_vol, __ATOMIC_ACQUIRE) : (row == 1 ? server->vol_mic : ((row - 2 < sc) ? server->vol_streams[row - 2].vol : -1));
			pthread_mutex_unlock(&server->cc_mutex);
			if (row >= 0 && row < 2 + sc && cur_v >= 0) {
				apply_mixer_row_volume(server, row, cur_v + (event->delta < 0 ? 5 : -5));
			}
			return;
		}
	}
	if (server->cal_active && event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL && event->delta != 0.0) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->cal_x && mx < server->cal_x + server->cal_w &&
		    my >= server->cal_y && my < server->cal_y + server->cal_h) {
			if (event->delta > 0) {
				server->cal_month++;
				if (server->cal_month > 12) { server->cal_month = 1; server->cal_year++; }
			} else {
				server->cal_month--;
				if (server->cal_month < 1) { server->cal_month = 12; server->cal_year--; }
			}
			render_calendar_panel_ui(server);
			return;
		}
	}
	if (server->cc_active && event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL) {
		int mx = (int)llround(server->cursor->x);
		int my = (int)llround(server->cursor->y);
		if (mx >= server->cc_x && mx < server->cc_x + server->cc_w &&
		    my >= server->cc_y && my < server->cc_y + server->cc_h) {
			int ly = my - server->cc_y;
			if (ly >= 330) {
				if (server->notif_count > 3 && event->delta != 0.0) {
					int dir = (event->delta > 0) ? 1 : -1;
					int max_ns = server->notif_count - 3;
					server->notif_scroll += dir;
					if (server->notif_scroll < 0) server->notif_scroll = 0;
					if (server->notif_scroll > max_ns) server->notif_scroll = max_ns;
					render_control_center_ui(server);
				}
				return;
			}
			pthread_mutex_lock(&server->cc_mutex);
			int wc = server->wifi_count;
			pthread_mutex_unlock(&server->cc_mutex);
			if (wc > 4 && event->delta != 0.0) {
				int dir = (event->delta > 0) ? 1 : -1;
				int max_scroll = wc - 4;
				server->wifi_scroll += dir;
				if (server->wifi_scroll < 0) server->wifi_scroll = 0;
				if (server->wifi_scroll > max_scroll) server->wifi_scroll = max_scroll;
				render_control_center_ui(server);
			}
			return;
		}
	}
	if (server->launcher_active && event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL) {
		int matches[MAX_LAUNCHER_APPS];
		int count = filter_launcher_apps(server, matches, MAX_LAUNCHER_APPS);
		if (count > 0 && event->delta != 0.0) {
			int dir = (event->delta > 0) ? 1 : -1;
			int max_scroll = count > LAUNCHER_MAX_VISIBLE ? count - LAUNCHER_MAX_VISIBLE : 0;
			server->launcher_scroll += dir;
			if (server->launcher_scroll < 0) server->launcher_scroll = 0;
			if (server->launcher_scroll > max_scroll) server->launcher_scroll = max_scroll;
			if (server->launcher_sel < server->launcher_scroll) {
				server->launcher_sel = server->launcher_scroll;
			}
			if (server->launcher_sel >= server->launcher_scroll + LAUNCHER_MAX_VISIBLE) {
				server->launcher_sel = server->launcher_scroll + LAUNCHER_MAX_VISIBLE - 1;
			}
			update_launcher_ui(server);
		}
		return;
	}
	if (server->overview_mode) return;
	if (event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL && event->delta != 0.0 &&
	    server->cfg.desktop_icons_enabled && !server->desktop_icons_hidden) {
		struct wlr_keyboard *kb = wlr_seat_get_keyboard(server->seat);
		uint32_t mods = kb ? wlr_keyboard_get_modifiers(kb) : 0;
		if (mods & WLR_MODIFIER_CTRL) {
			double sx, sy;
			struct wlr_surface *surf = NULL;
			if (desktop_toplevel_at(server, server->cursor->x, server->cursor->y, &surf, &sx, &sy) == NULL) {
				int nsz = server->cfg.desktop_icon_size + (event->delta < 0 ? 4 : -4);
				if (nsz < 24) nsz = 24;
				if (nsz > 128) nsz = 128;
				if (nsz != server->cfg.desktop_icon_size) {
					server->cfg.desktop_icon_size = nsz;
					desktop_rescan_and_render(server);
				}
				return;
			}
		}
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
	if (!t || !toplevel_is_tiled(t)) return;
	struct wm_output *out = output_for_toplevel(t);
	if (!out) return;
	struct wlr_box out_box;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &out_box);
	int def_w = (int)llround((out_box.width - 2 * TILING_GAP) * server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
	if (def_w < 120) def_w = 120;
	int base_w = t->animating_tile_w ? (int)llround(t->target_tile_w) : (t->tile_width > 0 ? t->tile_width : (t->xdg_toplevel->base->geometry.width > 0 ? t->xdg_toplevel->base->geometry.width : def_w));
	int step = (out_box.width * delta_pct) / 100;
	if (step == 0) step = (delta_pct > 0) ? 40 : -40;
	int nw = base_w + step;
	int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
	if (nw < 120) nw = 120;
	if (nw > max_w) nw = max_w;
	if (!t->animating_tile_w) {
		t->anim_tile_w = (t->tile_width > 0) ? t->tile_width : (t->xdg_toplevel->base->geometry.width > 0 ? t->xdg_toplevel->base->geometry.width : def_w);
	}
	t->target_tile_w = nw;
	t->vel_tile_w = 0.0;
	t->animating_tile_w = true;
	start_anim_loop(server);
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
	server->user_pointer_active = true;
	clear_window_focus(server);
	update_pointer_constraint(server);
	struct wlr_box tb;
	wlr_output_layout_get_box(server->output_layout, target->wlr_output, &tb);
	wlr_cursor_warp(server->cursor, NULL, tb.x + tb.width / 2.0, tb.y + tb.height / 2.0);
	struct wm_toplevel *t, *found = NULL;
	wl_list_for_each(t, &server->toplevels, link) {
		if (!t->minimized && !t->closing && !t->hidden_by_show_desktop &&
		    output_for_toplevel(t) == target && t->workspace == target->active_ws) {
			found = t;
			break;
		}
	}
	if (found) {
		focus_toplevel(found);
	}
	if (cur && cur->wlr_output) {
		wlr_output_schedule_frame(cur->wlr_output);
	}
	process_cursor_motion(server, (uint32_t)monotonic_ms());
	wlr_seat_pointer_notify_frame(server->seat);
	wl_display_flush_clients(server->wl_display);
}

static void move_focused_to_monitor(struct wm_server *server, int dir) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t) return;
	struct wm_output *cur = output_for_toplevel(t);
	struct wm_output *target = find_adjacent_output(server, cur, dir);
	if (!target) return;
	server->user_pointer_active = true;
	struct wlr_box tb, ob;
	wlr_output_layout_get_box(server->output_layout, target->wlr_output, &tb);
	effective_output_box(server, target, &ob);
	if (toplevel_is_tiled(t) && cur) {
		wm_save_tile_slot(server, t, cur, t->workspace);
		int saved_idx = wm_find_tile_slot(t, target, target->active_ws);
		t->output = target;
		t->workspace = target->active_ws;
		wm_place_tile_at_slot(server, t, target, target->active_ws, saved_idx);
	} else {
		t->output = target;
		t->workspace = target->active_ws;
	}
	wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
	if (!wl_list_empty(&t->content_tree->children)) {
		struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
		wlr_scene_subsurface_tree_set_clip(sn, NULL);
	}
	update_toplevel_decorations(t);

	int unscaled_fw = t->frame_w;
	int unscaled_fh = t->frame_h;
	if (server->overview_mode || unscaled_fw <= 0 || unscaled_fh <= 0) {
		struct wlr_box geo = t->xdg_toplevel->base->geometry;
		struct wlr_surface *surf = t->xdg_toplevel->base->surface;
		int cw = geo.width > 0 ? geo.width : (surf && surf->current.width > 0 ? surf->current.width : 640);
		int ch = geo.height > 0 ? geo.height : (surf && surf->current.height > 0 ? surf->current.height : 400);
		int bpx, tbh;
		effective_deco_insets(server, t, &bpx, &tbh);
		unscaled_fw = cw + 2 * bpx;
		unscaled_fh = ch + tbh + bpx;
	}
	int fx = ob.x + (ob.width - unscaled_fw) / 2;
	int fy = ob.y + (ob.height - unscaled_fh) / 2;
	if (fx < ob.x) fx = ob.x;
	if (fy < ob.y) fy = ob.y;
	t->pre_tile_geo.x = fx;
	t->pre_tile_geo.y = fy;

	if (t->is_fullscreen) {
		if (t->xdg_toplevel) wlr_xdg_toplevel_set_size(t->xdg_toplevel, tb.width, tb.height);
		if (!server->overview_mode) {
			if (!t->animating_pos) {
				t->anim_x = t->scene_tree->node.x;
				t->anim_y = t->scene_tree->node.y;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
			}
			t->cross_output_anim = true;
			t->target_x = tb.x;
			t->target_y = tb.y;
			t->pos_anim_spec = server->cfg.anims.window_movement;
			t->animating_pos = true;
			start_anim_loop(server);
		}
	} else if (t->maximized) {
		if (t->xdg_toplevel) wlr_xdg_toplevel_set_size(t->xdg_toplevel, ob.width, ob.height);
		if (!server->overview_mode) {
			if (!t->animating_pos) {
				t->anim_x = t->scene_tree->node.x;
				t->anim_y = t->scene_tree->node.y;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
			}
			t->cross_output_anim = true;
			t->target_x = ob.x;
			t->target_y = ob.y;
			t->pos_anim_spec = server->cfg.anims.window_movement;
			t->animating_pos = true;
			start_anim_loop(server);
		}
	} else if (toplevel_is_tiled(t)) {
		if (!t->animating_pos) {
			t->anim_x = t->scene_tree->node.x;
			t->anim_y = t->scene_tree->node.y;
			t->vel_x = 0.0;
			t->vel_y = 0.0;
		}
		t->cross_output_anim = true;
		t->ws_y_anim = false;
		if (t->xdg_toplevel) {
			wlr_xdg_toplevel_set_tiled(t->xdg_toplevel, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
			if (server->overview_mode) {
				int tile_cw, tile_ch;
				get_tile_content_size(t, target, &tile_cw, &tile_ch);
				wlr_xdg_toplevel_set_size(t->xdg_toplevel, tile_cw, tile_ch);
			}
		}
	} else {
		if (t->xdg_toplevel) wlr_xdg_toplevel_set_tiled(t->xdg_toplevel, WLR_EDGE_NONE);
		if (!server->overview_mode) {
			if (!t->animating_pos) {
				t->anim_x = t->scene_tree->node.x;
				t->anim_y = t->scene_tree->node.y;
				t->vel_x = 0.0;
				t->vel_y = 0.0;
			}
			t->cross_output_anim = true;
			t->target_x = fx;
			t->target_y = fy;
			t->pos_anim_spec = server->cfg.anims.window_movement;
			t->animating_pos = true;
			start_anim_loop(server);
		}
	}

	wlr_seat_pointer_notify_clear_focus(server->seat);
	wlr_seat_pointer_notify_frame(server->seat);
	wlr_cursor_warp(server->cursor, NULL, tb.x + tb.width / 2.0, tb.y + tb.height / 2.0);
	if (server->overview_mode) {
		if (!t->animating_pos) {
			t->anim_x = t->scene_tree->node.x;
			t->anim_y = t->scene_tree->node.y;
			t->vel_x = 0.0;
			t->vel_y = 0.0;
		}
		t->cross_output_anim = true;
		t->ws_y_anim = false;
		t->anim_alpha = 1.0;
		t->target_alpha = 1.0;
		t->vel_alpha = 0.0;
		t->animating_alpha = false;
		apply_toplevel_opacity(t);
	}
	wlr_scene_node_set_enabled(&t->scene_tree->node, true);
	wlr_scene_node_set_enabled(&t->content_tree->node, true);
	focus_toplevel(t);
	layout_tiling(server, t);
	if (server->overview_mode) {
		layout_overview(server);
	}
	if (!t->animating_pos) t->cross_output_anim = false;
	process_cursor_motion(server, (uint32_t)monotonic_ms());
	wlr_seat_pointer_notify_frame(server->seat);
	wl_display_flush_clients(server->wl_display);
}

static void toggle_col_width_full(struct wm_server *server) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t || !toplevel_is_tiled(t)) return;
	struct wm_output *out = output_for_toplevel(t);
	if (!out) return;
	struct wlr_box ob;
	wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
	int full_w = ob.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
	if (full_w < 120) full_w = 120;
	int def_w = (int)llround((ob.width - 2 * TILING_GAP) * server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
	if (def_w < 120) def_w = 120;
	int cur_w = t->animating_tile_w ? (int)llround(t->target_tile_w) : (t->tile_width > 0 ? t->tile_width : def_w);
	if (!t->animating_tile_w) {
		t->anim_tile_w = (t->tile_width > 0) ? t->tile_width : def_w;
	}
	if (abs(cur_w - full_w) <= 8) {
		int restore_w = (t->pre_full_tile_width > 0 && abs(t->pre_full_tile_width - full_w) > 8)
			? t->pre_full_tile_width : def_w;
		t->pre_full_tile_width = 0;
		t->target_tile_w = restore_w;
	} else {
		t->pre_full_tile_width = cur_w;
		t->target_tile_w = full_w;
	}
	t->vel_tile_w = 0.0;
	t->animating_tile_w = true;
	start_anim_loop(server);
}

static void toggle_window_floating(struct wm_server *server) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t || t->is_fullscreen) return;
	struct wm_output *out = output_for_toplevel(t);
	if (t->maximized) {
		t->maximized = false;
	}
	t->force_floating = !t->force_floating;
	t->user_toggled_floating = true;
	t->auto_floated = false;
	if (t->force_floating) {
		wlr_xdg_toplevel_set_tiled(t->xdg_toplevel, 0);
		wlr_scene_subsurface_tree_set_clip(&t->content_tree->node, NULL);
		if (!wl_list_empty(&t->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(t->content_tree->children.next, sn, link);
			wlr_scene_subsurface_tree_set_clip(sn, NULL);
		}
		struct wlr_box ob = {0};
		if (out) effective_output_box(server, out, &ob);
		int fw = (t->has_pre_tile_geo && t->pre_tile_geo.width > 120) ? t->pre_tile_geo.width : (ob.width > 200 ? (int)llround(ob.width * server->cfg.default_proportion) : 800);
		int fh = (t->has_pre_tile_geo && t->pre_tile_geo.height > 120) ? t->pre_tile_geo.height : (ob.height > 200 ? (int)llround(ob.height * server->cfg.default_proportion) : 600);
		if (ob.width > 40 && fw > ob.width - 24) fw = ob.width - 24;
		if (ob.height > 40 && fh > ob.height - 24) fh = ob.height - 24;
		int fx = t->has_pre_tile_geo ? t->pre_tile_geo.x : (ob.x + (ob.width - fw) / 2);
		int fy = t->has_pre_tile_geo ? t->pre_tile_geo.y : (ob.y + (ob.height - fh) / 2);
		if (ob.width > 0 && ob.height > 0) {
			if (fx + fw > ob.x + ob.width) fx = ob.x + ob.width - fw;
			if (fy + fh > ob.y + ob.height) fy = ob.y + ob.height - fh;
			if (fx < ob.x) fx = ob.x;
			if (fy < ob.y) fy = ob.y;
		}
		wlr_xdg_toplevel_set_size(t->xdg_toplevel, fw, fh);
		update_toplevel_decorations(t);
		t->anim_x = t->scene_tree->node.x;
		t->anim_y = t->scene_tree->node.y;
		t->target_x = fx;
		t->target_y = fy;
		t->pos_anim_spec = server->cfg.anims.window_movement;
		t->animating_pos = true;
		wlr_scene_node_set_enabled(&t->scene_tree->node, true);
		wlr_scene_node_set_enabled(&t->content_tree->node, true);
		wlr_scene_node_raise_to_top(&t->scene_tree->node);
		raise_overlays(server);
		layout_tiling(server, NULL);
		start_anim_loop(server);
		wl_display_flush_clients(server->wl_display);
	} else {
		struct wlr_box g = t->xdg_toplevel->base->geometry;
		t->pre_tile_geo.x = t->scene_tree->node.x;
		t->pre_tile_geo.y = t->scene_tree->node.y;
		if (g.width > 0) t->pre_tile_geo.width = g.width;
		if (g.height > 0) t->pre_tile_geo.height = g.height;
		t->has_pre_tile_geo = true;
		if (out && out->tiling_mode) {
			wlr_xdg_toplevel_set_tiled(t->xdg_toplevel, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
		}
		update_toplevel_decorations(t);
		layout_tiling(server, t);
		if (server->overview_mode) layout_overview(server);
		wl_display_flush_clients(server->wl_display);
	}
}

static void center_focused_window(struct wm_server *server) {
	struct wm_toplevel *t = focused_wm_toplevel(server);
	if (!t) return;
	struct wm_output *out = output_for_toplevel(t);
	if (!out) return;
	struct wlr_box ob;
	effective_output_box(server, out, &ob);
	if (ob.width <= 0 || ob.height <= 0) return;
	if (toplevel_is_tiled(t) && !server->overview_mode) {
		int def_w = (int)llround((ob.width - 2 * TILING_GAP) * server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
		if (def_w < 120) def_w = 120;
		int max_w = ob.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
		double cur_x = 0.0;
		double item_x = 0.0;
		int item_fw = 0;
		int count = 0;
		struct wm_toplevel *it;
		wl_list_for_each(it, &server->tile_order, tile_link) {
			if (it->minimized || it->closing || it->force_floating || it->is_fullscreen || it->maximized || output_for_toplevel(it) != out || it->workspace != out->active_ws) continue;
			count++;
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
		wl_list_for_each(it, &server->toplevels, link) {
			if (output_for_toplevel(it) == out && it->workspace == out->active_ws) it->center_locked = false;
		}
		t->center_locked = true;
		double target_scroll = (count <= 1) ? 0.0 : (item_x - (view_w - item_fw) / 2.0);
		out->target_scroll_x = target_scroll;
		if (fabs(out->scroll_x - out->target_scroll_x) > 0.5) {
			out->scroll_animating = true;
			start_anim_loop(server);
		}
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

static void set_keyboard_layout_group(
	struct wm_server *server,
	struct wlr_keyboard *wlr_kb,
	xkb_layout_index_t grp
) {
	if (!wlr_kb || !wlr_kb->xkb_state) return;
	xkb_state_update_mask(
		wlr_kb->xkb_state,
		wlr_kb->modifiers.depressed,
		wlr_kb->modifiers.latched,
		wlr_kb->modifiers.locked,
		0,
		0,
		grp
	);
	wlr_kb->modifiers.group = grp;
	wlr_seat_set_keyboard(server->seat, wlr_kb);
	wlr_seat_keyboard_notify_modifiers(server->seat, &wlr_kb->modifiers);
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
	case ACT_TOGGLE_WINDOW_FLOATING:
		toggle_window_floating(server);
		return true;
	case ACT_MINIMIZE: {
		struct wm_toplevel *t = focused_wm_toplevel(server);
		if (t) minimize_toplevel(t);
		return true;
	}
	case ACT_TOGGLE_TILING:
		toggle_tiling_mode(server);
		return true;
	case ACT_TOGGLE_MINIMIZED_MENU:
		toggle_minimized_menu(server);
		return true;
	case ACT_TOGGLE_LAUNCHER:
		toggle_launcher(server);
		return true;
	case ACT_TOGGLE_OVERVIEW:
		toggle_overview(server);
		return true;
	case ACT_TOGGLE_DESKTOP_ICONS:
		server->desktop_icons_hidden = !server->desktop_icons_hidden;
		desktop_sync_visibility(server);
		if (server->overview_mode) layout_overview(server);
		return true;
	case ACT_DESKTOP_ICON_SIZE_INC:
		if (server->cfg.desktop_icon_size < 128) {
			server->cfg.desktop_icon_size += 8;
			if (server->cfg.desktop_icon_size > 128) server->cfg.desktop_icon_size = 128;
			desktop_rescan_and_render(server);
		}
		return true;
	case ACT_DESKTOP_ICON_SIZE_DEC:
		if (server->cfg.desktop_icon_size > 24) {
			server->cfg.desktop_icon_size -= 8;
			if (server->cfg.desktop_icon_size < 24) server->cfg.desktop_icon_size = 24;
			desktop_rescan_and_render(server);
		}
		return true;
	case ACT_DESKTOP_COPY:
		desktop_copy_selected(server, false);
		return true;
	case ACT_DESKTOP_CUT:
		desktop_copy_selected(server, true);
		return true;
	case ACT_DESKTOP_PASTE:
		desktop_paste(server);
		return true;
	case ACT_DESKTOP_DELETE:
		desktop_delete_selected(server);
		return true;
	case ACT_DESKTOP_RENAME:
		for (int i = 0; i < server->desktop_item_count; i++) {
			if (server->desktop_items[i].selected) {
				desktop_start_rename(server, i);
				break;
			}
		}
		return true;
	case ACT_DESKTOP_NEW_FOLDER:
		desktop_create_new(server, true);
		return true;
	case ACT_SHOW_DESKTOP:
		toggle_show_desktop(server);
		return true;
	case ACT_DESKTOP_NEW_FILE:
		desktop_create_new(server, false);
		return true;
	case ACT_SCREENSHOT:
		start_screenshot_mode(server);
		return true;
	case ACT_SCREENSHOT_FULL:
		take_fullscreen_screenshot(server);
		return true;
	case ACT_COLOR_PICKER:
		start_color_picker_mode(server);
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
	case ACT_PREV_WINDOW: {
		int total = 0;
		struct wm_toplevel *wt;
		wl_list_for_each(wt, &server->toplevels, link) {
			if (!wt->closing) total++;
		}
		if (total > 0) {
			if (total > MAX_SWITCHER_ITEMS) total = MAX_SWITCHER_ITEMS;
			if (action == ACT_PREV_WINDOW) {
				if (!server->switcher_active) server->switcher_index = (total > 1) ? total - 1 : 0;
				else server->switcher_index = (server->switcher_index + total - 1) % total;
			} else {
				if (!server->switcher_active) server->switcher_index = (total > 1) ? 1 : 0;
				else server->switcher_index = (server->switcher_index + 1) % total;
			}
			show_switcher(server);
		}
		return true;
	}
	case ACT_TOGGLE_CC:
		toggle_control_center(server);
		return true;
	case ACT_SWITCH_LAYOUT: {
		server->kb_layout = (server->kb_layout == 0) ? 1 : 0;
		struct wm_keyboard *kb;
		wl_list_for_each(kb, &server->keyboards, link) {
			xkb_layout_index_t nlay = kb->wlr_keyboard->keymap
				? xkb_keymap_num_layouts(kb->wlr_keyboard->keymap)
				: 1;
			xkb_layout_index_t grp = (nlay > 1) ? (server->kb_layout % nlay) : 0;
			set_keyboard_layout_group(server, kb->wlr_keyboard, grp);
		}
		struct wm_output *out;
		wl_list_for_each(out, &server->outputs, link) {
			if (out->bar_enabled) update_output_bar(server, out);
		}
		return true;
	}
	case ACT_POWER_MENU:
		toggle_power_menu(server);
		return true;
	case ACT_LOCK_SCREEN:
		start_lock_screen(server);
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
	if (strcasecmp(s, "toggle_window_floating") == 0 || strcasecmp(s, "toggle_floating") == 0 || strcasecmp(s, "toggle floating") == 0) { *out_act = ACT_TOGGLE_WINDOW_FLOATING; return true; }
	if (strcasecmp(s, "minimize") == 0) { *out_act = ACT_MINIMIZE; return true; }
	if (strcasecmp(s, "next_window") == 0 || strcasecmp(s, "next window") == 0) { *out_act = ACT_NEXT_WINDOW; return true; }
	if (strcasecmp(s, "previous_window") == 0 || strcasecmp(s, "previous window") == 0 || strcasecmp(s, "prev_window") == 0 || strcasecmp(s, "prev window") == 0) { *out_act = ACT_PREV_WINDOW; return true; }
	if (strcasecmp(s, "toggle_tiling") == 0 || strcasecmp(s, "toggle tiling") == 0) { *out_act = ACT_TOGGLE_TILING; return true; }
	if (strcasecmp(s, "toggle_minimized_menu") == 0 || strcasecmp(s, "minimized_menu") == 0) { *out_act = ACT_TOGGLE_MINIMIZED_MENU; return true; }
	if (strcasecmp(s, "toggle_overview") == 0 || strcasecmp(s, "toggle overview") == 0) { *out_act = ACT_TOGGLE_OVERVIEW; return true; }
	if (strcasecmp(s, "toggle_desktop_icons") == 0) { *out_act = ACT_TOGGLE_DESKTOP_ICONS; return true; }
	if (strcasecmp(s, "desktop_icon_size_inc") == 0) { *out_act = ACT_DESKTOP_ICON_SIZE_INC; return true; }
	if (strcasecmp(s, "desktop_icon_size_dec") == 0) { *out_act = ACT_DESKTOP_ICON_SIZE_DEC; return true; }
	if (strcasecmp(s, "desktop_copy") == 0) { *out_act = ACT_DESKTOP_COPY; return true; }
	if (strcasecmp(s, "desktop_cut") == 0) { *out_act = ACT_DESKTOP_CUT; return true; }
	if (strcasecmp(s, "desktop_paste") == 0) { *out_act = ACT_DESKTOP_PASTE; return true; }
	if (strcasecmp(s, "desktop_delete") == 0) { *out_act = ACT_DESKTOP_DELETE; return true; }
	if (strcasecmp(s, "desktop_rename") == 0) { *out_act = ACT_DESKTOP_RENAME; return true; }
	if (strcasecmp(s, "desktop_new_folder") == 0) { *out_act = ACT_DESKTOP_NEW_FOLDER; return true; }
	if (strcasecmp(s, "show_desktop") == 0) { *out_act = ACT_SHOW_DESKTOP; return true; }
	if (strcasecmp(s, "desktop_new_file") == 0) { *out_act = ACT_DESKTOP_NEW_FILE; return true; }
	if (strcasecmp(s, "toggle_launcher") == 0 || strcasecmp(s, "toggle launcher") == 0) { *out_act = ACT_TOGGLE_LAUNCHER; return true; }
	if (strcasecmp(s, "screenshot") == 0) { *out_act = ACT_SCREENSHOT; return true; }
	if (strcasecmp(s, "screenshot_full") == 0) { *out_act = ACT_SCREENSHOT_FULL; return true; }
	if (strcasecmp(s, "color_picker") == 0) { *out_act = ACT_COLOR_PICKER; return true; }
	if (strcasecmp(s, "toggle_control_center") == 0 || strcasecmp(s, "control_center") == 0) { *out_act = ACT_TOGGLE_CC; return true; }
	if (strcasecmp(s, "switch_layout") == 0 || strcasecmp(s, "next_layout") == 0) { *out_act = ACT_SWITCH_LAYOUT; return true; }
	if (strcasecmp(s, "reload") == 0) { *out_act = ACT_RELOAD; return true; }
	if (strcasecmp(s, "power_menu") == 0 || strcasecmp(s, "session_menu") == 0) { *out_act = ACT_POWER_MENU; return true; }
	if (strcasecmp(s, "lock_screen") == 0 || strcasecmp(s, "lock") == 0) { *out_act = ACT_LOCK_SCREEN; return true; }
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

static bool is_desktop_shortcuts_active(struct wm_server *server) {
	if (!server || !server->seat) return false;
	if (server->overview_mode || server->lock_active || server->launcher_active ||
	    server->switcher_active || server->screenshot_mode ||
	    server->desktop_rename_active || server->desktop_menu_active ||
	    server->pm_active || server->pk_active || server->wifi_pw_active ||
	    server->cc_active || server->vol_active || server->cal_active ||
	    server->sys_active || server->min_active || server->tray_menu_active) {
		return false;
	}
	if (!server->cfg.desktop_icons_enabled || server->desktop_icons_hidden) return false;
	if (server->seat->keyboard_state.focused_surface != NULL) return false;
	if (focused_wm_toplevel(server) != NULL) return false;
	if (server->cursor) {
		struct wlr_surface *hit_s = NULL;
		double hit_sx = 0.0, hit_sy = 0.0;
		if (desktop_toplevel_at(server, server->cursor->x, server->cursor->y, &hit_s, &hit_sx, &hit_sy) != NULL) {
			return false;
		}
	}
	return true;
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
		if (!b->uses_mod && is_desktop_file_action(b->action) && !is_desktop_shortcuts_active(server)) {
			continue;
		}
		if (b->action == ACT_NEXT_WINDOW || b->action == ACT_PREV_WINDOW) {
			uint32_t hold = expected & ~WLR_MODIFIER_SHIFT;
			server->switcher_mod_mask = hold ? hold : (expected ? expected : server->mod_mask);
		}
		return execute_wm_action(server, b->action, b->arg);
	}
	return false;
}

static void keyboard_handle_modifiers(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_keyboard *keyboard = wl_container_of(listener, keyboard, modifiers);
	struct wm_server *server = keyboard->server;

	if (keyboard->wlr_keyboard->keymap) {
		xkb_layout_index_t nlay = xkb_keymap_num_layouts(keyboard->wlr_keyboard->keymap);
		if (nlay > 1) {
			xkb_layout_index_t target_grp = server->kb_layout % nlay;
			if (keyboard->wlr_keyboard->modifiers.group != target_grp) {
				xkb_state_update_mask(
					keyboard->wlr_keyboard->xkb_state,
					keyboard->wlr_keyboard->modifiers.depressed,
					keyboard->wlr_keyboard->modifiers.latched,
					keyboard->wlr_keyboard->modifiers.locked,
					0, 0, target_grp
				);
				keyboard->wlr_keyboard->modifiers.group = target_grp;
			}
		}
	}
	uint32_t mods = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
	uint32_t sw_mod = server->switcher_mod_mask ? server->switcher_mod_mask : server->mod_mask;
	if (server->switcher_active && !(mods & sw_mod)) {
		int idx = 0;
		struct wm_toplevel *t, *target = NULL;
		wl_list_for_each(t, &server->toplevels, link) {
			if (t->closing) continue;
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
			wl_display_flush_clients(server->wl_display);
		}
	}

	wlr_seat_set_keyboard(server->seat, keyboard->wlr_keyboard);
	wlr_seat_keyboard_notify_modifiers(server->seat, &keyboard->wlr_keyboard->modifiers);
}

static size_t wm_utf8_prev_pos(const char *s, size_t pos) {
	if (pos == 0) return 0;
	pos--;
	while (pos > 0 && ((unsigned char)s[pos] & 0xC0) == 0x80) pos--;
	return pos;
}

static size_t wm_utf8_next_pos(const char *s, size_t pos, size_t len) {
	if (pos >= len) return len;
	pos++;
	while (pos < len && ((unsigned char)s[pos] & 0xC0) == 0x80) pos++;
	return pos;
}

static bool wm_is_word_sep(unsigned char c) {
	return isspace(c) || ispunct(c);
}

static size_t wm_word_prev_pos(const char *s, size_t pos) {
	while (pos > 0 && wm_is_word_sep((unsigned char)s[pos - 1])) pos--;
	while (pos > 0 && !wm_is_word_sep((unsigned char)s[pos - 1])) pos--;
	return pos;
}

static size_t wm_word_next_pos(const char *s, size_t pos, size_t len) {
	while (pos < len && !wm_is_word_sep((unsigned char)s[pos])) pos++;
	while (pos < len && wm_is_word_sep((unsigned char)s[pos])) pos++;
	return pos;
}

static bool process_launcher_key(struct wm_server *server, struct wm_keyboard *keyboard, uint32_t keycode) {
	const xkb_keysym_t *syms;
	int nsyms = xkb_state_key_get_syms(keyboard->wlr_keyboard->xkb_state, keycode, &syms);
	uint32_t mods = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
	size_t qlen = strlen(server->launcher_query);
	if (server->launcher_cursor_pos < 0) server->launcher_cursor_pos = 0;
	if ((size_t)server->launcher_cursor_pos > qlen) server->launcher_cursor_pos = (int)qlen;
	size_t qpos = (size_t)server->launcher_cursor_pos;
	for (int i = 0; i < nsyms; i++) {
		xkb_keysym_t s = syms[i];
		if ((mods & WLR_MODIFIER_CTRL) && (s == XKB_KEY_BackSpace || s == XKB_KEY_w || s == XKB_KEY_W || keycode == KEY_W + 8)) {
			size_t start = wm_word_prev_pos(server->launcher_query, qpos);
			memmove(server->launcher_query + start, server->launcher_query + qpos, qlen - qpos + 1);
			server->launcher_cursor_pos = (int)start;
			server->launcher_sel = 0;
			update_launcher_ui(server);
			return true;
		}
		if ((mods & WLR_MODIFIER_CTRL) && (s == XKB_KEY_h || s == XKB_KEY_H || keycode == KEY_H + 8)) {
			server->launcher_query[0] = '\0';
			server->launcher_cursor_pos = 0;
			server->launcher_sel = 0;
			update_launcher_ui(server);
			return true;
		}
		if ((mods & WLR_MODIFIER_CTRL) && (s == XKB_KEY_k || s == XKB_KEY_K || keycode == KEY_K + 8)) {
			if (server->launcher_sel > 0) server->launcher_sel--;
			update_launcher_ui(server);
			return true;
		}
		if ((mods & WLR_MODIFIER_CTRL) && (s == XKB_KEY_j || s == XKB_KEY_J || keycode == KEY_J + 8)) {
			server->launcher_sel++;
			update_launcher_ui(server);
			return true;
		}
		if ((mods & WLR_MODIFIER_CTRL) && (s == XKB_KEY_l || s == XKB_KEY_L || keycode == KEY_L + 8)) {
			int matches[MAX_LAUNCHER_APPS];
			int count = filter_launcher_apps(server, matches, MAX_LAUNCHER_APPS);
			if (count > 0 && server->launcher_sel < count) {
				if (launcher_is_emoji_mode(server)) launcher_copy_emoji(server, matches[server->launcher_sel]);
				else spawn_command_async(server, server->apps[matches[server->launcher_sel]].exec);
			}
			hide_launcher(server);
			return false;
		}
		if (s == XKB_KEY_Escape) {
			hide_launcher(server);
			return false;
		} else if (s == XKB_KEY_Left) {
			server->launcher_cursor_pos = (int)((mods & WLR_MODIFIER_CTRL)
				? wm_word_prev_pos(server->launcher_query, qpos)
				: wm_utf8_prev_pos(server->launcher_query, qpos));
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_Right) {
			server->launcher_cursor_pos = (int)((mods & WLR_MODIFIER_CTRL)
				? wm_word_next_pos(server->launcher_query, qpos, qlen)
				: wm_utf8_next_pos(server->launcher_query, qpos, qlen));
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_Home) {
			server->launcher_cursor_pos = 0;
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_End) {
			server->launcher_cursor_pos = (int)qlen;
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_Up || s == XKB_KEY_ISO_Left_Tab) {
			if (server->launcher_sel > 0) server->launcher_sel--;
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_Down || s == XKB_KEY_Tab) {
			server->launcher_sel++;
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_BackSpace) {
			if (qpos > 0) {
				size_t prev = wm_utf8_prev_pos(server->launcher_query, qpos);
				memmove(server->launcher_query + prev, server->launcher_query + qpos, qlen - qpos + 1);
				server->launcher_cursor_pos = (int)prev;
			}
			server->launcher_sel = 0;
			update_launcher_ui(server);
			return true;
		} else if (s == XKB_KEY_Delete) {
			if (qpos < qlen) {
				size_t next = wm_utf8_next_pos(server->launcher_query, qpos, qlen);
				memmove(server->launcher_query + qpos, server->launcher_query + next, qlen - next + 1);
				server->launcher_sel = 0;
				update_launcher_ui(server);
			}
			return true;
		} else if (s == XKB_KEY_Return || s == XKB_KEY_KP_Enter) {
			int matches[MAX_LAUNCHER_APPS];
			int count = filter_launcher_apps(server, matches, MAX_LAUNCHER_APPS);
			if (count > 0 && server->launcher_sel < count) {
				if (launcher_is_emoji_mode(server)) launcher_copy_emoji(server, matches[server->launcher_sel]);
				else spawn_command_async(server, server->apps[matches[server->launcher_sel]].exec);
			}
			hide_launcher(server);
			return false;
		}
	}
	char utf8[16];
	int n = xkb_state_key_get_utf8(keyboard->wlr_keyboard->xkb_state, keycode, utf8, sizeof(utf8));
	if (n > 0 && (unsigned char)utf8[0] >= 0x20) {
		if (qlen + (size_t)n < sizeof(server->launcher_query)) {
			memmove(server->launcher_query + qpos + (size_t)n, server->launcher_query + qpos, qlen - qpos + 1);
			memcpy(server->launcher_query + qpos, utf8, (size_t)n);
			server->launcher_cursor_pos = (int)(qpos + (size_t)n);
			server->launcher_sel = 0;
			update_launcher_ui(server);
			return true;
		}
	}
	return false;
}

static bool process_desktop_rename_key(struct wm_server *server, struct wm_keyboard *keyboard, uint32_t keycode) {
	uint32_t modifiers = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
	xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
	size_t rlen = strlen(server->desktop_rename_buf);
	if (server->desktop_rename_pos < 0) server->desktop_rename_pos = 0;
	if ((size_t)server->desktop_rename_pos > rlen) server->desktop_rename_pos = (int)rlen;
	size_t rpos = (size_t)server->desktop_rename_pos;
	if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
		desktop_commit_rename(server);
		return false;
	}
	if (sym == XKB_KEY_Escape) {
		hide_desktop_rename(server);
		return false;
	}
	if ((modifiers & WLR_MODIFIER_CTRL) && (sym == XKB_KEY_a || sym == XKB_KEY_A || keycode == KEY_A + 8)) {
		server->desktop_rename_sel_all = (server->desktop_rename_buf[0] != '\0');
		render_desktop_rename_ui(server);
		return false;
	}
	bool is_ctrl_w = ((modifiers & WLR_MODIFIER_CTRL) &&
	                  (sym == XKB_KEY_w || sym == XKB_KEY_W || keycode == KEY_W + 8));
	if (is_ctrl_w || sym == XKB_KEY_BackSpace || keycode == KEY_BACKSPACE + 8) {
		if (server->desktop_rename_sel_all) {
			server->desktop_rename_buf[0] = '\0';
			server->desktop_rename_pos = 0;
			server->desktop_rename_sel_all = false;
		} else if (is_ctrl_w || (modifiers & WLR_MODIFIER_CTRL)) {
			size_t start = wm_word_prev_pos(server->desktop_rename_buf, rpos);
			memmove(server->desktop_rename_buf + start, server->desktop_rename_buf + rpos, rlen - rpos + 1);
			server->desktop_rename_pos = (int)start;
		} else if (rpos > 0) {
			size_t prev = wm_utf8_prev_pos(server->desktop_rename_buf, rpos);
			memmove(server->desktop_rename_buf + prev, server->desktop_rename_buf + rpos, rlen - rpos + 1);
			server->desktop_rename_pos = (int)prev;
		}
		render_desktop_rename_ui(server);
		return true;
	}
	if (sym == XKB_KEY_Delete) {
		if (server->desktop_rename_sel_all) {
			server->desktop_rename_buf[0] = '\0';
			server->desktop_rename_pos = 0;
			server->desktop_rename_sel_all = false;
			render_desktop_rename_ui(server);
			return true;
		} else if (rpos < rlen) {
			size_t next = wm_utf8_next_pos(server->desktop_rename_buf, rpos, rlen);
			memmove(server->desktop_rename_buf + rpos, server->desktop_rename_buf + next, rlen - next + 1);
			render_desktop_rename_ui(server);
			return true;
		}
		return false;
	}
	if (sym == XKB_KEY_Left) {
		server->desktop_rename_sel_all = false;
		server->desktop_rename_pos = (int)((modifiers & WLR_MODIFIER_CTRL)
			? wm_word_prev_pos(server->desktop_rename_buf, rpos)
			: wm_utf8_prev_pos(server->desktop_rename_buf, rpos));
		render_desktop_rename_ui(server);
		return true;
	}
	if (sym == XKB_KEY_Right) {
		server->desktop_rename_sel_all = false;
		server->desktop_rename_pos = (int)((modifiers & WLR_MODIFIER_CTRL)
			? wm_word_next_pos(server->desktop_rename_buf, rpos, rlen)
			: wm_utf8_next_pos(server->desktop_rename_buf, rpos, rlen));
		render_desktop_rename_ui(server);
		return true;
	}
	if (sym == XKB_KEY_Home) {
		server->desktop_rename_sel_all = false;
		server->desktop_rename_pos = 0;
		render_desktop_rename_ui(server);
		return true;
	}
	if (sym == XKB_KEY_End) {
		server->desktop_rename_sel_all = false;
		server->desktop_rename_pos = (int)rlen;
		render_desktop_rename_ui(server);
		return true;
	}
	if ((modifiers & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO)) == WLR_MODIFIER_CTRL &&
	    (sym == XKB_KEY_h || sym == XKB_KEY_H || keycode == KEY_H + 8 ||
	     sym == XKB_KEY_j || sym == XKB_KEY_J || keycode == KEY_J + 8 ||
	     sym == XKB_KEY_k || sym == XKB_KEY_K || keycode == KEY_K + 8 ||
	     sym == XKB_KEY_l || sym == XKB_KEY_L || keycode == KEY_L + 8)) {
		if (server->desktop_rename_sel_all) {
			server->desktop_rename_sel_all = false;
			render_desktop_rename_ui(server);
		}
		return false;
	}
	if (!(modifiers & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO))) {
		char u8[16];
		int ulen = xkb_state_key_get_utf8(keyboard->wlr_keyboard->xkb_state, keycode, u8, sizeof(u8));
		if (ulen > 0 && (unsigned char)u8[0] >= 0x20 && u8[0] != 0x7F && u8[0] != '/') {
			if (server->desktop_rename_sel_all) {
				server->desktop_rename_buf[0] = '\0';
				rlen = 0;
				rpos = 0;
				server->desktop_rename_pos = 0;
				server->desktop_rename_sel_all = false;
			}
			if (rlen + (size_t)ulen < sizeof(server->desktop_rename_buf) - 1) {
				memmove(server->desktop_rename_buf + rpos + (size_t)ulen, server->desktop_rename_buf + rpos, rlen - rpos + 1);
				memcpy(server->desktop_rename_buf + rpos, u8, (size_t)ulen);
				server->desktop_rename_pos = (int)(rpos + (size_t)ulen);
				render_desktop_rename_ui(server);
				return true;
			}
		}
	}
	return false;
}

static int ln_repeat_timer_cb(void *data) {
	struct wm_server *server = data;
	if (!server->ln_repeat_kb) return 0;
	bool rep = false;
	if (server->launcher_active) {
		rep = process_launcher_key(server, server->ln_repeat_kb, server->ln_repeat_keycode);
	} else if (server->desktop_rename_active) {
		rep = process_desktop_rename_key(server, server->ln_repeat_kb, server->ln_repeat_keycode);
	}
	if (rep) {
		int interval = (server->cfg.repeat_rate > 0) ? (1000 / server->cfg.repeat_rate) : 40;
		if (interval < 5) interval = 5;
		wl_event_source_timer_update(server->ln_repeat_timer, interval);
	}
	return 0;
}

static void kb_swallow_key(struct wm_keyboard *keyboard, uint32_t raw_keycode) {
	for (int i = 0; i < keyboard->swallowed_count; i++) {
		if (keyboard->swallowed_keys[i] == raw_keycode) return;
	}
	if (keyboard->swallowed_count < 32) {
		keyboard->swallowed_keys[keyboard->swallowed_count++] = raw_keycode;
	}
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
		for (int si = 0; si < keyboard->swallowed_count; si++) {
			if (keyboard->swallowed_keys[si] == event->keycode) {
				keyboard->swallowed_keys[si] = keyboard->swallowed_keys[--keyboard->swallowed_count];
				return;
			}
		}
	}

	if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		keyboard->pending_swallow_key = event->keycode;
		keyboard->has_pending_swallow = true;
	}

	if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED && server->session) {
		unsigned vt = 0;
		bool ctrl_alt = (modifiers & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) == (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT);
		for (int i = 0; i < nsyms; i++) {
			if (syms[i] >= XKB_KEY_XF86Switch_VT_1 && syms[i] <= XKB_KEY_XF86Switch_VT_12) {
				vt = (unsigned)(syms[i] - XKB_KEY_XF86Switch_VT_1 + 1);
				break;
			}
			if (ctrl_alt && syms[i] >= XKB_KEY_F1 && syms[i] <= XKB_KEY_F12) {
				vt = (unsigned)(syms[i] - XKB_KEY_F1 + 1);
				break;
			}
		}
		if (!vt && ctrl_alt && keyboard->wlr_keyboard->keymap) {
			const xkb_keysym_t *base_syms;
			int nbase = xkb_keymap_key_get_syms_by_level(
				keyboard->wlr_keyboard->keymap, keycode, 0, 0, &base_syms);
			for (int i = 0; i < nbase; i++) {
				if (base_syms[i] >= XKB_KEY_F1 && base_syms[i] <= XKB_KEY_F12) {
					vt = (unsigned)(base_syms[i] - XKB_KEY_F1 + 1);
					break;
				}
			}
		}
		if (vt > 0) {
			server->vt_saved_focus = focused_wm_toplevel(server);
			if (server->cursor) {
				server->vt_saved_cursor_x = server->cursor->x;
				server->vt_saved_cursor_y = server->cursor->y;
				server->vt_has_saved_cursor = true;
			}
			wlr_session_change_vt(server->session, vt);
			goto swallow_key;
		}
	}

	if (server->lock_active || server->lock_closing) {
		if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED && !server->lock_closing && !server->lock_verifying) {
			xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
			size_t plen = strlen(server->lock_pw_buf);
			if (server->lock_pw_pos < 0) server->lock_pw_pos = 0;
			if ((size_t)server->lock_pw_pos > plen) server->lock_pw_pos = (int)plen;
			size_t ppos = (size_t)server->lock_pw_pos;
			if ((modifiers & WLR_MODIFIER_CTRL) && (sym == XKB_KEY_BackSpace || sym == XKB_KEY_w || sym == XKB_KEY_W || keycode == KEY_W + 8)) {
				size_t start = wm_word_prev_pos(server->lock_pw_buf, ppos);
				memmove(server->lock_pw_buf + start, server->lock_pw_buf + ppos, plen - ppos + 1);
				server->lock_pw_pos = (int)start;
				server->lock_err[0] = '\0';
				render_lock_screen(server);
			} else if ((modifiers & WLR_MODIFIER_CTRL) && (sym == XKB_KEY_h || sym == XKB_KEY_H || keycode == KEY_H + 8)) {
				memset(server->lock_pw_buf, 0, sizeof(server->lock_pw_buf));
		server->lock_pw_pos = 0;
				server->lock_err[0] = '\0';
				render_lock_screen(server);
			} else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
				submit_lock_auth(server);
			} else if (sym == XKB_KEY_Tab) {
				server->lock_pw_show = !server->lock_pw_show;
				render_lock_screen(server);
			} else if (sym == XKB_KEY_Escape) {
				memset(server->lock_pw_buf, 0, sizeof(server->lock_pw_buf));
		server->lock_pw_pos = 0;
				server->lock_err[0] = '\0';
				render_lock_screen(server);
			} else if (sym == XKB_KEY_Left) {
				server->lock_pw_pos = (int)((modifiers & WLR_MODIFIER_CTRL)
					? wm_word_prev_pos(server->lock_pw_buf, ppos)
					: wm_utf8_prev_pos(server->lock_pw_buf, ppos));
				render_lock_screen(server);
			} else if (sym == XKB_KEY_Right) {
				server->lock_pw_pos = (int)((modifiers & WLR_MODIFIER_CTRL)
					? wm_word_next_pos(server->lock_pw_buf, ppos, plen)
					: wm_utf8_next_pos(server->lock_pw_buf, ppos, plen));
				render_lock_screen(server);
			} else if (sym == XKB_KEY_Home) {
				server->lock_pw_pos = 0;
				render_lock_screen(server);
			} else if (sym == XKB_KEY_End) {
				server->lock_pw_pos = (int)plen;
				render_lock_screen(server);
			} else if (sym == XKB_KEY_BackSpace) {
				if (ppos > 0) {
					size_t prev = wm_utf8_prev_pos(server->lock_pw_buf, ppos);
					memmove(server->lock_pw_buf + prev, server->lock_pw_buf + ppos, plen - ppos + 1);
					server->lock_pw_pos = (int)prev;
				}
				server->lock_err[0] = '\0';
				render_lock_screen(server);
			} else if (sym == XKB_KEY_Delete) {
				if (ppos < plen) {
					size_t next = wm_utf8_next_pos(server->lock_pw_buf, ppos, plen);
					memmove(server->lock_pw_buf + ppos, server->lock_pw_buf + next, plen - next + 1);
					server->lock_err[0] = '\0';
					render_lock_screen(server);
				}
			} else {
				char utf8[16];
				int n = xkb_state_key_get_utf8(keyboard->wlr_keyboard->xkb_state, keycode, utf8, sizeof(utf8));
				if (n > 0 && (unsigned char)utf8[0] >= 0x20) {
					if (plen + (size_t)n < sizeof(server->lock_pw_buf)) {
						memmove(server->lock_pw_buf + ppos + (size_t)n, server->lock_pw_buf + ppos, plen - ppos + 1);
						memcpy(server->lock_pw_buf + ppos, utf8, (size_t)n);
						server->lock_pw_pos = (int)(ppos + (size_t)n);
						server->lock_err[0] = '\0';
						render_lock_screen(server);
					}
				}
			}
		}
		goto swallow_key;
	}

	if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		for (int i = 0; i < nsyms; i++) {
			handled = handle_keybinding(server, modifiers, syms[i]);
			if (handled) break;
		}
		if (!handled && keyboard->wlr_keyboard->keymap) {
			const xkb_keysym_t *base_syms;
			int nbase = xkb_keymap_key_get_syms_by_level(
				keyboard->wlr_keyboard->keymap, keycode, 0, 0, &base_syms);
			for (int i = 0; i < nbase; i++) {
				handled = handle_keybinding(server, modifiers, base_syms[i]);
				if (handled) break;
			}
		}
	}
	if (handled) goto swallow_key;
	if (server->screenshot_mode && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		uint32_t mods = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
		if (sym == XKB_KEY_Escape) {
			hide_screenshot_ui(server);
			goto swallow_key;
		}
		if (sym == XKB_KEY_space) {
			execute_screenshot(server, false);
			goto swallow_key;
		}
		if ((mods & WLR_MODIFIER_CTRL) && (event->keycode == KEY_C || sym == XKB_KEY_c || sym == XKB_KEY_C)) {
			execute_screenshot(server, true);
			goto swallow_key;
		}
		goto swallow_key;
	}

	if (server->desktop_rename_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		if (process_desktop_rename_key(server, keyboard, keycode) && server->ln_repeat_timer) {
			server->ln_repeat_kb = keyboard;
			server->ln_repeat_keycode = keycode;
			wl_event_source_timer_update(server->ln_repeat_timer, server->cfg.repeat_delay);
		}
		goto swallow_key;
	}
	if (server->desktop_menu_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			hide_desktop_menu(server);
			goto swallow_key;
		}
	}
	if (is_desktop_shortcuts_active(server) &&
	    event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		bool dhandled = false;
		if ((modifiers & WLR_MODIFIER_CTRL) && (modifiers & WLR_MODIFIER_SHIFT) && (sym == XKB_KEY_N || sym == XKB_KEY_n)) {
			desktop_create_new(server, true);
			dhandled = true;
		} else if (modifiers & WLR_MODIFIER_CTRL) {
			if (sym == XKB_KEY_c || sym == XKB_KEY_C) { desktop_copy_selected(server, false); dhandled = true; }
			else if (sym == XKB_KEY_x || sym == XKB_KEY_X) { desktop_copy_selected(server, true); dhandled = true; }
			else if (sym == XKB_KEY_v || sym == XKB_KEY_V) { desktop_paste(server); dhandled = true; }
			else if (sym == XKB_KEY_a || sym == XKB_KEY_A) {
				for (int i = 0; i < server->desktop_item_count; i++) {
					server->desktop_items[i].selected = true;
					desktop_update_item_selection(server, i);
				}
				dhandled = true;
			}
		} else if (sym == XKB_KEY_Delete) {
			desktop_delete_selected(server);
			dhandled = true;
		} else if (sym == XKB_KEY_F2) {
			for (int i = 0; i < server->desktop_item_count; i++) {
				if (server->desktop_items[i].selected) { desktop_start_rename(server, i); break; }
			}
			dhandled = true;
		} else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
			for (int i = 0; i < server->desktop_item_count; i++) {
				if (server->desktop_items[i].selected) {
					desktop_open_item(server, server->desktop_items[i].full_path);
					dhandled = true;
					break;
				}
			}
		} else if (sym == XKB_KEY_Escape && (modifiers & (WLR_MODIFIER_LOGO | WLR_MODIFIER_ALT | WLR_MODIFIER_CTRL | WLR_MODIFIER_SHIFT)) == 0) {
			bool any_sel = false;
			for (int i = 0; i < server->desktop_item_count; i++) {
				if (server->desktop_items[i].selected) {
					server->desktop_items[i].selected = false;
					desktop_update_item_selection(server, i);
					any_sel = true;
				}
			}
			if (any_sel) dhandled = true;
		}
		if (dhandled) return;
	}

	if (server->pk_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			cancel_polkit_auth(server);
			goto swallow_key;
		}
		if (server->pk_verifying) return;
		if (sym == XKB_KEY_Return) {
			submit_polkit_auth(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_Tab) {
			server->pk_pw_show = !server->pk_pw_show;
			render_polkit_modal(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_BackSpace) {
			size_t plen = strlen(server->pk_pw_buf);
			if (modifiers & WLR_MODIFIER_CTRL) server->pk_pw_buf[0] = '\0';
			else if (plen > 0) server->pk_pw_buf[plen - 1] = '\0';
			render_polkit_modal(server);
			goto swallow_key;
		}
		char utf8[16];
		int n = xkb_state_key_get_utf8(keyboard->wlr_keyboard->xkb_state, keycode, utf8, sizeof(utf8));
		if (n > 0 && (unsigned char)utf8[0] >= 0x20) {
			size_t plen = strlen(server->pk_pw_buf);
			if (plen + (size_t)n < sizeof(server->pk_pw_buf)) {
				strcat(server->pk_pw_buf, utf8);
				render_polkit_modal(server);
			}
		}
		goto swallow_key;
	}
	if (server->pm_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			hide_power_menu(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_1) {
			execute_power_menu_choice(server, 0);
			goto swallow_key;
		} else if (sym == XKB_KEY_2) {
			execute_power_menu_choice(server, 1);
			goto swallow_key;
		} else if (sym == XKB_KEY_3) {
			execute_power_menu_choice(server, 2);
			goto swallow_key;
		} else if (sym == XKB_KEY_Up || sym == XKB_KEY_ISO_Left_Tab) {
			server->pm_sel = (server->pm_sel < 0) ? 2 : (server->pm_sel + 2) % 3;
			render_power_menu_ui(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_Down || sym == XKB_KEY_Tab) {
			server->pm_sel = (server->pm_sel < 0) ? 0 : (server->pm_sel + 1) % 3;
			render_power_menu_ui(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_Return) {
			if (server->pm_sel >= 0 && server->pm_sel < 3) execute_power_menu_choice(server, server->pm_sel);
			goto swallow_key;
		}
		goto swallow_key;
	}
	if (server->wifi_pw_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			hide_wifi_pw_modal(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_Return) {
			submit_wifi_pw(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_Tab) {
			server->wifi_pw_show = !server->wifi_pw_show;
			render_wifi_pw_modal(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_BackSpace) {
			size_t plen = strlen(server->wifi_pw_buf);
			if (modifiers & WLR_MODIFIER_CTRL) server->wifi_pw_buf[0] = '\0';
			else if (plen > 0) server->wifi_pw_buf[plen - 1] = '\0';
			render_wifi_pw_modal(server);
			goto swallow_key;
		}
		char utf8[16];
		int n = xkb_state_key_get_utf8(keyboard->wlr_keyboard->xkb_state, keycode, utf8, sizeof(utf8));
		if (n > 0 && (unsigned char)utf8[0] >= 0x20) {
			size_t plen = strlen(server->wifi_pw_buf);
			if (plen + (size_t)n < sizeof(server->wifi_pw_buf)) {
				strcat(server->wifi_pw_buf, utf8);
				render_wifi_pw_modal(server);
			}
		}
		goto swallow_key;
	}
	if (server->min_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		struct wm_toplevel *items[16];
		int cnt = collect_minimized_toplevels(server, items, 16);
		int show_cnt = cnt > 8 ? 8 : cnt;
		if (sym == XKB_KEY_Escape) {
			hide_minimized_menu(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_Up || sym == XKB_KEY_k ||
		           sym == XKB_KEY_ISO_Left_Tab || ((modifiers & WLR_MODIFIER_SHIFT) && sym == XKB_KEY_Tab)) {
			if (show_cnt > 0) {
				server->min_sel = (server->min_sel + show_cnt - 1) % show_cnt;
				render_minimized_menu_ui(server);
			}
			goto swallow_key;
		} else if (sym == XKB_KEY_Down || sym == XKB_KEY_j || sym == XKB_KEY_Tab) {
			if (show_cnt > 0) {
				server->min_sel = (server->min_sel + 1) % show_cnt;
				render_minimized_menu_ui(server);
			}
			goto swallow_key;
		} else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter || sym == XKB_KEY_space) {
			if (show_cnt > 0 && server->min_sel >= 0 && server->min_sel < show_cnt) {
				struct wm_toplevel *target = items[server->min_sel];
				hide_minimized_menu(server);
				struct wm_output *tout = output_for_toplevel(target);
				if (tout && target->workspace != tout->active_ws) switch_workspace(server, tout, target->workspace);
				focus_toplevel(target);
			} else {
				hide_minimized_menu(server);
			}
			goto swallow_key;
		} else if (sym == XKB_KEY_Delete || sym == XKB_KEY_BackSpace) {
			if (show_cnt > 0 && server->min_sel >= 0 && server->min_sel < show_cnt) {
				close_toplevel_animated(items[server->min_sel]);
				render_minimized_menu_ui(server);
			}
			goto swallow_key;
		}
	}
	if (server->sys_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			hide_sys_panel(server);
			goto swallow_key;
		}
	}
	if (server->vol_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			hide_volume_panel(server);
			goto swallow_key;
		}
	}
	if (server->cal_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			hide_calendar_panel(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_Left) {
			server->cal_month--;
			if (server->cal_month < 1) { server->cal_month = 12; server->cal_year--; }
			render_calendar_panel_ui(server);
			goto swallow_key;
		} else if (sym == XKB_KEY_Right) {
			server->cal_month++;
			if (server->cal_month > 12) { server->cal_month = 1; server->cal_year++; }
			render_calendar_panel_ui(server);
			goto swallow_key;
		}
	}
	if (server->cc_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			hide_control_center(server);
			goto swallow_key;
		}
	}
	if (server->tray_menu_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			hide_tray_menu(server);
			goto swallow_key;
		}
	}
	if (server->color_picker_mode && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		xkb_keysym_t sym = xkb_state_key_get_one_sym(keyboard->wlr_keyboard->xkb_state, keycode);
		if (sym == XKB_KEY_Escape) {
			server->color_picker_mode = false;
			restore_cursor_after_screenshot(server);
		}
		goto swallow_key;
	}
	if (server->launcher_active && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		if (process_launcher_key(server, keyboard, keycode) && server->ln_repeat_timer) {
			server->ln_repeat_kb = keyboard;
			server->ln_repeat_keycode = keycode;
			wl_event_source_timer_update(server->ln_repeat_timer, server->cfg.repeat_delay);
		}
		goto swallow_key;
	}

	keyboard->has_pending_swallow = false;
	if (keyboard->wlr_keyboard->repeat_info.rate != server->cfg.repeat_rate ||
	    keyboard->wlr_keyboard->repeat_info.delay != server->cfg.repeat_delay) {
		wlr_keyboard_set_repeat_info(
			keyboard->wlr_keyboard,
			server->cfg.repeat_rate,
			server->cfg.repeat_delay
		);
	}
	wlr_seat_set_keyboard(seat, keyboard->wlr_keyboard);
	wlr_seat_keyboard_notify_key(seat, event->time_msec, event->keycode, event->state);
	return;

swallow_key:
	keyboard->has_pending_swallow = false;
	if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		kb_swallow_key(keyboard, event->keycode);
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
	struct xkb_rule_names rules = {
		.layout = "us,ru",
	};
	struct xkb_keymap *keymap =
		xkb_keymap_new_from_names(context, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (!keymap) {
		keymap = xkb_keymap_new_from_names(context, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
	}
	wlr_keyboard_set_keymap(wlr_keyboard, keymap);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
	wlr_keyboard_set_repeat_info(wlr_keyboard, server->cfg.repeat_rate, server->cfg.repeat_delay);
	if (server->kb_layout != 0 && wlr_keyboard->keymap && xkb_keymap_num_layouts(wlr_keyboard->keymap) > 1) {
		set_keyboard_layout_group(server, wlr_keyboard, server->kb_layout % xkb_keymap_num_layouts(wlr_keyboard->keymap));
	}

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

	if (focused_client == event->seat_client) {
		server->client_cursor_hidden = (event->surface == NULL);
		if (server->cursor_mode == CURSOR_PASSTHROUGH && !server->color_picker_mode && !server->screenshot_mode && !server->ss_cursor_hidden) {
			wlr_cursor_set_surface(server->cursor, event->surface, event->hotspot_x, event->hotspot_y);
		}
	}
}

static void seat_request_set_cursor_shape(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, request_set_cursor_shape);
	struct wlr_cursor_shape_manager_v1_request_set_shape_event *event = data;
	if (event->seat_client == server->seat->pointer_state.focused_client) {
		server->client_cursor_hidden = false;
		if (server->cursor_mode == CURSOR_PASSTHROUGH && !server->color_picker_mode && !server->screenshot_mode && !server->ss_cursor_hidden) {
			wlr_cursor_set_xcursor(
				server->cursor,
				server->cursor_mgr,
				wlr_cursor_shape_v1_name(event->shape)
			);
		}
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

static void seat_request_start_drag(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, request_start_drag);
	struct wlr_seat_request_start_drag_event *event = data;
	if (server->lock_active || server->lock_closing) return;
	if (wlr_seat_validate_pointer_grab_serial(server->seat, event->origin, event->serial)) {
		wlr_seat_start_pointer_drag(server->seat, event->drag, event->serial);
		return;
	}
	wlr_log(WLR_DEBUG, "Ignoring request_start_drag: invalid serial");
}

static void seat_start_drag(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, start_drag);
	struct wlr_drag *drag = data;
	if (drag && drag->icon && server->drag_icon_tree) {
		wlr_scene_drag_icon_create(server->drag_icon_tree, drag->icon);
		wlr_scene_node_set_position(&server->drag_icon_tree->node,
			(int)llround(server->cursor->x), (int)llround(server->cursor->y));
		wlr_scene_node_raise_to_top(&server->drag_icon_tree->node);
	}
	process_cursor_motion(server, (uint32_t)monotonic_ms());
	wlr_seat_pointer_notify_frame(server->seat);
	wl_display_flush_clients(server->wl_display);
}

static void send_offws_frame_done_iter(struct wlr_surface *surface, int sx, int sy, void *data) {
	(void)sx;
	(void)sy;
	const struct timespec *now = data;
	wlr_surface_send_frame_done(surface, now);
}

static void handle_session_active(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_server *server = wl_container_of(listener, server, session_active);
	if (!server->session) return;
	wlr_log(WLR_INFO, "session active=%d", server->session->active);
	if (!server->session->active) {
		server->ln_repeat_kb = NULL;
		if (server->ln_repeat_timer) wl_event_source_timer_update(server->ln_repeat_timer, 0);
		if (server->anim_timer) wl_event_source_timer_update(server->anim_timer, 0);
		if (server->cursor && !server->vt_has_saved_cursor) {
			server->vt_saved_cursor_x = server->cursor->x;
			server->vt_saved_cursor_y = server->cursor->y;
			server->vt_has_saved_cursor = true;
		}
		server->cursor_mode = CURSOR_PASSTHROUGH;
		server->grabbed_toplevel = NULL;
		if (!server->vt_saved_focus) {
			server->vt_saved_focus = focused_wm_toplevel(server);
		}
		{
			const char *fapp = (server->vt_saved_focus && server->vt_saved_focus->xdg_toplevel && server->vt_saved_focus->xdg_toplevel->app_id) ? server->vt_saved_focus->xdg_toplevel->app_id : "NULL";
			wlr_log(WLR_INFO, "vt save focus=%s", fapp);
		}
		wlr_seat_keyboard_notify_clear_focus(server->seat);
		wlr_seat_pointer_clear_focus(server->seat);
		return;
	}
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (out->wlr_output) {
			wlr_output_schedule_frame(out->wlr_output);
		}
		update_output_bar(server, out);
	}
	if (server->cursor) {
		if (server->vt_has_saved_cursor) {
			wlr_cursor_warp_closest(server->cursor, NULL, server->vt_saved_cursor_x, server->vt_saved_cursor_y);
			server->vt_has_saved_cursor = false;
		}
		if (server->cursor_mgr) {
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
		}
		process_cursor_motion(server, (uint32_t)monotonic_ms());
	}
	struct wlr_keyboard *kb = wlr_seat_get_keyboard(server->seat);
	if (kb) {
		wlr_seat_keyboard_notify_modifiers(server->seat, &kb->modifiers);
	}
	struct wm_toplevel *vt_tl;
	bool cleared_orphans = false;
	wl_list_for_each(vt_tl, &server->toplevels, link) {
		if (!vt_tl->output && vt_tl->vt_saved_output_name[0]) {
			vt_tl->vt_saved_output_name[0] = '\0';
			cleared_orphans = true;
		}
	}
	if (cleared_orphans) {
		layout_tiling(server, focused_wm_toplevel(server));
	}
	struct wm_toplevel *restore = server->vt_saved_focus;
	server->vt_saved_focus = NULL;
	if (restore && !server->show_desktop_active) {
		struct wm_toplevel *t;
		bool found = false;
		wl_list_for_each(t, &server->toplevels, link) {
			if (t == restore && !t->minimized && !t->closing) {
				found = true;
				break;
			}
		}
		if (found) {
			struct wm_output *ro = output_for_toplevel(restore);
			if (ro && restore->workspace == ro->active_ws) {
				const char *fapp = (restore->xdg_toplevel && restore->xdg_toplevel->app_id) ? restore->xdg_toplevel->app_id : "?";
				wlr_log(WLR_INFO, "vt restore focus=%s", fapp);
				focus_toplevel_ex(restore, false);
			}
		}
	}
	if (server->anim_running && server->anim_timer) {
		clock_gettime(CLOCK_MONOTONIC, &server->last_anim_time);
		wl_event_source_timer_update(server->anim_timer, ANIM_TICK_MS);
	}
}

static void output_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_output *output = wl_container_of(listener, output, frame);
	struct wm_server *server = output->server;
	if (server->session && !server->session->active) return;
	struct wlr_scene_output *scene_output =
		wlr_scene_get_scene_output(server->scene, output->wlr_output);

	bool fs_out = output_has_fullscreen(server, output);
	if (server->overview_mode) {
		struct wm_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (t->minimized || t->closing) continue;
			struct wm_output *tout = output_for_toplevel(t);
			if (!tout || output_has_fullscreen(server, tout)) continue;
			double sc = (t->ov_win_scale > 0.05) ? t->ov_win_scale : tout->ov_scale;
			if (sc > 0.05) {
				apply_overview_scale(t, sc);
			}
		}
	}

	if (server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE && server->grabbed_toplevel->scene_tree) {
		wlr_scene_node_raise_to_top(&server->grabbed_toplevel->scene_tree->node);
		raise_overlays(server);
	}
	if (server->warmth_tree && output->warmth_rect && output->warmth_rect->node.enabled && !output->ss_freeze_node) {
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
	if (!fs_out && server->screenshot_mode) {
		if (output->ss_freeze_node) wlr_scene_node_raise_to_top(&output->ss_freeze_node->node);
		if (server->ss_tree && server->ss_tree->node.enabled) wlr_scene_node_raise_to_top(&server->ss_tree->node);
	}

	if (server->anim_running && !all_outputs_fullscreen(server)) {
		struct timespec ts_now;
		clock_gettime(CLOCK_MONOTONIC, &ts_now);
		double elapsed = (ts_now.tv_sec - server->last_anim_time.tv_sec) +
			(ts_now.tv_nsec - server->last_anim_time.tv_nsec) / 1e9;
		if (elapsed >= 0.004) {
			anim_timer_cb(server);
			if (server->anim_running) wl_event_source_timer_update(server->anim_timer, ANIM_TICK_MS);
		}
	}

	wlr_scene_output_commit(scene_output, NULL);

	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_scene_output_send_frame_done(scene_output, &now);
	bool send_occluded = true;
	if (fs_out) {
		double off_dt = (now.tv_sec - output->last_fs_off_frame.tv_sec) +
			(now.tv_nsec - output->last_fs_off_frame.tv_nsec) / 1e9;
		if (off_dt < 0.25) {
			send_occluded = false;
		} else {
			output->last_fs_off_frame = now;
		}
	}
	if (send_occluded) {
		struct wm_toplevel *ot;
		wl_list_for_each(ot, &server->toplevels, link) {
			bool ot_hidden = (!ot->scene_tree || !ot->scene_tree->node.enabled);
			if (!ot->minimized && !ot->closing && ot->xdg_toplevel && ot->xdg_toplevel->base &&
			    ot->xdg_toplevel->base->surface && ot->xdg_toplevel->base->surface->mapped &&
			    output_for_toplevel(ot) == output &&
			    (ot->workspace != output->active_ws || (fs_out && !ot->is_fullscreen && ot_hidden))) {
				wlr_xdg_surface_for_each_surface(ot->xdg_toplevel->base, send_offws_frame_done_iter, &now);
			}
		}
	}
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
	if (!server->warmth_tree) {
		server->warmth_tree = wlr_scene_tree_create(&server->scene->tree);
	}
	if (!out->warmth_rect) {
		out->warmth_rect = wlr_scene_rect_create(server->warmth_tree, ob.width, ob.height, premul);
	} else {
		wlr_scene_rect_set_size(out->warmth_rect, ob.width, ob.height);
		wlr_scene_rect_set_color(out->warmth_rect, premul);
	}
	wlr_scene_node_set_position(&out->warmth_rect->node, ob.x, ob.y);
	wlr_scene_node_set_enabled(&out->warmth_rect->node, true);
	wlr_scene_node_raise_to_top(&server->warmth_tree->node);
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

static void center_cursor_on_startup_output(struct wm_server *server) {
	if (!server || !server->cursor || !server->output_layout) return;
	struct wm_output *target = NULL;
	struct wm_output *rightmost = NULL;
	double max_x = -1e18;
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (!out->wlr_output || !out->wlr_output->enabled) continue;
		struct wlr_box ob = {0};
		wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
		if (ob.width <= 0 || ob.height <= 0) continue;
		if (out->wlr_output->name && strcmp(out->wlr_output->name, "HDMI-A-1") == 0) {
			target = out;
			break;
		}
		if ((double)ob.x + ob.width > max_x) {
			max_x = (double)ob.x + ob.width;
			rightmost = out;
		}
	}
	if (!target) target = rightmost;
	if (!target) return;
	struct wlr_box tb = {0};
	wlr_output_layout_get_box(server->output_layout, target->wlr_output, &tb);
	if (tb.width <= 0 || tb.height <= 0) return;
	wlr_cursor_warp(server->cursor, NULL, tb.x + tb.width / 2.0, tb.y + tb.height / 2.0);
	if (server->cursor_mgr) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "default");
	}
	process_cursor_motion(server, (uint32_t)monotonic_ms());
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
		layout_tiling(server, focused_wm_toplevel(server));
		update_output_manager_config(server);
		if (!server->user_pointer_active) center_cursor_on_startup_output(server);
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
	layout_tiling(output->server, focused_wm_toplevel(output->server));
}

static void ss_freeze_apply_idle(void *data) {
	struct wm_server *server = data;
	server->ss_freeze_idle_pending = false;
	if (!server->screenshot_mode) return;
	struct wm_output *out;
	wl_list_for_each(out, &server->outputs, link) {
		if (out->wlr_output && out->wlr_output->enabled && out->ss_freeze_pending) {
			return;
		}
	}
	if (server->ss_freeze_timer) {
		wl_event_source_timer_update(server->ss_freeze_timer, 0);
	}
	wl_list_for_each(out, &server->outputs, link) {
		if (!out->ss_freeze_raw || out->ss_freeze_node) continue;
		int bw = out->ss_freeze_w, bh = out->ss_freeze_h;
		struct wm_pixel_buffer *pbuf = calloc(1, sizeof(*pbuf));
		if (!pbuf) continue;
		wlr_buffer_init(&pbuf->base, &pixel_buffer_impl, bw, bh);
		pbuf->data = out->ss_freeze_raw;
		pbuf->width = bw;
		pbuf->height = bh;
		pbuf->stride = (size_t)bw * 4;
		out->ss_freeze_buf = &pbuf->base;
		struct wlr_box ob = {0};
		wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
		out->ss_freeze_node = wlr_scene_buffer_create(&server->scene->tree, out->ss_freeze_buf);
		if (out->ss_freeze_node) {
			wlr_scene_node_set_position(&out->ss_freeze_node->node, ob.x, ob.y);
			if (ob.width > 0 && ob.height > 0) {
				wlr_scene_buffer_set_dest_size(out->ss_freeze_node, ob.width, ob.height);
			}
			wlr_scene_node_raise_to_top(&out->ss_freeze_node->node);
		}
		wlr_output_schedule_frame(out->wlr_output);
	}
	if (server->ss_tree) {
		wlr_scene_node_set_enabled(&server->ss_tree->node, true);
		wlr_scene_node_raise_to_top(&server->ss_tree->node);
		update_screenshot_ui(server);
	}
	server->ss_cursor_hidden = false;
	if (server->warmth_tree && server->cfg.color_temp > 0 && server->cfg.color_temp < 6500) {
		wlr_scene_node_set_enabled(&server->warmth_tree->node, true);
		wlr_scene_node_raise_to_top(&server->warmth_tree->node);
	}
	wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "crosshair");
}

static void output_commit_cb(struct wl_listener *listener, void *data) {
	struct wm_output *output = wl_container_of(listener, output, commit);
	const struct wlr_output_event_commit *event = data;
	if (event && event->state && event->state->buffer) {
		output_commit_screencast(output, event->state->buffer);
		if (output->ss_freeze_pending) {
			output->ss_freeze_pending = false;
			struct wm_server *server = output->server;
			if (server->screenshot_mode && !output->ss_freeze_raw) {
				struct wlr_buffer *buf = event->state->buffer;
				struct wlr_texture *tex = wlr_texture_from_buffer(server->renderer, buf);
				if (tex) {
					int bw = buf->width, bh = buf->height;
					size_t stride = (size_t)bw * 4;
					uint8_t *raw = malloc((size_t)bh * stride);
					if (raw) {
						struct wlr_texture_read_pixels_options opts = {
							.data = raw,
							.format = DRM_FORMAT_ARGB8888,
							.stride = (uint32_t)stride,
						};
						bool ok = wlr_texture_read_pixels(tex, &opts);
						if (!ok) {
							opts.format = DRM_FORMAT_XRGB8888;
							ok = wlr_texture_read_pixels(tex, &opts);
						}
						if (ok) {
							size_t npix = (size_t)bw * (size_t)bh;
							for (size_t pi = 0; pi < npix; pi++) raw[pi * 4 + 3] = 0xFF;
							output->ss_freeze_raw = raw;
							output->ss_freeze_w = bw;
							output->ss_freeze_h = bh;
							bool any_pending = false;
							struct wm_output *o;
							wl_list_for_each(o, &server->outputs, link) {
								if (o->wlr_output && o->wlr_output->enabled && o->ss_freeze_pending) {
									any_pending = true;
									break;
								}
							}
							if (!any_pending && !server->ss_freeze_idle_pending) {
								server->ss_freeze_idle_pending = true;
								wl_event_loop_add_idle(
									wl_display_get_event_loop(server->wl_display),
									ss_freeze_apply_idle, server
								);
							}
						} else {
							free(raw);
						}
					}
					wlr_texture_destroy(tex);
				}
			}
		}
		if (output->cp_pick_pending) {
			output->cp_pick_pending = false;
			struct wm_server *server = output->server;
			if (server->cp_capturing) {
				bool picked = false;
				int cr = 0, cg = 0, cb = 0;
				struct wlr_buffer *buf = event->state->buffer;
				struct wlr_texture *tex = wlr_texture_from_buffer(server->renderer, buf);
				if (tex && buf->width > 0 && buf->height > 0) {
					int bw = buf->width, bh = buf->height;
					size_t stride = (size_t)bw * 4;
					uint8_t *raw = malloc((size_t)bh * stride);
					if (raw) {
						struct wlr_texture_read_pixels_options opts = {
							.data = raw,
							.format = DRM_FORMAT_ARGB8888,
							.stride = (uint32_t)stride,
						};
						bool ok = wlr_texture_read_pixels(tex, &opts);
						if (!ok) {
							opts.format = DRM_FORMAT_XRGB8888;
							ok = wlr_texture_read_pixels(tex, &opts);
						}
						if (ok) {
							struct wlr_box ob = {0};
							wlr_output_layout_get_box(server->output_layout, output->wlr_output, &ob);
							int lw = ob.width > 0 ? ob.width : bw;
							int lh = ob.height > 0 ? ob.height : bh;
							int lx = server->cp_pick_x - ob.x;
							int ly = server->cp_pick_y - ob.y;
							if (lx < 0) lx = 0;
							if (lx >= lw) lx = lw - 1;
							if (ly < 0) ly = 0;
							if (ly >= lh) ly = lh - 1;
							double u = ((double)lx + 0.5) / (double)lw;
							double v = ((double)ly + 0.5) / (double)lh;
							double bu = u, bv = v;
							switch (output->wlr_output->transform) {
							case WL_OUTPUT_TRANSFORM_90:          bu = 1.0 - v; bv = u;       break;
							case WL_OUTPUT_TRANSFORM_180:         bu = 1.0 - u; bv = 1.0 - v; break;
							case WL_OUTPUT_TRANSFORM_270:         bu = v;       bv = 1.0 - u; break;
							case WL_OUTPUT_TRANSFORM_FLIPPED:     bu = 1.0 - u; bv = v;       break;
							case WL_OUTPUT_TRANSFORM_FLIPPED_90:  bu = 1.0 - v; bv = 1.0 - u; break;
							case WL_OUTPUT_TRANSFORM_FLIPPED_180: bu = u;       bv = 1.0 - v; break;
							case WL_OUTPUT_TRANSFORM_FLIPPED_270: bu = v;       bv = u;       break;
							default: break;
							}
							int bx = (int)(bu * (double)bw);
							int by = (int)(bv * (double)bh);
							if (bx < 0) bx = 0;
							if (bx >= bw) bx = bw - 1;
							if (by < 0) by = 0;
							if (by >= bh) by = bh - 1;
							const uint8_t *p = raw + ((size_t)by * (size_t)bw + (size_t)bx) * 4;
							cr = p[2];
							cg = p[1];
							cb = p[0];
							int raw_r = cr, raw_g = cg, raw_b = cb;
							if (server->warmth_tree && server->warmth_tree->node.enabled &&
							    output->warmth_rect && output->warmth_rect->node.enabled &&
							    server->cfg.color_temp > 0 && server->cfg.color_temp < 6500) {
								float strength = (float)(6500 - server->cfg.color_temp) / 4500.0f;
								if (strength < 0.0f) strength = 0.0f;
								if (strength > 1.0f) strength = 1.0f;
								float a = strength * 0.22f;
								if (a > 0.0f && a < 1.0f) {
									float inv = 1.0f / (1.0f - a);
									float fr = ((float)cr / 255.0f - 1.0f * a) * inv;
									float fg = ((float)cg / 255.0f - 0.58f * a) * inv;
									float fb = ((float)cb / 255.0f - 0.16f * a) * inv;
									if (fr < 0.0f) fr = 0.0f;
									if (fr > 1.0f) fr = 1.0f;
									if (fg < 0.0f) fg = 0.0f;
									if (fg > 1.0f) fg = 1.0f;
									if (fb < 0.0f) fb = 0.0f;
									if (fb > 1.0f) fb = 1.0f;
									cr = (int)llround(fr * 255.0f);
									cg = (int)llround(fg * 255.0f);
									cb = (int)llround(fb * 255.0f);
								}
							}
							wlr_log(WLR_INFO,
								"ColorPicker: out=%s cursor=(%d,%d) ob=(%d,%d %dx%d) buf=%dx%d tf=%d px=(%d,%d) fmt=0x%x raw=#%02x%02x%02x final=#%02x%02x%02x ct=%d",
								output->wlr_output && output->wlr_output->name ? output->wlr_output->name : "?",
								server->cp_pick_x, server->cp_pick_y,
								ob.x, ob.y, ob.width, ob.height,
								bw, bh, (int)output->wlr_output->transform,
								bx, by, opts.format,
								raw_r, raw_g, raw_b, cr, cg, cb, server->cfg.color_temp);
							picked = true;
						}
						free(raw);
					}
				}
				if (tex) wlr_texture_destroy(tex);
				cp_finish_capture(server, cr, cg, cb, picked);
			}
		}
	}
}

static void output_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_output *output = wl_container_of(listener, output, destroy);
	struct wm_server *server = output->server;
	if (server->desktop_output == output) server->desktop_output = NULL;
	for (int i = 0; i < 8; i++) {
		if (server->sc_sessions[i].active && server->sc_sessions[i].output == output) {
			sc_stop_session(server, i);
		}
	}
	wl_list_remove(&output->frame.link);
	wl_list_remove(&output->commit.link);
	wl_list_remove(&output->request_state.link);
	wl_list_remove(&output->destroy.link);
	if (output->ss_freeze_node) wlr_scene_node_destroy(&output->ss_freeze_node->node);
	if (output->ss_freeze_buf) { wlr_buffer_drop(output->ss_freeze_buf); output->ss_freeze_buf = NULL; output->ss_freeze_raw = NULL; }
	else { free(output->ss_freeze_raw); output->ss_freeze_raw = NULL; }
	if (output->warmth_rect) wlr_scene_node_destroy(&output->warmth_rect->node);
	if (output->bar_node) wlr_scene_node_destroy(&output->bar_node->node);
	if (output->desktop_tree) {
		wlr_scene_node_destroy(&output->desktop_tree->node);
		output->desktop_tree = NULL;
	}
	for (int di = 0; di < server->desktop_item_count; di++) {
		if (server->desktop_items[di].output == output) {
			server->desktop_items[di].output = NULL;
			server->desktop_items[di].tree = NULL;
		}
	}
	if (output->ws_canvas_tree) wlr_scene_node_destroy(&output->ws_canvas_tree->node);
	if (output->wp_buf) wlr_buffer_unlock(output->wp_buf);
	const char *out_name = (output->wlr_output && output->wlr_output->name) ? output->wlr_output->name : NULL;
	if (out_name && out_name[0]) {
		int slot = -1;
		for (int i = 0; i < 8; i++) {
			if (server->saved_outputs[i].valid && strcmp(server->saved_outputs[i].name, out_name) == 0) {
				slot = i;
				break;
			}
		}
		if (slot < 0) {
			for (int i = 0; i < 8; i++) {
				if (!server->saved_outputs[i].valid) {
					slot = i;
					break;
				}
			}
		}
		if (slot >= 0) {
			memset(&server->saved_outputs[slot], 0, sizeof(server->saved_outputs[slot]));
			snprintf(server->saved_outputs[slot].name, sizeof(server->saved_outputs[slot].name), "%s", out_name);
			server->saved_outputs[slot].active_ws = output->active_ws;
			server->saved_outputs[slot].tiling_mode = output->tiling_mode;
			server->saved_outputs[slot].scroll_x = output->scroll_x;
			server->saved_outputs[slot].target_scroll_x = output->target_scroll_x;
			for (int w = 0; w < MAX_WORKSPACES; w++) {
				server->saved_outputs[slot].ws_scroll_x[w] = output->ws_scroll_x[w];
			}
			server->saved_outputs[slot].valid = true;
			wlr_log(WLR_INFO, "saved output %s ws=%d tile=%d scroll=%.1f tgt=%.1f",
				out_name, output->active_ws, output->tiling_mode ? 1 : 0,
				output->scroll_x, output->target_scroll_x);
		}
	}
	bool session_paused = (server->session && !server->session->active);
	struct wm_toplevel *tl;
	wl_list_for_each(tl, &server->toplevels, link) {
		if (out_name && out_name[0] && tl->vt_saved_output_name[0] == '\0') {
			if (tl->output == output || (!tl->output && output_for_toplevel(tl) == output)) {
				snprintf(tl->vt_saved_output_name, sizeof(tl->vt_saved_output_name), "%s", out_name);
			}
		}
		if (tl->output == output) {
			tl->output = NULL;
		}
	}
	wl_list_remove(&output->link);
	if (server->ov_output == output) server->ov_output = NULL;
	if (!session_paused) {
		struct wm_output *fallback = !wl_list_empty(&server->outputs) ? wl_container_of(server->outputs.next, fallback, link) : NULL;
		wl_list_for_each(tl, &server->toplevels, link) {
			if (!tl->output && !tl->vt_saved_output_name[0]) tl->output = fallback;
		}
	}
	free(output);
	update_output_manager_config(server);
	if (!session_paused) {
		layout_tiling(server, focused_wm_toplevel(server));
		dump_windows_state(server);
	}
}

static void apply_output_config_mode_ex(struct wm_server *server, struct wlr_output *wlr_output, bool force_commit) {
	int target_w = server->cfg.output_w;
	int target_h = server->cfg.output_h;
	int target_hz = server->cfg.output_refresh_mhz;
	float scale = server->cfg.output_scale;
	enum wl_output_transform tr = server->cfg.output_transform;

	for (int i = 0; i < server->cfg.output_cfg_count; i++) {
		if (strcmp(server->cfg.output_cfgs[i].name, wlr_output->name) == 0) {
			if (server->cfg.output_cfgs[i].w > 0 && server->cfg.output_cfgs[i].h > 0) {
				target_w = server->cfg.output_cfgs[i].w;
				target_h = server->cfg.output_cfgs[i].h;
				target_hz = server->cfg.output_cfgs[i].refresh_mhz;
			}
			scale = server->cfg.output_cfgs[i].scale;
			tr = server->cfg.output_cfgs[i].transform;
			break;
		}
	}

	struct wlr_output_mode *chosen_mode = NULL;
	if (target_w > 0 && target_h > 0) {
		int best_diff = 0x7fffffff;
		struct wlr_output_mode *m;
		wl_list_for_each(m, &wlr_output->modes, link) {
			if (m->width != target_w || m->height != target_h) continue;
			int diff = (target_hz > 0) ? abs(m->refresh - target_hz) : -m->refresh;
			if (!chosen_mode || (target_hz > 0 ? diff < best_diff : m->refresh > chosen_mode->refresh)) {
				chosen_mode = m;
				best_diff = diff;
			}
		}
	} else {
		chosen_mode = wlr_output_preferred_mode(wlr_output);
	}

	bool same_mode = false;
	if (chosen_mode) {
		same_mode = (wlr_output->current_mode == chosen_mode);
	} else if (target_w > 0 && target_h > 0) {
		same_mode = (wlr_output->width == target_w && wlr_output->height == target_h &&
		             (target_hz <= 0 || abs(wlr_output->refresh - target_hz) <= 500));
	} else {
		same_mode = true;
	}
	if (!force_commit && wlr_output->enabled && same_mode &&
	    fabsf(wlr_output->scale - scale) < 0.001f &&
	    wlr_output->transform == tr) {
		return;
	}

	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	wlr_output_state_set_scale(&state, scale);
	wlr_output_state_set_transform(&state, tr);

	if (chosen_mode != NULL) {
		wlr_output_state_set_mode(&state, chosen_mode);
	} else if (target_w > 0 && target_h > 0) {
		wlr_output_state_set_custom_mode(&state, target_w, target_h, target_hz);
	}
	wlr_output_commit_state(wlr_output, &state);
	wlr_output_state_finish(&state);
}

static void apply_output_config_mode(struct wm_server *server, struct wlr_output *wlr_output) {
	apply_output_config_mode_ex(server, wlr_output, false);
}

static void server_new_output(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, new_output);
	struct wlr_output *wlr_output = data;

	wlr_output_init_render(wlr_output, server->allocator, server->renderer);
	apply_output_config_mode_ex(server, wlr_output, true);

	struct wm_output *output = calloc(1, sizeof(*output));
	output->wlr_output = wlr_output;
	output->server = server;
	output->tiling_mode = true;
	output->bar_enabled = server->cfg.output_bar;
	for (int i = 0; i < server->cfg.output_cfg_count; i++) {
		if (strcmp(server->cfg.output_cfgs[i].name, wlr_output->name) == 0 && server->cfg.output_cfgs[i].bar) {
			output->bar_enabled = true;
			break;
		}
	}
	bool restored_output = false;
	for (int i = 0; i < 8; i++) {
		if (server->saved_outputs[i].valid && wlr_output->name && strcmp(server->saved_outputs[i].name, wlr_output->name) == 0) {
			output->active_ws = server->saved_outputs[i].active_ws;
			if (output->active_ws < 0 || output->active_ws >= MAX_WORKSPACES) output->active_ws = 0;
			output->tiling_mode = server->saved_outputs[i].tiling_mode;
			output->scroll_x = server->saved_outputs[i].scroll_x;
			output->target_scroll_x = server->saved_outputs[i].target_scroll_x;
			for (int w = 0; w < MAX_WORKSPACES; w++) {
				output->ws_scroll_x[w] = server->saved_outputs[i].ws_scroll_x[w];
			}
			server->saved_outputs[i].valid = false;
			restored_output = true;
			break;
		}
	}
	int restored_wins = 0;
	if (wlr_output->name && wlr_output->name[0]) {
		struct wm_toplevel *tl;
		wl_list_for_each(tl, &server->toplevels, link) {
			if (tl->vt_saved_output_name[0] && strcmp(tl->vt_saved_output_name, wlr_output->name) == 0) {
				tl->output = output;
				tl->vt_saved_output_name[0] = '\0';
				restored_wins++;
			}
		}
	}
	if (restored_output || restored_wins > 0) {
		wlr_log(WLR_INFO, "restored output %s ws=%d tile=%d scroll=%.1f tgt=%.1f wins=%d",
			wlr_output->name, output->active_ws, output->tiling_mode ? 1 : 0,
			output->scroll_x, output->target_scroll_x, restored_wins);
	}

	output->frame.notify = output_frame;
	wl_signal_add(&wlr_output->events.frame, &output->frame);
	output->commit.notify = output_commit_cb;
	wl_signal_add(&wlr_output->events.commit, &output->commit);
	output->request_state.notify = output_request_state;
	wl_signal_add(&wlr_output->events.request_state, &output->request_state);
	output->destroy.notify = output_destroy;
	wl_signal_add(&wlr_output->events.destroy, &output->destroy);

	wl_list_insert(server->outputs.prev, &output->link);

	struct wlr_output_layout_output *l_output =
		wlr_output_layout_add_auto(server->output_layout, wlr_output);
	struct wlr_scene_output *scene_output =
		wlr_scene_output_create(server->scene, wlr_output);
	wlr_scene_output_layout_add_output(server->scene_layout, l_output, scene_output);

	ensure_output_in_config(wlr_output->name);
	apply_output_wallpaper(output);
	desktop_rescan_and_render(server);
	update_output_bar(server, output);
	apply_output_warmth(server, output);
	update_output_manager_config(server);

	layout_tiling(server, focused_wm_toplevel(server));
	if (!server->user_pointer_active) center_cursor_on_startup_output(server);
	wlr_output_schedule_frame(wlr_output);
}

static struct wm_output *output_for_wlr_output(struct wm_server *server, struct wlr_output *wlr_out) {
	if (!server || !wlr_out) return NULL;
	struct wm_output *o;
	wl_list_for_each(o, &server->outputs, link) {
		if (o->wlr_output == wlr_out) return o;
	}
	return NULL;
}

static bool wm_str_icontains(const char *hay, const char *needle) {
	if (!hay || !needle || !needle[0]) return false;
	size_t nlen = strlen(needle);
	for (const char *p = hay; *p; p++) {
		size_t i = 0;
		while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
		if (i == nlen) return true;
	}
	return false;
}

static bool wm_title_is_dialog_like(const char *ttl) {
	static const char *const k_words[] = {
		"Settings", "Preferences", "About", "Properties", "Edit Instance",
		"New Instance", "Add Instance", "Console", "Log", "Download",
		"Progress", "Install", "Accounts", "Error", "Confirm", "Manage",
		"Export", "Import", "Loading", "Updating", "Self Updater", "Sign in",
		"Login", "Log in", "Authentication", "Password", "Special Offers",
		"Friends", "Screenshot", "Launching", "Starting", "Preparing",
		"Shader", "Vulkan", "Shutdown", "Choose", "Select", "Change Group",
		"Copy Instance", "Create Shortcut", "Version", "World", "Server",
		"Backup", "Java", "Theme", "Offline", "Microsoft"
	};
	if (!ttl || !ttl[0]) return false;
	for (size_t i = 0; i < sizeof(k_words) / sizeof(k_words[0]); i++) {
		if (wm_str_icontains(ttl, k_words[i])) return true;
	}
	return false;
}

static bool wm_should_auto_float(struct wm_server *server, struct wm_toplevel *t) {
	if (!t || !t->xdg_toplevel) return false;
	if (t->xdg_toplevel->parent != NULL) return true;
	const char *aid = t->xdg_toplevel->app_id ? t->xdg_toplevel->app_id : "";
	const char *ttl = t->xdg_toplevel->title ? t->xdg_toplevel->title : "";
	if (strcmp(aid, "fm-dmenu") == 0 || strcmp(ttl, "Select monitor") == 0) return true;

	const struct wlr_xdg_toplevel_state *cs = &t->xdg_toplevel->current;
	if (cs->min_width > 0 && cs->min_width == cs->max_width &&
	    cs->min_height > 0 && cs->min_height == cs->max_height) {
		return true;
	}
	if (cs->max_width > 0 && cs->max_width <= 960 &&
	    cs->max_height > 0 && cs->max_height <= 720) {
		return true;
	}

	bool is_steam_client = wm_str_icontains(aid, "steam") &&
	                       !wm_str_icontains(aid, "steam_app_") &&
	                       !wm_str_icontains(aid, "steam_proton");
	if (is_steam_client) {
		if (ttl[0] == '\0') return true;
		if (strcasecmp(ttl, "Steam") == 0 || wm_str_icontains(ttl, "Big Picture")) return false;
		if (wm_title_is_dialog_like(ttl) || wm_str_icontains(ttl, "News") || wm_str_icontains(ttl, "Alert")) return true;
		return true;
	}

	if (wm_str_icontains(aid, "prismlauncher")) {
		bool has_other_prism = false;
		if (server) {
			struct wm_toplevel *cand;
			wl_list_for_each(cand, &server->toplevels, link) {
				if (cand == t || cand->closing || !cand->xdg_toplevel) continue;
				const char *caid = cand->xdg_toplevel->app_id ? cand->xdg_toplevel->app_id : "";
				if (wm_str_icontains(caid, "prismlauncher")) {
					has_other_prism = true;
					break;
				}
			}
		}
		if (has_other_prism) return true;
		if (ttl[0] == '\0') return true;
		if (wm_str_icontains(ttl, "Prism Launcher") && !wm_title_is_dialog_like(ttl)) return false;
		return true;
	}

	static const char *const k_float_apps[] = {
		"polkit", "pinentry", "pavucontrol", "xdg-desktop-portal",
		"zenity", "kdialog", "yad", "nm-connection-editor",
		"gnome-calculator", "qalculate", "gcr-prompter"
	};
	for (size_t i = 0; i < sizeof(k_float_apps) / sizeof(k_float_apps[0]); i++) {
		if (wm_str_icontains(aid, k_float_apps[i])) return true;
	}
	if (wm_str_icontains(ttl, "Authentication Required")) return true;
	return false;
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
	struct wlr_box out_box = {0};
	if (cur_out) {
		wlr_output_layout_get_box(server->output_layout, cur_out, &out_box);
	}
	struct wm_output *o;
	wl_list_for_each(o, &server->outputs, link) {
		if (o->wlr_output == cur_out) {
			toplevel->output = o;
			toplevel->workspace = o->active_ws;
			effective_output_box(server, o, &out_box);
			break;
		}
	}
	if (!toplevel->output && !wl_list_empty(&server->outputs)) {
		struct wm_output *first = wl_container_of(server->outputs.next, first, link);
		toplevel->output = first;
		toplevel->workspace = first->active_ws;
		effective_output_box(server, first, &out_box);
	}
	apply_window_rules(toplevel);
	if (toplevel->output) {
		effective_output_box(server, toplevel->output, &out_box);
	}
	{
		struct wm_toplevel *cur_focused = focused_wm_toplevel(server);
		if (cur_focused && cur_focused != toplevel && !cur_focused->minimized &&
		    output_for_toplevel(cur_focused) == toplevel->output &&
		    cur_focused->workspace == toplevel->workspace) {
			wl_list_remove(&toplevel->tile_link);
			wl_list_insert(&cur_focused->tile_link, &toplevel->tile_link);
		}
	}
	bool is_dmenu_picker = false;
	if (toplevel->xdg_toplevel->app_id && strcmp(toplevel->xdg_toplevel->app_id, "fm-dmenu") == 0) {
		is_dmenu_picker = true;
	} else if (toplevel->xdg_toplevel->title && strcmp(toplevel->xdg_toplevel->title, "Select monitor") == 0) {
		is_dmenu_picker = true;
	}
	bool auto_float = (!toplevel->rule_set_floating && !toplevel->user_toggled_floating) ? wm_should_auto_float(server, toplevel) : false;
	if (is_dmenu_picker || toplevel->xdg_toplevel->parent != NULL || auto_float) {
		if (!toplevel->rule_set_floating && !toplevel->user_toggled_floating) {
			toplevel->force_floating = true;
			toplevel->auto_floated = true;
		}
	}
	struct wlr_box init_geo = toplevel->xdg_toplevel->base->geometry;
	int init_w = init_geo.width > 0 ? init_geo.width : 640;
	int init_h = init_geo.height > 0 ? init_geo.height : 400;
	bool init_want_fs = (toplevel->pending_fullscreen || toplevel->xdg_toplevel->requested.fullscreen);
	if (!is_dmenu_picker && !toplevel->auto_floated && !toplevel_is_tiled(toplevel) && !toplevel->maximized && !toplevel->xdg_toplevel->current.fullscreen && !init_want_fs) {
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
	bool center_on_out = is_dmenu_picker || toplevel->auto_floated;
	int start_x = center_on_out
		? (out_box.x + (out_box.width - init_w) / 2)
		: ((int)llround(server->cursor->x) - init_w / 2);
	int start_y = center_on_out
		? (out_box.y + (out_box.height - init_h) / 2)
		: ((int)llround(server->cursor->y) - init_h / 2);
	if (toplevel->xdg_toplevel->parent != NULL) {
		struct wm_toplevel *pt = NULL;
		struct wm_toplevel *cand;
		wl_list_for_each(cand, &server->toplevels, link) {
			if (cand->xdg_toplevel == toplevel->xdg_toplevel->parent) {
				pt = cand;
				break;
			}
		}
		if (pt) {
			start_x = pt->scene_tree->node.x + (pt->frame_w - init_w) / 2;
			start_y = pt->scene_tree->node.y + (pt->frame_h - init_h) / 2;
		} else {
			start_x = out_box.x + (out_box.width - init_w) / 2;
			start_y = out_box.y + (out_box.height - init_h) / 2;
		}
	}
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
	if ((!toplevel_is_tiled(toplevel) && (!toplevel->output || toplevel->workspace == toplevel->output->active_ws)) || server->overview_mode) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
	}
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
	apply_toplevel_opacity(toplevel);

	if (server->overview_mode) {
		if (toplevel_is_tiled(toplevel) && !toplevel->force_floating && !toplevel->is_fullscreen && !toplevel->maximized) {
			int cw_t = 0, ch_t = 0;
			if (toplevel->output) {
				get_tile_content_size(toplevel, toplevel->output, &cw_t, &ch_t);
			} else {
				cw_t = (int)llround((out_box.width - 2 * TILING_GAP) * server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
				ch_t = out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			}
			if (cw_t < 120) cw_t = 120;
			if (ch_t < 120) ch_t = 120;
			toplevel->last_cfg_w = cw_t;
			toplevel->last_cfg_h = ch_t;
			wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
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
		bool want_map_fs = (toplevel->pending_fullscreen || toplevel->xdg_toplevel->requested.fullscreen);
		if (toplevel_is_tiled(toplevel) && !toplevel->force_floating && !want_map_fs && !toplevel->maximized && out_box.width > 0 && out_box.height > 0) {
			int def_w = (int)llround((out_box.width - 2 * TILING_GAP) * server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
			int cw_t = (toplevel->tile_width > 0) ? toplevel->tile_width : def_w;
			int max_w = out_box.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			int ch_t = out_box.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
			if (cw_t < 120) cw_t = 120;
			if (max_w > 120 && cw_t > max_w) cw_t = max_w;
			if (ch_t < 120) ch_t = 120;
			wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
			wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, cw_t, ch_t);
			toplevel->animating_pos = false;
		}
		update_toplevel_decorations(toplevel);
	}
	apply_toplevel_opacity(toplevel);
	struct wm_toplevel *prev_focused = focused_wm_toplevel(server);
	struct wm_output *prev_out = (prev_focused && !prev_focused->closing && !prev_focused->minimized) ? output_for_toplevel(prev_focused) : NULL;
	if (!prev_out) prev_out = current_cursor_output(server);
	struct wm_output *new_out = output_for_toplevel(toplevel);
	bool keep_other_mon_focus = (prev_out && new_out && prev_out != new_out);
	bool on_active_ws = (!toplevel->output || toplevel->workspace == toplevel->output->active_ws);
	if (on_active_ws) {
		if (keep_other_mon_focus) {
			wlr_scene_node_set_enabled(&toplevel->scene_tree->node, !toplevel->hidden_by_show_desktop);
			if (toplevel_is_tiled(toplevel) && !server->overview_mode) layout_tiling(server, NULL);
			set_toplevel_deco_active(toplevel, false);
		} else {
			focus_toplevel(toplevel);
		}
	} else if (!server->overview_mode) {
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
		toplevel->animating_pos = false;
	}
	if (on_active_ws && toplevel_is_tiled(toplevel) && !toplevel->pending_fullscreen && !toplevel->xdg_toplevel->requested.fullscreen && !server->overview_mode) {
		toplevel->anim_x = toplevel->target_x;
		toplevel->anim_y = toplevel->target_y - 14.0;
		toplevel->vel_x = 0.0;
		toplevel->vel_y = 0.0;
		toplevel->pos_anim_spec = (struct wm_anim_spec){
			.kind = ANIM_SPRING, .damping_ratio = 0.92, .stiffness = 1520.0, .epsilon = 0.001
		};
		toplevel->ws_y_anim = false;
		toplevel->animating_pos = true;
		wlr_scene_node_set_position(&toplevel->scene_tree->node, (int)llround(toplevel->anim_x), (int)llround(toplevel->anim_y));
		struct wm_output *tout = output_for_toplevel(toplevel);
		if (tout) {
			struct wlr_box ob;
			effective_output_box(server, tout, &ob);
			clip_toplevel_to_output(toplevel, tout, &ob);
		}
		if (!keep_other_mon_focus) sync_pointer_to_focused(server, toplevel);
	}
	if (!keep_other_mon_focus) server->last_hover_toplevel = toplevel;
	if (toplevel->pending_fullscreen || toplevel->xdg_toplevel->requested.fullscreen) {
		toplevel->pending_fullscreen = false;
		struct wm_output *fs_out = output_for_wlr_output(server, toplevel->xdg_toplevel->requested.fullscreen_output);
		if (!fs_out && toplevel->xdg_toplevel->parent != NULL) {
			struct wm_toplevel *cand;
			wl_list_for_each(cand, &server->toplevels, link) {
				if (cand->xdg_toplevel == toplevel->xdg_toplevel->parent) {
					fs_out = output_for_toplevel(cand);
					break;
				}
			}
		}
		if (!fs_out) fs_out = output_for_toplevel(toplevel);
		if (fs_out) {
			toplevel->output = fs_out;
			toplevel->workspace = fs_out->active_ws;
			struct wlr_box fs_box = {0};
			wlr_output_layout_get_box(server->output_layout, fs_out->wlr_output, &fs_box);
			if (fs_box.width > 0 && fs_box.height > 0) {
				toplevel->is_fullscreen = true;
				toplevel->maximized = true;
				toplevel->last_cfg_w = 0;
				toplevel->last_cfg_h = 0;
				wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, 0);
				wlr_xdg_toplevel_set_fullscreen(toplevel->xdg_toplevel, true);
				wlr_scene_subsurface_tree_set_clip(&toplevel->content_tree->node, NULL);
				if (!wl_list_empty(&toplevel->content_tree->children)) {
					struct wlr_scene_node *sn = wl_container_of(toplevel->content_tree->children.next, sn, link);
					wlr_scene_subsurface_tree_set_clip(sn, NULL);
				}
				wlr_scene_node_set_enabled(&toplevel->content_tree->node, true);
				wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
				wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
				raise_overlays(server);
				wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, fs_box.width, fs_box.height);
				wlr_scene_node_set_position(&toplevel->scene_tree->node, fs_box.x, fs_box.y);
				toplevel->anim_x = fs_box.x;
				toplevel->anim_y = fs_box.y;
				toplevel->target_x = fs_box.x;
				toplevel->target_y = fs_box.y;
				toplevel->animating_pos = false;
				clip_fullscreen_toplevel_to_output(toplevel, fs_out);
				update_toplevel_decorations(toplevel);
				apply_toplevel_opacity(toplevel);
				layout_tiling(server, NULL);
				if (!(prev_out && fs_out != prev_out)) focus_toplevel_ex(toplevel, false);
				sync_fullscreen_bar_nodes(server);
				wlr_output_schedule_frame(fs_out->wlr_output);
				wl_display_flush_clients(server->wl_display);
			}
		}
	} else if (toplevel->pending_maximize) {
		toplevel->pending_maximize = false;
		toggle_maximize_toplevel(toplevel);
	}
	start_anim_loop(server);
	dump_windows_state(server);
}

static void xdg_toplevel_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, unmap);
	toplevel->last_cfg_w = 0;
	toplevel->last_cfg_h = 0;
	struct wm_server *server = toplevel->server;

	toplevel->closing = true;
	toplevel->hiding_after_anim = true;
	toplevel->animating_alpha = false;
	toplevel->animating_pos = false;
	if (toplevel->scene_tree) wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);
	if (toplevel == server->grabbed_toplevel) reset_cursor_mode(server);
	if (toplevel == server->last_hover_toplevel) server->last_hover_toplevel = NULL;
	if (toplevel == server->post_resize_toplevel) server->post_resize_toplevel = NULL;
	if (toplevel == server->lock_prev_focus) server->lock_prev_focus = NULL;
	if (toplevel == server->ss_prev_focus) server->ss_prev_focus = NULL;

	wl_list_remove(&toplevel->link);
	wl_list_init(&toplevel->link);

	struct wm_toplevel *prev_strip = find_prev_in_strip(toplevel);
	wl_list_remove(&toplevel->tile_link);
	wl_list_init(&toplevel->tile_link);

	if (server->seat->keyboard_state.focused_surface ==
	    toplevel->xdg_toplevel->base->surface) {
		struct wm_toplevel *at;
		wl_list_for_each(at, &server->toplevels, link) {
			if (at->active) {
				if (at->xdg_toplevel) wlr_xdg_toplevel_set_activated(at->xdg_toplevel, false);
				set_toplevel_deco_active(at, false);
			}
		}
		if (prev_strip) {
			wlr_seat_keyboard_notify_clear_focus(server->seat);
			focus_toplevel(prev_strip);
		} else {
			clear_window_focus(server);
		}
	}
	struct wm_toplevel *next_f = focused_wm_toplevel(server);
	layout_tiling(server, next_f);
	sync_pointer_to_focused(server, next_f);
}

static void xdg_toplevel_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, commit);
	if (!toplevel || !toplevel->xdg_toplevel || !toplevel->xdg_toplevel->base || !toplevel->content_tree || !toplevel->scene_tree) return;
	struct wm_server *server = toplevel->server;

	if (toplevel->closing) {
		if (toplevel->scene_tree && toplevel->scene_tree->node.enabled) {
			apply_toplevel_opacity(toplevel);
		}
		return;
	}
	if (toplevel->xdg_toplevel->base->initial_commit) {
		struct wm_output *co = current_cursor_output(server);
		if (co && co->tiling_mode && toplevel->xdg_toplevel->parent == NULL && !toplevel->force_floating) {
			struct wlr_box ob = {0};
			effective_output_box(server, co, &ob);
			if (ob.width > 0 && ob.height > 0) {
				apply_window_rules(toplevel);
				if (!toplevel->rule_set_floating && !toplevel->user_toggled_floating && wm_should_auto_float(server, toplevel)) {
					toplevel->force_floating = true;
					toplevel->auto_floated = true;
				}
				if (!toplevel->force_floating && !toplevel->pending_fullscreen) {
					int def_w = (int)llround((ob.width - 2 * TILING_GAP) * server->cfg.default_proportion) - 2 * TILING_ACTIVE_BORDER_PX;
					int cw_t = (toplevel->tile_width > 0) ? toplevel->tile_width : def_w;
					int max_w = ob.width - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
					int ch_t = ob.height - 2 * TILING_GAP - 2 * TILING_ACTIVE_BORDER_PX;
					if (cw_t < 120) cw_t = 120;
					if (max_w > 120 && cw_t > max_w) cw_t = max_w;
					if (ch_t < 120) ch_t = 120;
					wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
					wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, cw_t, ch_t);
					wl_display_flush_clients(server->wl_display);
					return;
				}
			}
		}
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, 0, 0);
		return;
	}
	if (!toplevel->xdg_toplevel->base->surface || !toplevel->xdg_toplevel->base->surface->mapped) {
		return;
	}
	if (server->overview_mode) {
		struct wm_output *tout = output_for_toplevel(toplevel);
		double sc = (toplevel->ov_win_scale > 0.05) ? toplevel->ov_win_scale : ((tout && tout->ov_scale > 0.05) ? tout->ov_scale : 0.44);
		struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
		int prev_fw = toplevel->frame_w;
		int prev_fh = toplevel->frame_h;
		struct wlr_surface *surf = toplevel->xdg_toplevel->base->surface;
		int surf_w = surf ? surf->current.width : 0;
		int surf_h = surf ? surf->current.height : 0;
		int ov_fw = geo.width > 0 ? geo.width : (surf_w > 0 ? surf_w : 640);
		int ov_fh = geo.height > 0 ? geo.height : (surf_h > 0 ? surf_h : 400);
		if (surf_w > 0 && geo.x >= 0 && geo.x < surf_w && ov_fw > surf_w - geo.x) ov_fw = surf_w - geo.x;
		if (surf_h > 0 && geo.y >= 0 && geo.y < surf_h && ov_fh > surf_h - geo.y) ov_fh = surf_h - geo.y;
		if (ov_fw < 1) ov_fw = 1;
		if (ov_fh < 1) ov_fh = 1;
		if (tout && toplevel_is_tiled(toplevel) && !toplevel->is_fullscreen && !toplevel->maximized) {
			int tile_cw, tile_ch;
			get_tile_content_size(toplevel, tout, &tile_cw, &tile_ch);
			const struct wlr_xdg_toplevel_state *cs = &toplevel->xdg_toplevel->current;
			if (cs->min_width > 0 && tile_cw < cs->min_width) tile_cw = cs->min_width;
			if (cs->max_width > 0 && tile_cw > cs->max_width) tile_cw = cs->max_width;
			if (cs->min_height > 0 && tile_ch < cs->min_height) tile_ch = cs->min_height;
			if (cs->max_height > 0 && tile_ch > cs->max_height) tile_ch = cs->max_height;
			if (!(toplevel == server->grabbed_toplevel && server->cursor_mode == CURSOR_RESIZE)) {
				uint32_t want_tiled = WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
				bool need_size = (geo.width != tile_cw || geo.height != tile_ch) &&
				                 (toplevel->xdg_toplevel->scheduled.width != tile_cw ||
				                  toplevel->xdg_toplevel->scheduled.height != tile_ch) &&
				                 (toplevel->last_cfg_w != tile_cw || toplevel->last_cfg_h != tile_ch);
				bool need_tiled = (cs->tiled != want_tiled && toplevel->xdg_toplevel->scheduled.tiled != want_tiled);
				if (need_tiled || need_size) {
					if (need_tiled) wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, want_tiled);
					if (need_size) {
						toplevel->last_cfg_w = tile_cw;
						toplevel->last_cfg_h = tile_ch;
						wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, tile_cw, tile_ch);
					}
					wl_display_flush_clients(server->wl_display);
				}
			}
			if (tile_cw > 0 && ov_fw > tile_cw) ov_fw = tile_cw;
			if (tile_ch > 0 && ov_fh > tile_ch) ov_fh = tile_ch;
		}
		int sw = (int)llround(ov_fw * sc);
		int sh = (int)llround(ov_fh * sc);
		toplevel->frame_w = sw;
		toplevel->frame_h = sh;
		int sn_x = 0, sn_y = 0;
		if (!wl_list_empty(&toplevel->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(toplevel->content_tree->children.next, sn, link);
			sn_x = sn->x;
			sn_y = sn->y;
			wlr_scene_subsurface_tree_set_clip(sn, NULL);
		}
		wlr_scene_node_set_position(&toplevel->content_tree->node, -sn_x, -sn_y);
		wlr_scene_node_set_enabled(&toplevel->border_top->node, true);
		wlr_scene_node_set_enabled(&toplevel->border_bottom->node, true);
		wlr_scene_node_set_enabled(&toplevel->border_left->node, true);
		wlr_scene_node_set_enabled(&toplevel->border_right->node, true);
		for (int ci = 0; ci < 4; ci++) if (toplevel->border_corners[ci]) wlr_scene_node_set_enabled(&toplevel->border_corners[ci]->node, false);
		int bth = toplevel->active ? 2 : 1;
		wlr_scene_node_set_position(&toplevel->border_top->node, 0, 0);
		wlr_scene_rect_set_size(toplevel->border_top, sw > 0 ? sw : 1, bth);
		wlr_scene_node_set_position(&toplevel->border_bottom->node, 0, sh > bth ? sh - bth : 0);
		wlr_scene_rect_set_size(toplevel->border_bottom, sw > 0 ? sw : 1, bth);
		wlr_scene_node_set_position(&toplevel->border_left->node, 0, 0);
		wlr_scene_rect_set_size(toplevel->border_left, bth, sh > 0 ? sh : 1);
		wlr_scene_node_set_position(&toplevel->border_right->node, sw > bth ? sw - bth : 0, 0);
		wlr_scene_rect_set_size(toplevel->border_right, bth, sh > 0 ? sh : 1);
		if (toplevel == server->grabbed_toplevel && server->cursor_mode == CURSOR_RESIZE) {
			int new_x = toplevel->scene_tree->node.x;
			int new_y = toplevel->scene_tree->node.y;
			if (server->resize_edges & WLR_EDGE_LEFT) new_x = server->resize_anchor_right - sw;
			if (!toplevel_is_tiled(toplevel) && (server->resize_edges & WLR_EDGE_TOP)) new_y = server->resize_anchor_bottom - sh;
			wlr_scene_node_set_position(&toplevel->scene_tree->node, new_x, new_y);
		}
		bool size_changed = (abs(prev_fw - sw) > 2 || abs(prev_fh - sh) > 2);
		wlr_scene_subsurface_tree_set_clip(&toplevel->content_tree->node, NULL);
		apply_overview_scale(toplevel, sc);
		apply_toplevel_opacity(toplevel);
		if (size_changed && !(toplevel == server->grabbed_toplevel && server->cursor_mode == CURSOR_RESIZE)) layout_overview(server);
		return;
	}

	if (toplevel == server->grabbed_toplevel &&
	    server->cursor_mode == CURSOR_RESIZE) {
		struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
		int bpx, tbh;
		effective_deco_insets(server, toplevel, &bpx, &tbh);
		int new_x = toplevel->scene_tree->node.x;
		int new_y = toplevel->scene_tree->node.y;

		if (server->resize_edges & WLR_EDGE_LEFT) {
			new_x = server->resize_anchor_right - geo.width - bpx;
		}
		if (!toplevel_is_tiled(toplevel) && (server->resize_edges & WLR_EDGE_TOP)) {
			new_y = server->resize_anchor_bottom - geo.height - tbh;
		}
		wlr_scene_node_set_position(&toplevel->scene_tree->node, new_x, new_y);
	}

	if (toplevel->is_fullscreen && !toplevel->animating_alpha && toplevel->anim_alpha >= 0.999) {
		struct wm_output *fout = output_for_toplevel(toplevel);
		if (fout) {
			clip_fullscreen_toplevel_to_output(toplevel, fout);
			struct wlr_box fob = {0};
			wlr_output_layout_get_box(server->output_layout, fout->wlr_output, &fob);
			if (fob.width > 0 && fob.height > 0 && toplevel->frame_w == fob.width && toplevel->frame_h == fob.height) {
				return;
			}
		}
	}

	struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
	if (toplevel_is_tiled(toplevel) && !toplevel->is_fullscreen && !toplevel->maximized &&
	    !(toplevel == server->grabbed_toplevel && server->cursor_mode == CURSOR_RESIZE)) {
		struct wm_output *tout = output_for_toplevel(toplevel);
		if (tout) {
			int tile_cw, tile_ch;
			get_tile_content_size(toplevel, tout, &tile_cw, &tile_ch);
			const struct wlr_xdg_toplevel_state *cs = &toplevel->xdg_toplevel->current;
			if (cs->min_width > 0 && tile_cw < cs->min_width) tile_cw = cs->min_width;
			if (cs->max_width > 0 && tile_cw > cs->max_width) tile_cw = cs->max_width;
			if (cs->min_height > 0 && tile_ch < cs->min_height) tile_ch = cs->min_height;
			if (cs->max_height > 0 && tile_ch > cs->max_height) tile_ch = cs->max_height;
			uint32_t want_tiled = WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
			bool need_size = (geo.width != tile_cw || geo.height != tile_ch) &&
			                 (toplevel->xdg_toplevel->scheduled.width != tile_cw ||
			                  toplevel->xdg_toplevel->scheduled.height != tile_ch) &&
			                 (toplevel->last_cfg_w != tile_cw || toplevel->last_cfg_h != tile_ch);
			bool need_tiled = (cs->tiled != want_tiled && toplevel->xdg_toplevel->scheduled.tiled != want_tiled);
			if (need_tiled || need_size) {
				if (need_tiled) wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, want_tiled);
				if (need_size) {
					toplevel->last_cfg_w = tile_cw;
					toplevel->last_cfg_h = tile_ch;
					wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, tile_cw, tile_ch);
				}
			}
		}
	}
	int bpx, tbh;
	effective_deco_insets(server, toplevel, &bpx, &tbh);
	int cw_e = geo.width > 0 ? geo.width : 640;
	int ch_e = geo.height > 0 ? geo.height : 400;
	if (toplevel_is_tiled(toplevel) && !toplevel->is_fullscreen && !toplevel->maximized) {
		struct wm_output *tout = output_for_toplevel(toplevel);
		if (tout) {
			int tile_cw, tile_ch;
			get_tile_content_size(toplevel, tout, &tile_cw, &tile_ch);
			if (cw_e > tile_cw) cw_e = tile_cw;
			if (ch_e > tile_ch) ch_e = tile_ch;
		}
	}
	int expected_fw = cw_e + 2 * bpx;
	int expected_fh = ch_e + tbh + bpx;
	if (toplevel->frame_w != expected_fw || toplevel->frame_h != expected_fh) {
		update_toplevel_decorations(toplevel);
		if (toplevel_is_tiled(toplevel) && !(toplevel == server->grabbed_toplevel && server->cursor_mode == CURSOR_MOVE)) {
			struct wm_output *tout = output_for_toplevel(toplevel);
			if (tout) {
				struct wlr_box ob;
				effective_output_box(server, tout, &ob);
				clip_toplevel_to_output(toplevel, tout, &ob);
			}
		}
		apply_toplevel_opacity(toplevel);
	} else if (toplevel->animating_alpha || toplevel->anim_alpha < 0.999) {
		apply_toplevel_opacity(toplevel);
	}
}

static void xdg_toplevel_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, destroy);
	struct wm_server *server = toplevel->server;

	if (toplevel == server->grabbed_toplevel) reset_cursor_mode(server);
	if (toplevel == server->last_hover_toplevel) server->last_hover_toplevel = NULL;
	if (toplevel == server->post_resize_toplevel) server->post_resize_toplevel = NULL;
	if (toplevel == server->lock_prev_focus) server->lock_prev_focus = NULL;
	if (toplevel == server->ss_prev_focus) server->ss_prev_focus = NULL;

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

	fs_restore_priority(toplevel);
	bool was_min = toplevel->minimized;
	bool was_fs = toplevel->is_fullscreen;
	free(toplevel);
	if (was_min) tray_redraw_bars(server);
	if (was_fs) sync_fullscreen_bar_nodes(server);
	if (!any_output_fullscreen(server)) schedule_malloc_trim(server);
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
	if (!toplevel || !toplevel->xdg_toplevel || !toplevel->xdg_toplevel->base) return;
	if (!toplevel->xdg_toplevel->base->initialized) {
		toplevel->pending_maximize = toplevel->xdg_toplevel->requested.maximized;
		return;
	}
	toggle_maximize_toplevel(toplevel);
}

static void xdg_toplevel_request_fullscreen(
	struct wl_listener *listener,
	void *data
) {
	(void)data;
	struct wm_toplevel *toplevel = wl_container_of(listener, toplevel, request_fullscreen);
	if (!toplevel || !toplevel->xdg_toplevel || !toplevel->xdg_toplevel->base) return;
	if (!toplevel->xdg_toplevel->base->initialized) {
		toplevel->pending_fullscreen = toplevel->xdg_toplevel->requested.fullscreen;
		return;
	}
	bool want_fs = toplevel->xdg_toplevel->requested.fullscreen;
	struct wm_server *server = toplevel->server;
	struct wm_output *out = output_for_toplevel(toplevel);
	if (want_fs) {
		struct wm_output *req_out = output_for_wlr_output(server, toplevel->xdg_toplevel->requested.fullscreen_output);
		if (!req_out && toplevel->xdg_toplevel->parent != NULL) {
			struct wm_toplevel *cand;
			wl_list_for_each(cand, &server->toplevels, link) {
				if (cand->xdg_toplevel == toplevel->xdg_toplevel->parent) {
					req_out = output_for_toplevel(cand);
					break;
				}
			}
		}
		if (req_out) {
			out = req_out;
			toplevel->output = out;
			toplevel->workspace = out->active_ws;
		}
		if (!out) return;
		struct wlr_box out_box = {0};
		wlr_output_layout_get_box(server->output_layout, out->wlr_output, &out_box);
		if (out_box.width <= 0 || out_box.height <= 0) return;
		if (!toplevel->maximized) {
			struct wlr_box geo = toplevel->xdg_toplevel->base->geometry;
			toplevel->saved_geo.x = toplevel->scene_tree->node.x;
			toplevel->saved_geo.y = toplevel->scene_tree->node.y;
			toplevel->saved_geo.width = toplevel_is_tiled(toplevel) ? toplevel->tile_width : (geo.width > 0 ? geo.width : 640);
			toplevel->saved_geo.height = geo.height > 0 ? geo.height : 400;
		}
		toplevel->is_fullscreen = true;
		toplevel->maximized = true;
		toplevel->last_cfg_w = 0;
		toplevel->last_cfg_h = 0;
		wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, 0);
		wlr_xdg_toplevel_set_fullscreen(toplevel->xdg_toplevel, true);
		wlr_scene_subsurface_tree_set_clip(&toplevel->content_tree->node, NULL);
		if (!wl_list_empty(&toplevel->content_tree->children)) {
			struct wlr_scene_node *sn = wl_container_of(toplevel->content_tree->children.next, sn, link);
			wlr_scene_subsurface_tree_set_clip(sn, NULL);
		}
		wlr_scene_node_set_enabled(&toplevel->content_tree->node, true);
		wlr_scene_node_set_enabled(&toplevel->scene_tree->node, true);
		wlr_scene_node_raise_to_top(&toplevel->scene_tree->node);
		raise_overlays(server);
		wlr_scene_node_set_position(&toplevel->scene_tree->node, out_box.x, out_box.y);
		toplevel->anim_x = out_box.x;
		toplevel->anim_y = out_box.y;
		toplevel->target_x = out_box.x;
		toplevel->target_y = out_box.y;
		toplevel->animating_pos = false;
		clip_fullscreen_toplevel_to_output(toplevel, out);
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, out_box.width, out_box.height);
		update_toplevel_decorations(toplevel);
		apply_toplevel_opacity(toplevel);
		layout_tiling(server, NULL);
		focus_toplevel_ex(toplevel, false);
		sync_fullscreen_bar_nodes(server);
		wlr_output_schedule_frame(out->wlr_output);
		wl_display_flush_clients(server->wl_display);
	} else {
		toplevel->is_fullscreen = false;
		toplevel->last_cfg_w = 0;
		toplevel->last_cfg_h = 0;
		wlr_xdg_toplevel_set_fullscreen(toplevel->xdg_toplevel, false);
		sync_fullscreen_bar_nodes(server);
		if (toplevel->maximized) {
			toplevel->maximized = false;
			if (out && out->tiling_mode && !toplevel->force_floating) {
				wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
				toplevel->tile_width = toplevel->saved_geo.width;
				layout_tiling(server, toplevel);
			} else {
				wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel, 0);
				int sw = toplevel->saved_geo.width > 0 ? toplevel->saved_geo.width : 640;
				int sh = toplevel->saved_geo.height > 0 ? toplevel->saved_geo.height : 400;
				int sx = toplevel->saved_geo.x;
				int sy = toplevel->saved_geo.y;
				if (out) {
					struct wlr_box ob;
					effective_output_box(server, out, &ob);
					if (sx + sw > ob.x + ob.width) sx = ob.x + ob.width - sw;
					if (sy + sh > ob.y + ob.height) sy = ob.y + ob.height - sh;
					if (sx < ob.x) sx = ob.x;
					if (sy < ob.y) sy = ob.y;
				}
				toplevel->anim_x = toplevel->scene_tree->node.x;
				toplevel->anim_y = toplevel->scene_tree->node.y;
				toplevel->target_x = sx;
				toplevel->target_y = sy;
				toplevel->pos_anim_spec = server->cfg.anims.window_movement;
				toplevel->animating_pos = true;
				wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, sw, sh);
				start_anim_loop(server);
			}
			update_toplevel_decorations(toplevel);
			apply_toplevel_opacity(toplevel);
			wl_display_flush_clients(server->wl_display);
		}
	}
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
	wlr_scene_node_set_enabled(&toplevel->scene_tree->node, false);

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

static void unconstrain_xdg_popup(struct wm_popup *popup) {
	if (!popup || !popup->xdg_popup || !popup->xdg_popup->base) return;
	struct wlr_xdg_popup *xdg_popup = popup->xdg_popup;
	struct wm_server *server = popup->server;

	struct wlr_surface *cur = xdg_popup->parent;
	struct wlr_xdg_toplevel *root_xt = NULL;
	int depth = 0;
	while (cur && depth++ < 32) {
		root_xt = wlr_xdg_toplevel_try_from_wlr_surface(cur);
		if (root_xt) break;
		struct wlr_xdg_surface *xs = wlr_xdg_surface_try_from_wlr_surface(cur);
		if (xs && xs->role == WLR_XDG_SURFACE_ROLE_POPUP && xs->popup) {
			cur = xs->popup->parent;
		} else {
			break;
		}
	}
	if (!root_xt || !root_xt->base) return;

	struct wlr_box box = root_xt->base->geometry;
	if (box.width <= 0 || box.height <= 0) {
		box.x = 0;
		box.y = 0;
		box.width = root_xt->base->surface->current.width;
		box.height = root_xt->base->surface->current.height;
	}
	if (box.width <= 0 || box.height <= 0) return;

	struct wm_toplevel *tl = NULL;
	if (server) {
		struct wm_toplevel *it;
		wl_list_for_each(it, &server->toplevels, link) {
			if (it->xdg_toplevel == root_xt) {
				tl = it;
				break;
			}
		}
	}
	if (tl && !tl->is_fullscreen && !tl->maximized && toplevel_is_tiled(tl)) {
		struct wm_output *tout = output_for_toplevel(tl);
		if (tout) {
			int tile_cw = 0, tile_ch = 0;
			get_tile_content_size(tl, tout, &tile_cw, &tile_ch);
			if (tile_cw > 0 && tile_cw < box.width) box.width = tile_cw;
			if (tile_ch > 0 && tile_ch < box.height) box.height = tile_ch;
		}
	}
	if (tl && tl->content_tree && server) {
		struct wm_output *out = output_for_toplevel(tl);
		if (out && out->wlr_output) {
			struct wlr_box ob = {0};
			wlr_output_layout_get_box(server->output_layout, out->wlr_output, &ob);
			int cx = 0, cy = 0;
			wlr_scene_node_coords(&tl->content_tree->node, &cx, &cy);
			if (ob.width > 0 && ob.height > 0) {
				int x1 = box.x;
				int y1 = box.y;
				int x2 = box.x + box.width;
				int y2 = box.y + box.height;
				int ox1 = ob.x - cx;
				int oy1 = ob.y - cy;
				int ox2 = (ob.x + ob.width) - cx;
				int oy2 = (ob.y + ob.height) - cy;
				if (ox1 > x1) x1 = ox1;
				if (oy1 > y1) y1 = oy1;
				if (ox2 < x2) x2 = ox2;
				if (oy2 < y2) y2 = oy2;
				if (x2 > x1 && y2 > y1) {
					box.x = x1;
					box.y = y1;
					box.width = x2 - x1;
					box.height = y2 - y1;
				}
			}
		}
	}

	wlr_xdg_popup_unconstrain_from_box(xdg_popup, &box);
}

static void xdg_popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_popup *popup = wl_container_of(listener, popup, commit);
	if (popup->xdg_popup->base->initial_commit) {
		unconstrain_xdg_popup(popup);
		wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
	}
}

static void xdg_popup_reposition(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_popup *popup = wl_container_of(listener, popup, reposition);
	unconstrain_xdg_popup(popup);
	wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
}

static void xdg_popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct wm_popup *popup = wl_container_of(listener, popup, destroy);
	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->reposition.link);
	wl_list_remove(&popup->destroy.link);
	free(popup);
}

static void server_new_xdg_popup(struct wl_listener *listener, void *data) {
	struct wm_server *server = wl_container_of(listener, server, new_xdg_popup);
	struct wlr_xdg_popup *xdg_popup = data;
	if (!xdg_popup || !xdg_popup->parent || !xdg_popup->base) return;
	struct wlr_xdg_surface *parent =
		wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent);
	if (parent == NULL) return;

	struct wlr_scene_tree *parent_tree = parent->data;
	if (parent_tree == NULL) return;

	struct wm_popup *popup = calloc(1, sizeof(*popup));
	popup->server = server;
	popup->xdg_popup = xdg_popup;

	xdg_popup->base->data =
		wlr_scene_xdg_surface_create(parent_tree, xdg_popup->base);

	popup->commit.notify = xdg_popup_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);
	popup->reposition.notify = xdg_popup_reposition;
	wl_signal_add(&xdg_popup->events.reposition, &popup->reposition);
	popup->destroy.notify = xdg_popup_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}

static void print_usage(const char *prog) {
	printf(
		"Usage: %s [command]\n\n"
		"Startup modes:\n"
		"  (no args)                      Start compositor (native DRM/libinput)\n"
		"  test                           Start nested in a running Wayland/X11 session\n"
		"  windows                        Print open windows state\n"
		"  help, --help, -h               Show this help message\n\n"
		"IPC commands (sent to a running compositor):\n"
		"  spawn:<cmd> | spawn <cmd>      Launch a command\n"
		"  close | close window           Close focused window\n"
		"  maximize                       Toggle maximize/fullscreen on focused window\n"
		"  minimize                       Minimize focused window\n"
		"  toggle_window_floating         Toggle floating (aliases: toggle_floating, toggle floating)\n"
		"  center_window                  Center focused window (aliases: center, center window)\n"
		"  next_window | next window      Switch to next window\n"
		"  previous_window                Switch to previous window\n"
		"  toggle_tiling | toggle tiling  Toggle tiling mode on current output\n"
		"  toggle_minimized_menu          Toggle minimized windows menu (alias: minimized_menu)\n"
		"  toggle_overview                Toggle workspace overview (alias: toggle overview)\n"
		"  toggle_launcher                Toggle app launcher (alias: toggle launcher)\n"
		"  toggle_control_center          Toggle control center (alias: control_center)\n"
		"  screenshot                     Enter screenshot selection mode\n"
		"  screenshot_full                Capture full current screen to ~/Pictures/Screenshots\n"
		"  color_picker                   Pick pixel color under cursor (#RRGGBB to clipboard)\n"
		"  switch_layout | next_layout    Switch keyboard layout\n"
		"  power_menu | session_menu      Toggle power/session menu\n"
		"  lock_screen | lock             Lock screen\n"
		"  reload                         Reload config.ini\n"
		"  exit | quit                    Exit compositor\n\n"
		"Tiling & navigation IPC commands:\n"
		"  col_width_dec | col width dec  Decrease column width\n"
		"  col_width_inc | col width inc  Increase column width\n"
		"  col_width_full                 Toggle full column width (aliases: col width full, full width)\n"
		"  focus_column_left              Focus left column (aliases: focus window left, focus column left)\n"
		"  focus_column_right             Focus right column (aliases: focus window right, focus column right)\n"
		"  move_column_left               Move column left (aliases: move window left, move column left)\n"
		"  move_column_right              Move column right (aliases: move window right, move column right)\n"
		"  focus_workspace_up             Focus workspace up (alias: focus workspace up)\n"
		"  focus_workspace_down           Focus workspace down (alias: focus workspace down)\n"
		"  move_window_workspace_up       Move window to workspace up (aliases: move workspace up, move window workspace up)\n"
		"  move_window_workspace_down     Move window to workspace down (aliases: move workspace down, move window workspace down)\n"
		"  focus_monitor_left             Focus monitor left (alias: focus monitor left)\n"
		"  focus_monitor_right            Focus monitor right (alias: focus monitor right)\n"
		"  move_monitor_left              Move window to left monitor (aliases: move monitor left, move window monitor left)\n"
		"  move_monitor_right             Move window to right monitor (aliases: move monitor right, move window monitor right)\n",
		prog
	);
}

static void kill_proc_children_reaped(pid_t self_pid, int sig) {
	DIR *pd = opendir("/proc");
	if (!pd) return;
	struct dirent *de;
	while ((de = readdir(pd)) != NULL) {
		if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
		pid_t p = (pid_t)atoi(de->d_name);
		if (p <= 1 || p == self_pid) continue;
		char spath[64];
		snprintf(spath, sizeof(spath), "/proc/%d/stat", (int)p);
		FILE *sf = fopen(spath, "r");
		if (!sf) continue;
		char line[512];
		bool is_child = false;
		if (fgets(line, sizeof(line), sf)) {
			char *rp = strrchr(line, ')');
			if (rp) {
				char st = 0;
				int ppid = 0;
				if (sscanf(rp + 2, "%c %d", &st, &ppid) == 2 && ppid == (int)self_pid) {
					is_child = true;
				}
			}
		}
		fclose(sf);
		if (is_child) {
			kill(-p, sig);
			kill(p, sig);
		}
	}
	closedir(pd);
}

static void cleanup_session_processes(struct wm_server *server) {
	if (!server) return;
	pid_t self_pid = getpid();

	struct wm_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->xdg_toplevel) wlr_xdg_toplevel_send_close(t->xdg_toplevel);
	}
	wl_display_flush_clients(server->wl_display);

	struct wl_list *clist = wl_display_get_client_list(server->wl_display);
	struct wl_client *client;
	wl_client_for_each(client, clist) {
		pid_t cpid = 0;
		wl_client_get_credentials(client, &cpid, NULL, NULL);
		if (cpid > 1 && cpid != self_pid) {
			kill(-cpid, SIGTERM);
			kill(cpid, SIGTERM);
		}
	}

	if (server->xwayland_pid > 1) {
		kill(-server->xwayland_pid, SIGTERM);
		kill(server->xwayland_pid, SIGTERM);
	}

	pthread_mutex_lock(&server->child_pid_mutex);
	for (int i = 0; i < server->child_pid_count; i++) {
		pid_t cp = server->child_pids[i];
		if (cp > 1 && cp != self_pid) {
			kill(-cp, SIGTERM);
			kill(cp, SIGTERM);
		}
	}
	pthread_mutex_unlock(&server->child_pid_mutex);

	kill_proc_children_reaped(self_pid, SIGTERM);
	usleep(120000);

	if (server->xwayland_pid > 1 && kill(server->xwayland_pid, 0) == 0) {
		kill(-server->xwayland_pid, SIGKILL);
		kill(server->xwayland_pid, SIGKILL);
	}
	pthread_mutex_lock(&server->child_pid_mutex);
	for (int i = 0; i < server->child_pid_count; i++) {
		pid_t cp = server->child_pids[i];
		if (cp > 1 && cp != self_pid && kill(cp, 0) == 0) {
			kill(-cp, SIGKILL);
			kill(cp, SIGKILL);
		}
	}
	server->child_pid_count = 0;
	pthread_mutex_unlock(&server->child_pid_mutex);

	kill_proc_children_reaped(self_pid, SIGKILL);
	while (waitpid(-1, NULL, WNOHANG) > 0) {}
}

int main(int argc, char *argv[]) {
	bool test_mode = false;
	if (argc == 2 && (strcmp(argv[1], "help") == 0 || strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
		print_usage(argv[0]);
		return 0;
	} else if (argc == 2 && strcmp(argv[1], "windows") == 0) {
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
	setpriority(PRIO_PROCESS, 0, -5);
	mallopt(M_ARENA_MAX, 2);
	mallopt(M_TRIM_THRESHOLD, 64 * 1024);
	mallopt(M_MMAP_THRESHOLD, 128 * 1024);
	prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0);

	struct wm_server *server = calloc(1, sizeof(*server));
	if (!server) return 1;
	server->tiling_mode = true;
	pthread_mutex_init(&server->child_pid_mutex, NULL);
	server->notify_fd = -1;
	server->sc_notify_fd = -1;
	server->bar_vol = -1;
	server->vol_drag_row = -1;
	server->vol_mic = 100;
	server->test_mode = test_mode;

	load_config(server);
	if (server->cfg.renderer[0] && strcasecmp(server->cfg.renderer, "auto") != 0) {
		setenv("WLR_RENDERER", server->cfg.renderer, 0);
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
			free(server);
			return 1;
		}
	}

	server->wl_display = wl_display_create();
	if (!server->wl_display) {
		wlr_log(WLR_ERROR, "Failed to create wl_display");
		free(server);
		return 1;
	}

	init_worker_pool(server);
	preload_lock_wallpaper(server);
	poll_sys_async(server);
	server->inotify_fd = -1;
	init_config_watcher(server);
	server->ipc_fd = -1;
	init_ipc_server(server);

	server->backend = wlr_backend_autocreate(
		wl_display_get_event_loop(server->wl_display),
		&server->session
	);
	if (!server->backend) {
		wlr_log(WLR_ERROR, "Failed to create wlr_backend");
		destroy_worker_pool(server);
		wl_display_destroy(server->wl_display);
		free(server);
		return 1;
	}

	server->renderer = wlr_renderer_autocreate(server->backend);
	if (!server->renderer) {
		wlr_log(WLR_ERROR, "Failed to create wlr_renderer");
		wlr_backend_destroy(server->backend);
		destroy_worker_pool(server);
		wl_display_destroy(server->wl_display);
		free(server);
		return 1;
	}
	wlr_renderer_init_wl_display(server->renderer, server->wl_display);

	server->allocator = wlr_allocator_autocreate(server->backend, server->renderer);
	if (!server->allocator) {
		wlr_log(WLR_ERROR, "Failed to create wlr_allocator");
		wlr_renderer_destroy(server->renderer);
		wlr_backend_destroy(server->backend);
		destroy_worker_pool(server);
		wl_display_destroy(server->wl_display);
		free(server);
		return 1;
	}

	wlr_compositor_create(server->wl_display, 5, server->renderer);
	if (wlr_renderer_get_texture_formats(server->renderer, WLR_BUFFER_CAP_DMABUF) != NULL) {
		wlr_linux_dmabuf_v1_create_with_renderer(server->wl_display, 4, server->renderer);
		int drm_fd = wlr_backend_get_drm_fd(server->backend);
		if (drm_fd >= 0) {
			wlr_linux_drm_syncobj_manager_v1_create(server->wl_display, 1, drm_fd);
		}
	}
	wlr_subcompositor_create(server->wl_display);
	wlr_data_device_manager_create(server->wl_display);
	wlr_data_control_manager_v1_create(server->wl_display);
	wlr_viewporter_create(server->wl_display);

	server->output_layout = wlr_output_layout_create(server->wl_display);
	wlr_xdg_output_manager_v1_create(server->wl_display, server->output_layout);
	server->output_mgr = wlr_output_manager_v1_create(server->wl_display);
	server->output_mgr_apply.notify = output_mgr_apply_cb;
	wl_signal_add(&server->output_mgr->events.apply, &server->output_mgr_apply);
	server->output_mgr_test.notify = output_mgr_test_cb;
	wl_signal_add(&server->output_mgr->events.test, &server->output_mgr_test);
	wl_list_init(&server->outputs);
	server->new_output.notify = server_new_output;
	if (server->session) {
		server->session_active.notify = handle_session_active;
		wl_signal_add(&server->session->events.active, &server->session_active);
	}
	wl_signal_add(&server->backend->events.new_output, &server->new_output);

	server->scene = wlr_scene_create();
	server->scene_layout =
		wlr_scene_attach_output_layout(server->scene, server->output_layout);
	server->bg_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_node_lower_to_bottom(&server->bg_tree->node);
	server->desktop_tree = wlr_scene_tree_create(&server->scene->tree);
	wlr_scene_node_place_above(&server->desktop_tree->node, &server->bg_tree->node);
	server->desktop_last_click_idx = -1;
	server->warmth_tree = wlr_scene_tree_create(&server->scene->tree);
	server->drag_icon_tree = wlr_scene_tree_create(&server->scene->tree);

	server->resize_outline = wlr_scene_tree_create(&server->scene->tree);
	for (int i = 0; i < 4; i++) {
		server->resize_borders[i] = wlr_scene_rect_create(
			server->resize_outline,
			1,
			1,
			server->cfg.accent_color
		);
	}
	wlr_scene_node_set_enabled(&server->resize_outline->node, false);

	server->resize_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display),
		resize_timer_cb,
		server
	);
	server->post_resize_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display),
		post_resize_timer_cb,
		server
	);
	server->anim_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display),
		anim_timer_cb,
		server
	);
	server->ln_repeat_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display),
		ln_repeat_timer_cb,
		server
	);
	server->desktop_poll_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display),
		desktop_poll_timer_cb,
		server
	);
	if (server->desktop_poll_timer) {
		wl_event_source_timer_update(server->desktop_poll_timer, 1000);
	}
	pthread_mutex_init(&server->cc_mutex, NULL);
	snprintf(server->power_mode, sizeof(server->power_mode), "balanced");
	server->notif_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display),
		notif_timer_cb,
		server
	);
	server->vol_cmd_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display),
		vol_cmd_timer_cb,
		server
	);
	server->vol_ui_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display),
		vol_ui_timer_cb,
		server
	);
	server->bar_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display),
		bar_timer_cb,
		server
	);
	wl_event_source_timer_update(server->bar_timer, 1000);

	wl_list_init(&server->toplevels);
	wl_list_init(&server->tile_order);
	server->xdg_shell = wlr_xdg_shell_create(server->wl_display, 3);
	server->new_xdg_toplevel.notify = server_new_xdg_toplevel;
	wl_signal_add(&server->xdg_shell->events.new_toplevel, &server->new_xdg_toplevel);
	server->new_xdg_popup.notify = server_new_xdg_popup;
	wl_signal_add(&server->xdg_shell->events.new_popup, &server->new_xdg_popup);

	server->xdg_deco_mgr = wlr_xdg_decoration_manager_v1_create(server->wl_display);
	wlr_screencopy_manager_v1_create(server->wl_display);
	server->new_xdg_decoration.notify = server_new_xdg_decoration;
	wl_signal_add(
		&server->xdg_deco_mgr->events.new_toplevel_decoration,
		&server->new_xdg_decoration
	);

	char ctheme[128] = "Breeze_Light";
	int csize = 26;
	detect_cursor_theme(ctheme, sizeof(ctheme), &csize);
	char csize_str[16];
	snprintf(csize_str, sizeof(csize_str), "%d", csize);
	setenv("XCURSOR_THEME", ctheme, 1);
	setenv("XCURSOR_SIZE", csize_str, 1);

	server->cursor = wlr_cursor_create();
	wlr_cursor_attach_output_layout(server->cursor, server->output_layout);
	server->cursor_mgr = wlr_xcursor_manager_create(ctheme, (uint32_t)csize);

	server->cursor_mode = CURSOR_PASSTHROUGH;
	server->cursor_motion.notify = server_cursor_motion;
	wl_signal_add(&server->cursor->events.motion, &server->cursor_motion);
	server->cursor_motion_absolute.notify = server_cursor_motion_absolute;
	wl_signal_add(&server->cursor->events.motion_absolute, &server->cursor_motion_absolute);
	server->cursor_button.notify = server_cursor_button;
	wl_signal_add(&server->cursor->events.button, &server->cursor_button);
	server->cursor_axis.notify = server_cursor_axis;
	wl_signal_add(&server->cursor->events.axis, &server->cursor_axis);
	server->cursor_frame.notify = server_cursor_frame;
	wl_signal_add(&server->cursor->events.frame, &server->cursor_frame);

	wl_list_init(&server->keyboards);
	server->new_input.notify = server_new_input;
	wl_signal_add(&server->backend->events.new_input, &server->new_input);

	server->seat = wlr_seat_create(server->wl_display, "seat0");
	server->request_cursor.notify = seat_request_cursor;
	wl_signal_add(&server->seat->events.request_set_cursor, &server->request_cursor);
	server->request_set_selection.notify = seat_request_set_selection;
	wl_signal_add(&server->seat->events.request_set_selection, &server->request_set_selection);
	server->request_start_drag.notify = seat_request_start_drag;
	wl_signal_add(&server->seat->events.request_start_drag, &server->request_start_drag);
	server->start_drag.notify = seat_start_drag;
	wl_signal_add(&server->seat->events.start_drag, &server->start_drag);
	server->cursor_shape_mgr = wlr_cursor_shape_manager_v1_create(server->wl_display, 1);
	if (server->cursor_shape_mgr) {
		server->request_set_cursor_shape.notify = seat_request_set_cursor_shape;
		wl_signal_add(&server->cursor_shape_mgr->events.request_set_shape, &server->request_set_cursor_shape);
	}
	server->relative_pointer_mgr = wlr_relative_pointer_manager_v1_create(server->wl_display);
	server->pointer_constraints = wlr_pointer_constraints_v1_create(server->wl_display);
	if (server->pointer_constraints) {
		server->new_pointer_constraint.notify = handle_new_pointer_constraint;
		wl_signal_add(&server->pointer_constraints->events.new_constraint, &server->new_pointer_constraint);
	}

	const char *socket = wl_display_add_socket_auto(server->wl_display);
	if (!socket) {
		wlr_log(WLR_ERROR, "Failed to add Wayland socket");
		wlr_backend_destroy(server->backend);
		destroy_worker_pool(server);
		wl_display_destroy(server->wl_display);
		free(server);
		return 1;
	}

	if (!wlr_backend_start(server->backend)) {
		wlr_log(WLR_ERROR, "Failed to start backend");
		wlr_backend_destroy(server->backend);
		destroy_worker_pool(server);
		wl_display_destroy(server->wl_display);
		free(server);
		return 1;
	}

	if (!server->user_pointer_active) center_cursor_on_startup_output(server);

	setenv("WAYLAND_DISPLAY", socket, 1);
	setenv("XDG_SESSION_TYPE", "wayland", 1);
	setenv("XDG_CURRENT_DESKTOP", "win:wlroots", 1);
	setenv("MOZ_ENABLE_WAYLAND", "1", 0);
	setenv("MOZ_DBUS_REMOTE", "1", 0);
	{
		const char *cur_dbus = getenv("DBUS_SESSION_BUS_ADDRESS");
		if (!cur_dbus || !cur_dbus[0] || strcmp(cur_dbus, "disabled:") == 0) {
			const char *rt = getenv("XDG_RUNTIME_DIR");
			if (rt && rt[0]) {
				char bus_sock[512];
				snprintf(bus_sock, sizeof(bus_sock), "%s/bus", rt);
				if (access(bus_sock, F_OK) != 0) {
					pid_t db_pid = fork();
					if (db_pid == 0) {
						setpriority(PRIO_PROCESS, 0, 0);
						struct sigaction dfl = {0};
						dfl.sa_handler = SIG_DFL;
						sigaction(SIGCHLD, &dfl, NULL);
						char addr_arg[544];
						snprintf(addr_arg, sizeof(addr_arg), "--address=unix:path=%s", bus_sock);
						execlp("dbus-daemon", "dbus-daemon", "--session", "--fork", addr_arg, (char *)NULL);
						_exit(127);
					} else if (db_pid > 0) {
						waitpid(db_pid, NULL, 0);
					}
				}
				if (access(bus_sock, F_OK) == 0) {
					char dbus_addr[544];
					snprintf(dbus_addr, sizeof(dbus_addr), "unix:path=%s", bus_sock);
					setenv("DBUS_SESSION_BUS_ADDRESS", dbus_addr, 1);
				}
			}
		}
	}
	start_xwayland_satellite(server);
	{
		const char *home = getenv("HOME");
		if (home && home[0]) {
			char pdir1[512], pdir2[512], pconf[512];
			snprintf(pdir1, sizeof(pdir1), "%s/.config", home);
			snprintf(pdir2, sizeof(pdir2), "%s/.config/xdg-desktop-portal", home);
			snprintf(pconf, sizeof(pconf), "%s/.config/xdg-desktop-portal/win-portals.conf", home);
			mkdir(pdir1, 0755);
			mkdir(pdir2, 0755);
			FILE *pf = fopen(pconf, "w");
			if (pf) {
				fprintf(pf,
					"[preferred]\n"
					"default=gtk;\n"
					"org.freedesktop.impl.portal.Access=gtk;\n"
					"org.freedesktop.impl.portal.AppChooser=gtk;\n"
					"org.freedesktop.impl.portal.FileChooser=gtk;\n"
					"org.freedesktop.impl.portal.Notification=gtk;\n"
					"org.freedesktop.impl.portal.OpenURI=gtk;\n"
					"org.freedesktop.impl.portal.ScreenCast=win;\n"
					"org.freedesktop.impl.portal.Screenshot=win;\n");
				fclose(pf);
			}
			char ldir1[512], ldir2[512], ldir3[512], ldir4[512], pfile[512];
			snprintf(ldir1, sizeof(ldir1), "%s/.local", home);
			snprintf(ldir2, sizeof(ldir2), "%s/.local/share", home);
			snprintf(ldir3, sizeof(ldir3), "%s/.local/share/xdg-desktop-portal", home);
			snprintf(ldir4, sizeof(ldir4), "%s/.local/share/xdg-desktop-portal/portals", home);
			snprintf(pfile, sizeof(pfile), "%s/.local/share/xdg-desktop-portal/portals/win.portal", home);
			mkdir(ldir1, 0755);
			mkdir(ldir2, 0755);
			mkdir(ldir3, 0755);
			mkdir(ldir4, 0755);
			FILE *wpf = fopen(pfile, "w");
			if (wpf) {
				fprintf(wpf,
					"[portal]\n"
					"DBusName=org.freedesktop.impl.portal.desktop.win\n"
					"Interfaces=org.freedesktop.impl.portal.ScreenCast;org.freedesktop.impl.portal.Screenshot;\n"
					"UseIn=win\n");
				fclose(wpf);
			}
		}
		pid_t env_pid = fork();
		if (env_pid == 0) {
			setpriority(PRIO_PROCESS, 0, 0);
			struct sigaction dfl = {0};
			dfl.sa_handler = SIG_DFL;
			sigaction(SIGCHLD, &dfl, NULL);
			if (test_mode) {
				execl("/bin/sh", "sh", "-c",
					"dbus-update-activation-environment --systemd WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE DISPLAY XCURSOR_THEME XCURSOR_SIZE DBUS_SESSION_BUS_ADDRESS 2>/dev/null || "
					"dbus-update-activation-environment WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE DISPLAY XCURSOR_THEME XCURSOR_SIZE DBUS_SESSION_BUS_ADDRESS 2>/dev/null",
					(char *)NULL);
			} else {
				execl("/bin/sh", "sh", "-c",
					"(dbus-update-activation-environment --systemd WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE DISPLAY XCURSOR_THEME XCURSOR_SIZE DBUS_SESSION_BUS_ADDRESS 2>/dev/null || "
					"dbus-update-activation-environment WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE DISPLAY XCURSOR_THEME XCURSOR_SIZE DBUS_SESSION_BUS_ADDRESS 2>/dev/null); "
					"pkill -f '/xdg-desktop-portal' 2>/dev/null || true",
					(char *)NULL);
			}
			_exit(127);
		} else if (env_pid > 0) {
			waitpid(env_pid, NULL, 0);
		}
	}
	init_tray_watcher(server);
	if (server->cfg.autostart_count > 0) {
		server->autostart_next_idx = 0;
		server->autostart_timer = wl_event_loop_add_timer(
			wl_display_get_event_loop(server->wl_display),
			autostart_timer_cb,
			server
		);
		if (server->autostart_timer) {
			wl_event_source_timer_update(server->autostart_timer, 300);
		} else {
			for (int i = 0; i < server->cfg.autostart_count; i++) {
				spawn_command_async(server, server->cfg.autostart[i]);
			}
		}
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
		(server->mod_mask == WLR_MODIFIER_ALT) ? "Alt" : "Super"
	);

	wl_display_run(server->wl_display);

	cleanup_session_processes(server);
	hide_switcher(server);
	if (server->corner_arc_active) wlr_buffer_drop(server->corner_arc_active);
	if (server->lock_wp_buf) wlr_buffer_unlock(server->lock_wp_buf);
	if (server->corner_arc_inactive) wlr_buffer_drop(server->corner_arc_inactive);
	for (int i = 0; i < server->app_count; i++) {
		if (server->apps[i].icon_buf) wlr_buffer_drop(server->apps[i].icon_buf);
	}
	if (server->xwayland_pid > 0) kill(server->xwayland_pid, SIGTERM);
	for (int i = 0; i < 8; i++) sc_stop_session(server, i);
	if (server->pw_loop && p_pw_thread_loop_stop) {
		p_pw_thread_loop_stop(server->pw_loop);
		p_pw_thread_loop_destroy(server->pw_loop);
	}
	if (server->pw_dl) dlclose(server->pw_dl);
	if (server->sc_notify_source) wl_event_source_remove(server->sc_notify_source);
	if (server->sc_notify_fd >= 0) close(server->sc_notify_fd);
	if (server->tray_source) wl_event_source_remove(server->tray_source);
	for (int i = 0; i < server->tray_count; i++) {
		if (server->tray_items[i].icon_buf) wlr_buffer_drop(server->tray_items[i].icon_buf);
	}
	if (server->pk_msg && p_sd_bus_message_unref) p_sd_bus_message_unref(server->pk_msg);
	if (server->sys_bus_source) wl_event_source_remove(server->sys_bus_source);
	if (server->sys_bus && p_sd_bus_unref) p_sd_bus_unref(server->sys_bus);
	if (server->tray_bus && p_sd_bus_unref) p_sd_bus_unref(server->tray_bus);
	if (server->sdbus_dl) dlclose(server->sdbus_dl);
	if (server->ipc_source) wl_event_source_remove(server->ipc_source);
	if (server->ipc_fd >= 0) { close(server->ipc_fd); unlink(server->ipc_path); }
	if (server->inotify_source) wl_event_source_remove(server->inotify_source);
	if (server->inotify_fd >= 0) close(server->inotify_fd);
	if (server->notif_timer) wl_event_source_remove(server->notif_timer);
	if (server->vol_cmd_timer) wl_event_source_remove(server->vol_cmd_timer);
	if (server->vol_ui_timer) wl_event_source_remove(server->vol_ui_timer);
	if (server->bar_timer) wl_event_source_remove(server->bar_timer);
	if (server->autostart_timer) wl_event_source_remove(server->autostart_timer);
	pthread_mutex_destroy(&server->cc_mutex);
	if (server->ln_repeat_timer) wl_event_source_remove(server->ln_repeat_timer);
	if (server->anim_timer) wl_event_source_remove(server->anim_timer);
	if (server->resize_timer) wl_event_source_remove(server->resize_timer);
	if (server->post_resize_timer) wl_event_source_remove(server->post_resize_timer);
	if (server->ss_cursor_timer) wl_event_source_remove(server->ss_cursor_timer);
	if (server->ss_freeze_timer) wl_event_source_remove(server->ss_freeze_timer);
	if (server->cp_timer) wl_event_source_remove(server->cp_timer);
	pthread_mutex_destroy(&server->child_pid_mutex);
	wl_display_destroy_clients(server->wl_display);
	wlr_scene_node_destroy(&server->scene->tree.node);
	wlr_xcursor_manager_destroy(server->cursor_mgr);
	wl_list_remove(&server->cursor_motion.link);
	wl_list_remove(&server->cursor_motion_absolute.link);
	wl_list_remove(&server->cursor_button.link);
	wl_list_remove(&server->cursor_axis.link);
	wl_list_remove(&server->cursor_frame.link);
	if (server->cursor_shape_mgr) wl_list_remove(&server->request_set_cursor_shape.link);
	wlr_cursor_destroy(server->cursor);
	wlr_allocator_destroy(server->allocator);
	wlr_renderer_destroy(server->renderer);
	if (server->session) wl_list_remove(&server->session_active.link);
	wlr_backend_destroy(server->backend);
	destroy_worker_pool(server);
	wl_display_destroy(server->wl_display);
	if (server->show_desktop_star_buf) wlr_buffer_drop(server->show_desktop_star_buf);
	free(server->desktop_clip_paths);
	free(server);
	pthread_mutex_lock(&win_app_icon_cache_mu);
	for (int i = 0; i < 128; i++) {
		if (win_app_icon_cache[i].sp) win_shared_pixels_unref(win_app_icon_cache[i].sp);
		memset(&win_app_icon_cache[i], 0, sizeof(win_app_icon_cache[i]));
	}
	win_app_icon_cache_bytes = 0;
	pthread_mutex_unlock(&win_app_icon_cache_mu);
	pthread_mutex_lock(&win_ph_cache_mu);
	for (int i = 0; i < 8; i++) {
		if (win_ph_cache[i].sp) win_shared_pixels_unref(win_ph_cache[i].sp);
		memset(&win_ph_cache[i], 0, sizeof(win_ph_cache[i]));
	}
	pthread_mutex_unlock(&win_ph_cache_mu);
	free(launcher_emojis);
	launcher_emojis = NULL;
	launcher_emoji_count = 0;
	launcher_emojis_loaded = false;

	return 0;
}
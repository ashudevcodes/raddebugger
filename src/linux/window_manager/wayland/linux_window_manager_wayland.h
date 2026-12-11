// Copyright (c) Epic Games Tools
// Licensed under the MIT license (https://opensource.org/license/mit/)

#ifndef LINUX_WINDOW_MANAGER_WAYLAND_H
#define LINUX_WINDOW_MANAGER_WAYLAND_H

//////////////////////////////
//~ rjf: Includes

// rjf: wayland's protocol headers use `global` as a listener member name, which
// collides with the codebase's `internal`/`global` convention macros.
#pragma push_macro("global")
#undef global
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <wayland-egl.h>
#include "protocols/generated/xdg-shell-client-protocol.h"
#include "protocols/generated/xdg-decoration-unstable-v1-client-protocol.h"
#pragma pop_macro("global")

#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>

#include "linux/window_manager/linux_window_manager_common.h"
#include "linux/window_manager/linux_window_manager_keysym.h"

//////////////////////////////
//~ rjf: Helpers

// rjf: raw evdev keycodes (wl_keyboard.key) for real keyboards fit in one byte,
// and the corresponding xkb keycodes are key + 8.
#define LNX_WM_KEYCODE_COUNT 256

// rjf: mime types we care about on a wl_data_offer. recorded per-offer so a
// paste can pick the best text format without a roundtrip.
#define LNX_WM_DataOfferMime_TextPlainUtf8 (1u << 0)
#define LNX_WM_DataOfferMime_TextPlain     (1u << 1)
#define LNX_WM_DataOfferMime_Utf8String    (1u << 2)
#define LNX_WM_DataOfferMime_String        (1u << 3)

//////////////////////////////
//~ rjf: Data Offer State

// rjf: wl_data_offer listener callbacks have no way to tell us which offer an
// event describes, so each offer gets a small wrapper that carries its
// advertised mime types.
typedef struct LNX_WM_DataOffer LNX_WM_DataOffer;
struct LNX_WM_DataOffer
{
  LNX_WM_DataOffer *next;
  struct wl_data_offer *offer;
  U32 mime_flags;
};

//////////////////////////////
//~ rjf: Output State

// rjf: one wrapper per wl_output global. the listener data pointer is the
// wrapper (not the shared state), so geometry/mode/scale/name events can land
// on the right output when several monitors are connected.
typedef struct LNX_WM_Output LNX_WM_Output;
struct LNX_WM_Output
{
  LNX_WM_Output *next;
  LNX_WM_Output *prev;

  struct wl_output *output;
  U32 global_name;

  //- rjf: wl_output.geometry
  Vec2S32 pos;
  Vec2S32 physical_size;
  int32_t transform;

  //- rjf: wl_output.mode (current mode only)
  Vec2S32 mode_dim;
  int32_t refresh_mhz;

  //- rjf: wl_output.scale / name / description
  int32_t scale;
  char name[128];
  char description[256];

  //- rjf: wl_output.done has described the full initial state
  B32 done;
};

//////////////////////////////
//~ rjf: Window State

typedef struct LNX_WM_Window LNX_WM_Window;
struct LNX_WM_Window
{
  LNX_WM_Window *next;
  LNX_WM_Window *prev;

  //- rjf: wayland surface objects
  struct wl_surface *surface;
  struct xdg_surface *xdg_surface;
  struct xdg_toplevel *xdg_toplevel;
  struct zxdg_toplevel_decoration_v1 *decoration; // optional

  //- rjf: geometry & window state
  Vec2S32 dim;
  Vec2F32 requested_pos;
  B32 configured;
  B32 is_activated;
  B32 is_fullscreen;
  B32 is_maximized;
  B32 resize_pending;
  B32 close_pending;

  //- rjf: client-side border info
  B32 custom_border;
  F32 custom_title_bar_thickness;
  F32 custom_edge_thickness;
  LNX_WM_WindowClientArea *first_client_area;
  LNX_WM_WindowClientArea *last_client_area;
};

//////////////////////////////
//~ rjf: State Bundle

typedef struct LNX_WM_State LNX_WM_State;
struct LNX_WM_State
{
  Arena *arena;

  //- rjf: wayland core objects
  struct wl_display *display;
  struct wl_registry *registry;
  struct wl_compositor *compositor;
  struct wl_shm *shm;
  struct wl_seat *seat;
  struct wl_pointer *pointer;
  struct wl_keyboard *keyboard;
  struct wl_data_device_manager *data_device_manager;
  struct wl_data_device *data_device;
  uint32_t seat_global_name;
  LNX_WM_Output *first_output;
  LNX_WM_Output *last_output;
  struct xdg_wm_base *xdg_wm_base;
  struct zxdg_decoration_manager_v1 *decoration_manager; // optional

  //- rjf: clipboard state
  Arena *clipboard_arena;
  String8 clipboard_text;
  struct wl_data_source *data_source;
  LNX_WM_DataOffer *pending_data_offer;
  LNX_WM_DataOffer *data_offer;
  LNX_WM_DataOffer *free_data_offer;

  //- rjf: cursors
  struct wl_cursor_theme *cursor_theme;
  struct wl_surface *cursor_surface;
  WM_Cursor last_set_cursor;

  //- rjf: pointer state
  LNX_WM_Window *pointer_focus;
  Vec2F32 pointer_pos;
  uint32_t pointer_enter_serial;

  //- rjf: keyboard state
  struct xkb_context *xkb_context;
  struct xkb_keymap *xkb_keymap;
  struct xkb_state *xkb_state;
  struct xkb_compose_table *xkb_compose_table;
  struct xkb_compose_state *xkb_compose_state;
  LNX_WM_Window *keyboard_focus;
  uint32_t last_input_serial;
  WM_Modifiers modifier_state;
  U64 key_down_state[(WM_Key_COUNT+63)/64];
  WM_Key keycode_to_key[LNX_WM_KEYCODE_COUNT];
  B32 keycode_right_sided[LNX_WM_KEYCODE_COUNT];

  //- rjf: client-side key repeat
  WM_Key repeat_key;
  B32 repeat_right_sided;
  U32 repeat_keycode;
  B32 repeat_keycode_valid;
  U64 repeat_next_us;
  U64 repeat_interval_us;
  U64 repeat_delay_us;
  U32 repeat_count;

  //- rjf: windows
  LNX_WM_Window *first_window;
  LNX_WM_Window *last_window;
  LNX_WM_Window *free_window;
  LNX_WM_WindowClientArea *free_client_area;

  //- rjf: graphics system info
  WM_SystemInfo gfx_info;
  B32 default_refresh_rate_set;

  //- rjf: per-frame event accumulation
  Arena *event_arena;
  WM_EventList *event_list;

  //- rjf: wakeup event
  int wakeup_fd;
};

//////////////////////////////
//~ rjf: Globals

global LNX_WM_State *lnx_wm_state = 0;

#endif // LINUX_WINDOW_MANAGER_WAYLAND_H

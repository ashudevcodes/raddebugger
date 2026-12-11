// Copyright (c) Epic Games Tools
// Licensed under the MIT license (https://opensource.org/license/mit/)

#include <string.h>
#include <locale.h>
#include <signal.h>
#include <linux/input-event-codes.h>

#include "shell/shell.h"

//////////////////////////////
//~ rjf: Generated Protocol Code

#include "protocols/generated/xdg-shell-client-protocol.c"
#include "protocols/generated/xdg-decoration-unstable-v1-client-protocol.c"

//////////////////////////////
//~ rjf: Helpers

internal void
lnx_wm_fatal(String8 title, String8 message)
{
  fprintf(stderr, "[X] %.*s\n%.*s\n\n", str8_varg(title), str8_varg(message));
  sh_message(1, title, message);
  abort_self(1);
}

//////////////////////////////
//~ rjf: Helpers

internal LNX_WM_Window *
lnx_wm_window_from_handle(WM_Window handle)
{
  LNX_WM_Window *result = (LNX_WM_Window *)handle.u64[0];
  return result;
}

internal WM_Event *
lnx_wm_event_push(WM_EventKind kind)
{
  WM_Event *result = 0;
  if(lnx_wm_state->event_arena != 0 && lnx_wm_state->event_list != 0)
  {
    result = wm_event_list_push_new(lnx_wm_state->event_arena, lnx_wm_state->event_list, kind);
  }
  return result;
}

internal LNX_WM_Window *
lnx_wm_window_from_surface(struct wl_surface *surface)
{
  LNX_WM_Window *result = 0;
  if(surface != 0)
  {
    for(LNX_WM_Window *w = lnx_wm_state->first_window; w != 0; w = w->next)
    {
      if(w->surface == surface)
      {
        result = w;
        break;
      }
    }
  }
  return result;
}

internal void
lnx_wm_compose_state_rebuild(void)
{
  LNX_WM_State *state = lnx_wm_state;
  if(state->xkb_compose_state != 0)
  {
    xkb_compose_state_unref(state->xkb_compose_state);
    state->xkb_compose_state = 0;
  }
  if(state->xkb_compose_table != 0)
  {
    xkb_compose_table_unref(state->xkb_compose_table);
    state->xkb_compose_table = 0;
  }
  if(state->xkb_context != 0)
  {
    const char *locale = setlocale(LC_CTYPE, 0);
    if(locale == 0)
    {
      locale = "C";
    }
    state->xkb_compose_table = xkb_compose_table_new_from_locale(state->xkb_context, locale, XKB_COMPOSE_COMPILE_NO_FLAGS);
    if(state->xkb_compose_table != 0)
    {
      state->xkb_compose_state = xkb_compose_state_new(state->xkb_compose_table, XKB_COMPOSE_STATE_NO_FLAGS);
    }
  }
}

internal void
lnx_wm_repeat_reset(void)
{
  lnx_wm_state->repeat_key = WM_Key_Null;
  lnx_wm_state->repeat_right_sided = 0;
  lnx_wm_state->repeat_keycode = 0;
  lnx_wm_state->repeat_keycode_valid = 0;
  lnx_wm_state->repeat_next_us = 0;
  lnx_wm_state->repeat_count = 0;
}

// rjf: clear all physical-key tracking. used whenever focus/keyboard ownership
// is lost, so stale key-down bits and recorded keycode mappings cannot survive.
internal void
lnx_wm_keyboard_state_clear(void)
{
  MemoryZeroArray(lnx_wm_state->key_down_state);
  MemoryZeroArray(lnx_wm_state->keycode_to_key);
  MemoryZeroArray(lnx_wm_state->keycode_right_sided);
  lnx_wm_state->modifier_state = 0;
  lnx_wm_repeat_reset();
}

// rjf: forget transient pointer state. the enter serial is only valid until
// the pointer leaves (or the pointer object is released); keeping it around
// would let wm_set_cursor send a stale serial to the compositor.
internal void
lnx_wm_pointer_state_clear(void)
{
  LNX_WM_State *state = lnx_wm_state;
  state->pointer_focus = 0;
  state->pointer_pos = v2f32(0, 0);
  state->pointer_enter_serial = 0;
  state->last_set_cursor = WM_Cursor_COUNT;
}

// rjf: run the shared border hit test against a window's client rect. returns
// HitKind_None for non-custom-border windows (or windows outside their rect).
internal LNX_WM_HitKind
lnx_wm_window_hit_test(LNX_WM_Window *w, Vec2F32 pos)
{
  LNX_WM_HitKind result = LNX_WM_HitKind_None;
  if(w != 0 && w->custom_border)
  {
    WM_Window handle = {(U64)w};
    result = lnx_wm_hit_test(wm_client_rect_from_window(handle),
                             w->custom_edge_thickness,
                             w->custom_title_bar_thickness,
                             w->first_client_area,
                             pos);
  }
  return result;
}

// rjf: mirror X11's notion of "is this position in the application's client
// area", including the title bar / edge / outside-rect cases that are handled
// by the compositor instead. also returns the hit kind for move/resize routing.
internal B32
lnx_wm_window_pos_is_client(LNX_WM_Window *w, Vec2F32 pos, LNX_WM_HitKind *out_hit)
{
  B32 result = 1;
  LNX_WM_HitKind hit = LNX_WM_HitKind_None;
  if(w != 0 && w->custom_border)
  {
    WM_Window handle = {(U64)w};
    Rng2F32 window_rect = wm_client_rect_from_window(handle);
    hit = lnx_wm_window_hit_test(w, pos);
    result = (contains_2f32(window_rect, pos) && hit == LNX_WM_HitKind_None);
  }
  if(out_hit != 0)
  {
    out_hit[0] = hit;
  }
  return result;
}

// rjf: map a hit kind to the cursor X11 uses while hovering that border region.
// title-bar/none keep the current cursor (out_apply stays false), matching X11.
internal WM_Cursor
lnx_wm_cursor_from_hit(LNX_WM_HitKind hit, B32 *out_apply)
{
  WM_Cursor cursor = WM_Cursor_Pointer;
  B32 apply = 0;
  switch(hit)
  {
    default:{}break;
    case LNX_WM_HitKind_ResizeLeft:
    case LNX_WM_HitKind_ResizeRight:     {cursor = WM_Cursor_LeftRight; apply = 1;}break;
    case LNX_WM_HitKind_ResizeTop:
    case LNX_WM_HitKind_ResizeBottom:    {cursor = WM_Cursor_UpDown;    apply = 1;}break;
    case LNX_WM_HitKind_ResizeTopLeft:
    case LNX_WM_HitKind_ResizeBottomRight:{cursor = WM_Cursor_DownRight; apply = 1;}break;
    case LNX_WM_HitKind_ResizeTopRight:
    case LNX_WM_HitKind_ResizeBottomLeft: {cursor = WM_Cursor_UpRight;   apply = 1;}break;
  }
  if(out_apply != 0)
  {
    out_apply[0] = apply;
  }
  return cursor;
}

// rjf: true while the pointer is hovering a resize edge, where the compositor
// cursor wins. this mirrors X11's deferred cursor application (the app's
// wm_set_cursor updates its preference, but motion over a border overrides it).
internal B32
lnx_wm_pointer_over_resize_edge(void)
{
  LNX_WM_Window *w = lnx_wm_state->pointer_focus;
  B32 result = 0;
  if(w != 0)
  {
    LNX_WM_HitKind hit = lnx_wm_window_hit_test(w, lnx_wm_state->pointer_pos);
    B32 apply = 0;
    lnx_wm_cursor_from_hit(hit, &apply);
    result = apply;
  }
  return result;
}

// rjf: cursor theme names, with fallbacks for themes that omit the "double
// arrow" aliases or X_cursor.
internal void
lnx_wm_cursor_names_from_wm_cursor(WM_Cursor cursor, const char **out_name, const char **out_fallback)
{
  const char *name = "left_ptr";
  const char *fallback = 0;
  switch(cursor)
  {
    default:
    case WM_Cursor_Pointer:         {name = "left_ptr";                                }break;
    case WM_Cursor_IBar:            {name = "text";                                    }break;
    case WM_Cursor_LeftRight:       {name = "sb_h_double_arrow";                       }break;
    case WM_Cursor_UpDown:          {name = "sb_v_double_arrow";                       }break;
    case WM_Cursor_DownRight:       {name = "bd_double_arrow"; fallback = "se-resize"; }break;
    case WM_Cursor_UpRight:         {name = "fd_double_arrow"; fallback = "ne-resize"; }break;
    case WM_Cursor_UpDownLeftRight: {name = "fleur";                                   }break;
    case WM_Cursor_HandPoint:       {name = "pointer";                                 }break;
    case WM_Cursor_Disabled:        {name = "X_cursor"; fallback = "left_ptr";         }break;
  }
  if(out_name != 0)     {out_name[0] = name;}
  if(out_fallback != 0) {out_fallback[0] = fallback;}
}

// rjf: attach a cursor image to a fresh cursor surface and tell the seat about
// it. `force` re-applies even when the WM_Cursor value has not changed (needed
// after enter, because set_cursor requires the enter serial).
internal void
lnx_wm_cursor_apply(WM_Cursor cursor, B32 force)
{
  LNX_WM_State *state = lnx_wm_state;
  if(state->pointer == 0 || state->cursor_theme == 0 || state->compositor == 0 ||
     state->pointer_enter_serial == 0)
  {
    return;
  }
  if(!force && state->last_set_cursor == cursor && state->cursor_surface != 0)
  {
    return;
  }
  const char *name = 0;
  const char *fallback = 0;
  lnx_wm_cursor_names_from_wm_cursor(cursor, &name, &fallback);
  struct wl_cursor *theme_cursor = wl_cursor_theme_get_cursor(state->cursor_theme, name);
  if(theme_cursor == 0 && fallback != 0)
  {
    theme_cursor = wl_cursor_theme_get_cursor(state->cursor_theme, fallback);
  }
  if(theme_cursor == 0 || theme_cursor->image_count == 0 ||
     theme_cursor->images == 0 || theme_cursor->images[0] == 0)
  {
    return;
  }
  struct wl_cursor_image *image = theme_cursor->images[0];
  struct wl_buffer *buffer = wl_cursor_image_get_buffer(image);
  if(buffer == 0)
  {
    return;
  }
  struct wl_surface *surface = wl_compositor_create_surface(state->compositor);
  if(surface == 0)
  {
    return;
  }
  wl_surface_attach(surface, buffer, 0, 0);
  wl_surface_commit(surface);
  wl_pointer_set_cursor(state->pointer, state->pointer_enter_serial, surface,
                        (int32_t)image->hotspot_x, (int32_t)image->hotspot_y);
  if(state->cursor_surface != 0)
  {
    wl_surface_destroy(state->cursor_surface);
  }
  state->cursor_surface = surface;
  state->last_set_cursor = cursor;
}

//////////////////////////////
//~ rjf: Clipboard Helpers

internal LNX_WM_DataOffer *
lnx_wm_data_offer_alloc(LNX_WM_State *state, struct wl_data_offer *offer)
{
  LNX_WM_DataOffer *o = state->free_data_offer;
  if(o != 0)
  {
    SLLStackPop(state->free_data_offer);
  }
  else
  {
    o = push_array(state->arena, LNX_WM_DataOffer, 1);
  }
  MemoryZeroStruct(o);
  o->offer = offer;
  return o;
}

// rjf: destroy the protocol object and recycle the wrapper. safe with a null
// wrapper or an already-destroyed offer. `local_only` forgets the proxy without
// sending a destructor request; that is required when the compositor has
// already destroyed the object (e.g. it belongs to a removed seat), because a
// request targeting a dead id is a protocol error.
internal void
lnx_wm_data_offer_release(LNX_WM_State *state, LNX_WM_DataOffer *o, B32 local_only)
{
  if(o == 0)
  {
    return;
  }
  if(o->offer != 0)
  {
    if(local_only)
    {
      wl_proxy_destroy((struct wl_proxy *)o->offer);
    }
    else
    {
      wl_data_offer_destroy(o->offer);
    }
    o->offer = 0;
  }
  o->mime_flags = 0;
  SLLStackPush(state->free_data_offer, o);
}

// rjf: pick the best text mime type the source advertised. UTF-8 variants win
// over legacy text types so non-ASCII text round-trips correctly.
internal const char *
lnx_wm_clipboard_mime_from_offer(LNX_WM_DataOffer *o)
{
  const char *result = 0;
  if(o != 0)
  {
    if(o->mime_flags & LNX_WM_DataOfferMime_TextPlainUtf8)
    {
      result = "text/plain;charset=utf-8";
    }
    else if(o->mime_flags & LNX_WM_DataOfferMime_Utf8String)
    {
      result = "UTF8_STRING";
    }
    else if(o->mime_flags & LNX_WM_DataOfferMime_TextPlain)
    {
      result = "text/plain";
    }
    else if(o->mime_flags & LNX_WM_DataOfferMime_String)
    {
      result = "STRING";
    }
  }
  return result;
}

// rjf: tear down the data device & all clipboard objects. `local_only` is used
// from the seat-removal path, where the compositor may already have destroyed
// these objects; forgetting the proxies locally avoids sending destructor
// requests to dead ids. other callers use the normal protocol destructors.
internal void
lnx_wm_data_device_teardown(LNX_WM_State *state, B32 local_only)
{
  if(state->pending_data_offer != 0)
  {
    lnx_wm_data_offer_release(state, state->pending_data_offer, local_only);
    state->pending_data_offer = 0;
  }
  if(state->data_offer != 0)
  {
    lnx_wm_data_offer_release(state, state->data_offer, local_only);
    state->data_offer = 0;
  }
  if(state->data_source != 0)
  {
    if(local_only)
    {
      wl_proxy_destroy((struct wl_proxy *)state->data_source);
    }
    else
    {
      wl_data_source_destroy(state->data_source);
    }
    state->data_source = 0;
  }
  if(state->data_device != 0)
  {
    if(local_only)
    {
      wl_proxy_destroy((struct wl_proxy *)state->data_device);
    }
    else if(wl_data_device_get_version(state->data_device) >= WL_DATA_DEVICE_RELEASE_SINCE_VERSION)
    {
      wl_data_device_release(state->data_device);
    }
    else
    {
      wl_data_device_destroy(state->data_device);
    }
    state->data_device = 0;
  }
}

// rjf: read an offer's text data. the request goes to the source via a pipe;
// while waiting for data we service the display so the source can make
// progress. everything is bounded by a short deadline so a wedged peer cannot
// block the UI. uses the prepare/read/cancel pattern rather than
// wl_display_dispatch, so it never blocks on the shared display socket.
internal String8
lnx_wm_clipboard_read_offer(Arena *arena, LNX_WM_DataOffer *offer)
{
  LNX_WM_State *state = lnx_wm_state;
  String8 result = str8_zero();
  const char *mime = lnx_wm_clipboard_mime_from_offer(offer);
  if(state->display == 0 || offer == 0 || offer->offer == 0 || mime == 0)
  {
    return result;
  }

  //- rjf: create the transfer pipe & ask the source for the data
  int pipe_fds[2] = {-1, -1};
  if(pipe2(pipe_fds, O_CLOEXEC) != 0)
  {
    return result;
  }
  wl_data_offer_receive(offer->offer, mime, pipe_fds[1]);
  close(pipe_fds[1]);
  wl_display_flush(state->display);

  //- rjf: read until EOF or timeout, pumping incoming display events
  Temp scratch = scratch_begin(&arena, 1);
  String8List chunks = {0};
  U8 buffer[4096];
  U64 deadline_us = now_time_us() + 400000;
  B32 done = 0;
  while(!done)
  {
    U64 now_us = now_time_us();
    if(now_us >= deadline_us)
    {
      break;
    }
    int timeout_ms = (int)(((deadline_us - now_us) + 999) / 1000);

    B32 display_read_prepared = 0;
    if(wl_display_prepare_read(state->display) == 0)
    {
      display_read_prepared = 1;
      wl_display_flush(state->display);
    }
    else
    {
      //- rjf: queued events must be dispatched before we can prepare a read
      if(wl_display_dispatch_pending(state->display) < 0)
      {
        break;
      }
    }

    struct pollfd poll_fds[2] =
    {
      { .fd = wl_display_get_fd(state->display), .events = POLLIN },
      { .fd = pipe_fds[0],                       .events = POLLIN },
    };
    int poll_status = poll(poll_fds, ArrayCount(poll_fds), timeout_ms);
    if(poll_status < 0)
    {
      if(display_read_prepared)
      {
        wl_display_cancel_read(state->display);
      }
      if(errno == EINTR)
      {
        continue;
      }
      break;
    }
    if(display_read_prepared)
    {
      if(poll_status > 0 && (poll_fds[0].revents & (POLLIN|POLLERR|POLLHUP)))
      {
        wl_display_read_events(state->display);
      }
      else
      {
        wl_display_cancel_read(state->display);
      }
    }
    if(wl_display_dispatch_pending(state->display) < 0)
    {
      break;
    }
    if(poll_status == 0)
    {
      break;
    }
    if(poll_fds[1].revents & (POLLIN|POLLERR|POLLHUP))
    {
      ssize_t read_size = read(pipe_fds[0], buffer, sizeof(buffer));
      if(read_size > 0)
      {
        String8 chunk = str8_copy(scratch.arena, str8(buffer, (U64)read_size));
        str8_list_push(scratch.arena, &chunks, chunk);
      }
      else if(read_size == 0)
      {
        done = 1;
      }
      else if(errno != EINTR)
      {
        done = 1;
      }
    }
  }
  close(pipe_fds[0]);

  if(chunks.total_size > 0)
  {
    result = str8_list_join(arena, &chunks, 0);
  }
  scratch_end(scratch);
  return result;
}

//////////////////////////////
//~ rjf: Listener Forward Declarations

internal const struct wl_seat_listener lnx_wm_seat_listener;
internal const struct wl_pointer_listener lnx_wm_pointer_listener;
internal const struct wl_keyboard_listener lnx_wm_keyboard_listener;
internal const struct wl_data_device_listener lnx_wm_data_device_listener;
internal const struct wl_data_offer_listener lnx_wm_data_offer_listener;
internal const struct wl_data_source_listener lnx_wm_data_source_listener;
internal const struct wl_output_listener lnx_wm_output_listener;
internal const struct xdg_wm_base_listener lnx_wm_xdg_wm_base_listener;
internal const struct xdg_surface_listener lnx_wm_xdg_surface_listener;
internal const struct xdg_toplevel_listener lnx_wm_xdg_toplevel_listener;
internal const struct zxdg_toplevel_decoration_v1_listener lnx_wm_decoration_listener;

//////////////////////////////
//~ rjf: Registry Listener

internal void
lnx_wm_registry_global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  if(strcmp(interface, wl_compositor_interface.name) == 0)
  {
    state->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, Min(version, (uint32_t)4));
  }
  else if(strcmp(interface, wl_shm_interface.name) == 0)
  {
    state->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
  }
  else if(strcmp(interface, wl_seat_interface.name) == 0)
  {
    state->seat_global_name = name;
    state->seat = wl_registry_bind(registry, name, &wl_seat_interface, Min(version, (uint32_t)wl_seat_interface.version));
    wl_seat_add_listener(state->seat, &lnx_wm_seat_listener, state);
  }
  else if(strcmp(interface, wl_data_device_manager_interface.name) == 0)
  {
    state->data_device_manager = wl_registry_bind(registry, name, &wl_data_device_manager_interface, Min(version, (uint32_t)3));
  }
  else if(strcmp(interface, wl_output_interface.name) == 0)
  {
    // rjf: v4 adds name/description, which the monitor APIs report. bind no
    // higher than that so older compositors keep working.
    struct wl_output *output = wl_registry_bind(registry, name, &wl_output_interface, Min(version, (uint32_t)4));
    LNX_WM_Output *o = push_array(state->arena, LNX_WM_Output, 1);
    MemoryZeroStruct(o);
    o->output = output;
    o->global_name = name;
    o->scale = 1;
    wl_output_add_listener(output, &lnx_wm_output_listener, o);
    DLLPushBack(state->first_output, state->last_output, o);
  }
  else if(strcmp(interface, xdg_wm_base_interface.name) == 0)
  {
    state->xdg_wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
    xdg_wm_base_add_listener(state->xdg_wm_base, &lnx_wm_xdg_wm_base_listener, state);
  }
  else if(strcmp(interface, zxdg_decoration_manager_v1_interface.name) == 0)
  {
    state->decoration_manager = wl_registry_bind(registry, name, &zxdg_decoration_manager_v1_interface, 1);
  }
}

internal void
lnx_wm_registry_global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  if(state->seat_global_name != 0 && name == state->seat_global_name)
  {
    // rjf: the seat is gone, so its data device can no longer be used. the
    // keyboard/pointer objects are left alone (they simply stop delivering
    // events) to avoid disrupting their existing teardown paths.
    lnx_wm_data_device_teardown(state, 1);
    state->seat_global_name = 0;
  }
  //- rjf: drop the matching output's protocol object & bookkeeping. monitors
  // enumerated afterwards simply skip it.
  for(LNX_WM_Output *o = state->first_output, *next = 0; o != 0; o = next)
  {
    next = o->next;
    if(o->global_name == name)
    {
      wl_output_destroy(o->output);
      DLLRemove(state->first_output, state->last_output, o);
      break;
    }
  }
}

internal const struct wl_registry_listener lnx_wm_registry_listener =
{
  lnx_wm_registry_global,
  lnx_wm_registry_global_remove,
};

//////////////////////////////
//~ rjf: Seat Listener

internal void
lnx_wm_seat_capabilities(void *data, struct wl_seat *seat, uint32_t capabilities)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  B32 have_keyboard = ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) != 0);
  if(have_keyboard && state->keyboard == 0)
  {
    state->keyboard = wl_seat_get_keyboard(seat);
    wl_keyboard_add_listener(state->keyboard, &lnx_wm_keyboard_listener, state);
  }
  else if(!have_keyboard && state->keyboard != 0)
  {
    if(wl_keyboard_get_version(state->keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION)
    {
      wl_keyboard_release(state->keyboard);
    }
    else
    {
      wl_keyboard_destroy(state->keyboard);
    }
    state->keyboard = 0;
    state->keyboard_focus = 0;
    lnx_wm_keyboard_state_clear();
  }
  B32 have_pointer = ((capabilities & WL_SEAT_CAPABILITY_POINTER) != 0);
  if(have_pointer && state->pointer == 0)
  {
    state->pointer = wl_seat_get_pointer(seat);
    wl_pointer_add_listener(state->pointer, &lnx_wm_pointer_listener, state);
  }
  else if(!have_pointer && state->pointer != 0)
  {
    if(wl_pointer_get_version(state->pointer) >= WL_POINTER_RELEASE_SINCE_VERSION)
    {
      wl_pointer_release(state->pointer);
    }
    else
    {
      wl_pointer_destroy(state->pointer);
    }
    state->pointer = 0;
    lnx_wm_pointer_state_clear();
    if(state->cursor_surface != 0)
    {
      wl_surface_destroy(state->cursor_surface);
      state->cursor_surface = 0;
    }
  }
}

internal void
lnx_wm_seat_name(void *data, struct wl_seat *seat, const char *name)
{
}

internal const struct wl_seat_listener lnx_wm_seat_listener =
{
  lnx_wm_seat_capabilities,
  lnx_wm_seat_name,
};

//////////////////////////////
//~ rjf: Pointer Listener

internal void
lnx_wm_pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface, wl_fixed_t surface_x, wl_fixed_t surface_y)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  state->pointer_enter_serial = serial;
  state->pointer_pos = v2f32((F32)wl_fixed_to_double(surface_x), (F32)wl_fixed_to_double(surface_y));
  state->pointer_focus = lnx_wm_window_from_surface(surface);

  //- rjf: the compositor leaves the pointer image undefined on enter, so set
  // it immediately; border regions get their resize cursor, everything else
  // starts as the normal pointer (the UI overrides it via wm_set_cursor).
  WM_Cursor cursor = WM_Cursor_Pointer;
  B32 apply_border_cursor = 0;
  LNX_WM_Window *w = state->pointer_focus;
  if(w != 0 && w->custom_border)
  {
    LNX_WM_HitKind hit = lnx_wm_window_hit_test(w, state->pointer_pos);
    cursor = lnx_wm_cursor_from_hit(hit, &apply_border_cursor);
  }
  if(!apply_border_cursor)
  {
    cursor = WM_Cursor_Pointer;
  }
  lnx_wm_cursor_apply(cursor, 1);
}

internal void
lnx_wm_pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  lnx_wm_pointer_state_clear();
}

internal void
lnx_wm_pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time, wl_fixed_t surface_x, wl_fixed_t surface_y)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  state->pointer_pos = v2f32((F32)wl_fixed_to_double(surface_x), (F32)wl_fixed_to_double(surface_y));
  LNX_WM_Window *w = state->pointer_focus;
  if(w == 0)
  {
    return;
  }

  //- rjf: pipe motion to the application
  WM_Event *e = lnx_wm_event_push(WM_EventKind_MouseMove);
  if(e != 0)
  {
    e->window.u64[0] = (U64)w;
    e->timestamp_us = (U64)time * 1000;
    e->modifiers = state->modifier_state;
    e->pos = state->pointer_pos;
  }

  //- rjf: mirror X11's border cursor selection
  if(w->custom_border)
  {
    LNX_WM_HitKind hit = lnx_wm_window_hit_test(w, state->pointer_pos);
    B32 apply_border_cursor = 0;
    WM_Cursor cursor = lnx_wm_cursor_from_hit(hit, &apply_border_cursor);
    if(apply_border_cursor)
    {
      lnx_wm_cursor_apply(cursor, 0);
    }
  }
}

internal void
lnx_wm_pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time, uint32_t button, uint32_t button_state)
{
  LNX_WM_State *state = (LNX_WM_State *)data;

  // rjf: clipboard copies can be triggered by a menu click, so remember the
  // button serial too; wl_data_device.set_selection needs a serial from a real
  // input event. (keyboard enter/key/modifiers already do this.)
  state->last_input_serial = serial;
  LNX_WM_Window *w = state->pointer_focus;
  if(w == 0)
  {
    return;
  }
  B32 pressed = (button_state == WL_POINTER_BUTTON_STATE_PRESSED);
  Vec2F32 pos = state->pointer_pos;

  //- rjf: non-client presses are handed to the compositor for interactive
  // move/resize; releases there (and in the title bar) produce no app event.
  LNX_WM_HitKind hit = LNX_WM_HitKind_None;
  B32 in_client_area = lnx_wm_window_pos_is_client(w, pos, &hit);
  if(!in_client_area)
  {
    if(pressed && w->xdg_toplevel != 0)
    {
      switch(hit)
      {
        default:{}break;
        case LNX_WM_HitKind_Move:
        {
          xdg_toplevel_move(w->xdg_toplevel, state->seat, serial);
        }break;
        case LNX_WM_HitKind_ResizeLeft:
        {
          xdg_toplevel_resize(w->xdg_toplevel, state->seat, serial, XDG_TOPLEVEL_RESIZE_EDGE_LEFT);
        }break;
        case LNX_WM_HitKind_ResizeRight:
        {
          xdg_toplevel_resize(w->xdg_toplevel, state->seat, serial, XDG_TOPLEVEL_RESIZE_EDGE_RIGHT);
        }break;
        case LNX_WM_HitKind_ResizeTop:
        {
          xdg_toplevel_resize(w->xdg_toplevel, state->seat, serial, XDG_TOPLEVEL_RESIZE_EDGE_TOP);
        }break;
        case LNX_WM_HitKind_ResizeBottom:
        {
          xdg_toplevel_resize(w->xdg_toplevel, state->seat, serial, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM);
        }break;
        case LNX_WM_HitKind_ResizeTopLeft:
        {
          xdg_toplevel_resize(w->xdg_toplevel, state->seat, serial, XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT);
        }break;
        case LNX_WM_HitKind_ResizeTopRight:
        {
          xdg_toplevel_resize(w->xdg_toplevel, state->seat, serial, XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT);
        }break;
        case LNX_WM_HitKind_ResizeBottomLeft:
        {
          xdg_toplevel_resize(w->xdg_toplevel, state->seat, serial, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT);
        }break;
        case LNX_WM_HitKind_ResizeBottomRight:
        {
          xdg_toplevel_resize(w->xdg_toplevel, state->seat, serial, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT);
        }break;
      }
    }
    return;
  }

  //- rjf: map pointer buttons to WM keys
  WM_Key key = WM_Key_Null;
  switch(button)
  {
    default:{}break;
    case BTN_LEFT:   {key = WM_Key_LeftMouseButton;}break;
    case BTN_MIDDLE: {key = WM_Key_MiddleMouseButton;}break;
    case BTN_RIGHT:  {key = WM_Key_RightMouseButton;}break;
  }
  if(key != WM_Key_Null)
  {
    WM_Event *e = lnx_wm_event_push(pressed ? WM_EventKind_Press : WM_EventKind_Release);
    if(e != 0)
    {
      e->window.u64[0] = (U64)w;
      e->timestamp_us = (U64)time * 1000;
      e->modifiers = state->modifier_state;
      e->key = key;
      e->pos = pos;
    }
  }
}

internal void
lnx_wm_pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis, wl_fixed_t value)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  LNX_WM_Window *w = state->pointer_focus;
  if(w == 0)
  {
    return;
  }

  //- rjf: wayland axis values are positive down/right. weston (and the
  // ecosystem that follows it) uses 10 axis units per wheel notch, and X11
  // maps one wheel notch to +/-120, so scale by 12 to get the same magnitude
  // (vertical down +120, horizontal right +120). skip zero-valued axes.
  F32 axis_value = (F32)wl_fixed_to_double(value);
  if(axis_value == 0.f)
  {
    return;
  }
  F32 const axis_to_x11_scroll = 12.f;
  Vec2F32 delta = v2f32(0, 0);
  switch(axis)
  {
    default:{}break;
    case WL_POINTER_AXIS_VERTICAL_SCROLL:   {delta.y = axis_value * axis_to_x11_scroll;}break;
    case WL_POINTER_AXIS_HORIZONTAL_SCROLL: {delta.x = axis_value * axis_to_x11_scroll;}break;
  }
  if(delta.x == 0.f && delta.y == 0.f)
  {
    return;
  }
  WM_Event *e = lnx_wm_event_push(WM_EventKind_Scroll);
  if(e != 0)
  {
    e->window.u64[0] = (U64)w;
    e->timestamp_us = (U64)time * 1000;
    e->modifiers = state->modifier_state;
    e->delta = delta;
    e->pos = state->pointer_pos;
  }
}

internal void
lnx_wm_pointer_frame(void *data, struct wl_pointer *pointer)
{
}

internal void
lnx_wm_pointer_axis_source(void *data, struct wl_pointer *pointer, uint32_t axis_source)
{
}

internal void
lnx_wm_pointer_axis_stop(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis)
{
}

internal void
lnx_wm_pointer_axis_discrete(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t discrete)
{
}

internal void
lnx_wm_pointer_axis_value120(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t value120)
{
}

internal void
lnx_wm_pointer_axis_relative_direction(void *data, struct wl_pointer *pointer, uint32_t axis, uint32_t direction)
{
}

internal const struct wl_pointer_listener lnx_wm_pointer_listener =
{
  lnx_wm_pointer_enter,
  lnx_wm_pointer_leave,
  lnx_wm_pointer_motion,
  lnx_wm_pointer_button,
  lnx_wm_pointer_axis,
  lnx_wm_pointer_frame,
  lnx_wm_pointer_axis_source,
  lnx_wm_pointer_axis_stop,
  lnx_wm_pointer_axis_discrete,
  lnx_wm_pointer_axis_value120,
  lnx_wm_pointer_axis_relative_direction,
};

//////////////////////////////
//~ rjf: Keyboard Listener

internal U32
lnx_wm_keyboard_utf32_from_keysym(LNX_WM_State *state, xkb_keysym_t keysym, U32 keycode)
{
  U32 result = 0;
  B32 handled_by_compose = 0;
  if(state->xkb_compose_state != 0)
  {
    xkb_compose_state_feed(state->xkb_compose_state, keysym);
    enum xkb_compose_status status = xkb_compose_state_get_status(state->xkb_compose_state);
    if(status == XKB_COMPOSE_COMPOSED)
    {
      U8 composed_text[64];
      int composed_size = xkb_compose_state_get_utf8(state->xkb_compose_state, (char *)composed_text, sizeof(composed_text));
      if(composed_size > 0)
      {
        UnicodeDecode decode = utf8_decode(composed_text, (U64)composed_size);
        result = decode.codepoint;
      }
      handled_by_compose = 1;
    }
    else if(status == XKB_COMPOSE_COMPOSING)
    {
      // rjf: keep accumulating a compose sequence; no text yet
      result = 0;
      handled_by_compose = 1;
    }
  }
  if(!handled_by_compose && state->xkb_state != 0)
  {
    result = xkb_state_key_get_utf32(state->xkb_state, keycode);
  }
  return result;
}

internal void
lnx_wm_keyboard_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format, int32_t fd, uint32_t size)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  if(format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && state->xkb_context != 0 && size > 0)
  {
    void *mapped = mmap(0, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if(mapped != MAP_FAILED)
    {
      struct xkb_keymap *keymap = xkb_keymap_new_from_string(state->xkb_context, (const char *)mapped, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
      munmap(mapped, size);
      if(keymap != 0)
      {
        struct xkb_state *new_state = xkb_state_new(keymap);
        if(new_state != 0)
        {
          if(state->xkb_state != 0)
          {
            xkb_state_unref(state->xkb_state);
          }
          if(state->xkb_keymap != 0)
          {
            xkb_keymap_unref(state->xkb_keymap);
          }
          state->xkb_keymap = keymap;
          state->xkb_state = new_state;
        }
        else
        {
          xkb_keymap_unref(keymap);
        }
      }
    }
  }
  close(fd);
  lnx_wm_compose_state_rebuild();
  lnx_wm_keyboard_state_clear();
}

internal void
lnx_wm_keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface, struct wl_array *keys)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  state->last_input_serial = serial;
  LNX_WM_Window *w = lnx_wm_window_from_surface(surface);
  state->keyboard_focus = w;
  lnx_wm_keyboard_state_clear();
  if(keys != 0)
  {
    uint32_t *key = (uint32_t *)keys->data;
    U64 key_count = keys->size / sizeof(uint32_t);
    for(U64 i = 0; i < key_count; i++)
    {
      B32 right_sided = 0;
      xkb_keysym_t keysym = (state->xkb_state != 0 ? xkb_state_key_get_one_sym(state->xkb_state, key[i] + 8) : XKB_KEY_NoSymbol);
      WM_Key wm_key = lnx_wm_key_from_keysym((KeySym)keysym, &right_sided);
      if(wm_key != WM_Key_Null)
      {
        state->key_down_state[wm_key/64] |= (1ull << (wm_key%64));
        if(key[i] < LNX_WM_KEYCODE_COUNT)
        {
          state->keycode_to_key[key[i]] = wm_key;
          state->keycode_right_sided[key[i]] = right_sided;
        }
      }
    }
  }
}

internal void
lnx_wm_keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  state->last_input_serial = serial;
  LNX_WM_Window *w = lnx_wm_window_from_surface(surface);
  if(state->keyboard_focus != 0)
  {
    if(w == 0)
    {
      w = state->keyboard_focus;
    }
    state->keyboard_focus = 0;
  }
  lnx_wm_keyboard_state_clear();
  WM_Event *e = lnx_wm_event_push(WM_EventKind_WindowLoseFocus);
  if(e != 0)
  {
    e->window.u64[0] = (U64)w;
  }
}

internal B32
lnx_wm_key_is_modifier(WM_Key key)
{
  B32 result = 0;
  switch(key)
  {
    case WM_Key_Shift:
    case WM_Key_Ctrl:
    case WM_Key_Alt:
    case WM_Key_CapsLock:
    case WM_Key_NumLock:
    case WM_Key_ScrollLock:
    {
      result = 1;
    }break;
    default: {}break;
  }
  return result;
}

internal void
lnx_wm_keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t time, uint32_t key, uint32_t key_state)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  state->last_input_serial = serial;
  U32 keycode = key + 8;
  xkb_keysym_t keysym = (state->xkb_state != 0 ? xkb_state_key_get_one_sym(state->xkb_state, keycode) : XKB_KEY_NoSymbol);
  B32 right_sided = 0;
  WM_Key wm_key = lnx_wm_key_from_keysym((KeySym)keysym, &right_sided);
  B32 pressed = (key_state == WL_KEYBOARD_KEY_STATE_PRESSED);
  B32 keycode_in_range = (key < LNX_WM_KEYCODE_COUNT);
  U64 timestamp_us = (U64)time * 1000;
  LNX_WM_Window *window = state->keyboard_focus;
  WM_Window handle = {(U64)window};

  //- rjf: resolve the WM key for bookkeeping. on release, prefer the key
  // recorded for this physical keycode at press time, because the current
  // translation depends on modifier state which may have changed (e.g. hold
  // '1', press Shift, release '1' -> keysym is '!', not '1').
  WM_Key mapped_key = (keycode_in_range ? state->keycode_to_key[key] : WM_Key_Null);
  WM_Key event_key = wm_key;
  B32 event_right_sided = right_sided;
  if(!pressed && mapped_key != WM_Key_Null)
  {
    event_key = mapped_key;
    event_right_sided = (keycode_in_range ? state->keycode_right_sided[key] : right_sided);
  }

  //- rjf: update key down state
  if(pressed)
  {
    if(wm_key != WM_Key_Null)
    {
      state->key_down_state[wm_key/64] |= (1ull << (wm_key%64));
      if(keycode_in_range)
      {
        state->keycode_to_key[key] = wm_key;
        state->keycode_right_sided[key] = right_sided;
      }
    }
  }
  else
  {
    if(event_key != WM_Key_Null)
    {
      state->key_down_state[event_key/64] &= ~(1ull << (event_key%64));
    }
    if(keycode_in_range)
    {
      state->keycode_to_key[key] = WM_Key_Null;
      state->keycode_right_sided[key] = 0;
    }
  }

  //- rjf: push text event on press (skip shortcuts & non-printable)
  if(pressed)
  {
    B32 shortcut_mods = ((state->modifier_state & (WM_Modifier_Ctrl|WM_Modifier_Alt)) != 0);
    U32 character = lnx_wm_keyboard_utf32_from_keysym(state, keysym, keycode);
    if(!shortcut_mods && character >= 32 && character != 127)
    {
      WM_Event *e = lnx_wm_event_push(WM_EventKind_Text);
      if(e != 0)
      {
        e->window = handle;
        e->timestamp_us = timestamp_us;
        e->modifiers = state->modifier_state;
        e->character = character;
      }
    }
  }

  //- rjf: push key event
  {
    WM_Event *e = lnx_wm_event_push(pressed ? WM_EventKind_Press : WM_EventKind_Release);
    if(e != 0)
    {
      e->window = handle;
      e->timestamp_us = timestamp_us;
      e->modifiers = state->modifier_state;
      e->key = event_key;
      e->right_sided = event_right_sided;
    }
  }

  //- rjf: key repeat bookkeeping
  if(pressed)
  {
    // rjf: modifier presses (e.g. Shift while a digit is held) must not steal
    // the repeat from the printable key, otherwise releasing that key could
    // not cancel its repeat by physical keycode.
    if(wm_key != WM_Key_Null && !lnx_wm_key_is_modifier(wm_key) && state->repeat_interval_us != 0)
    {
      state->repeat_key = wm_key;
      state->repeat_right_sided = right_sided;
      state->repeat_keycode = key;
      state->repeat_keycode_valid = keycode_in_range;
      state->repeat_next_us = now_time_us() + state->repeat_delay_us;
      state->repeat_count = 0;
    }
    else if(wm_key == WM_Key_Null)
    {
      lnx_wm_repeat_reset();
    }
  }
  else
  {
    B32 is_repeat_keycode = (state->repeat_keycode_valid && key == state->repeat_keycode);
    B32 is_repeat_key = (!state->repeat_keycode_valid && state->repeat_key != WM_Key_Null && event_key == state->repeat_key);
    if(is_repeat_keycode || is_repeat_key)
    {
      lnx_wm_repeat_reset();
    }
  }
}

internal void
lnx_wm_keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t mods_depressed, uint32_t mods_latched, uint32_t mods_locked, uint32_t group)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  state->last_input_serial = serial;
  if(state->xkb_state != 0)
  {
    xkb_state_update_mask(state->xkb_state, mods_depressed, mods_latched, mods_locked, 0, 0, group);
    WM_Modifiers modifiers = 0;
    if(xkb_state_mod_name_is_active(state->xkb_state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0)
    {
      modifiers |= WM_Modifier_Ctrl;
    }
    if(xkb_state_mod_name_is_active(state->xkb_state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0)
    {
      modifiers |= WM_Modifier_Shift;
    }
    if(xkb_state_mod_name_is_active(state->xkb_state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0)
    {
      modifiers |= WM_Modifier_Alt;
    }
    state->modifier_state = modifiers;
  }
}

internal void
lnx_wm_keyboard_repeat_info(void *data, struct wl_keyboard *keyboard, int32_t rate, int32_t delay)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  state->repeat_interval_us = (rate > 0 ? (U64)(1000000 / rate) : 0);
  state->repeat_delay_us = (delay > 0 ? (U64)delay * 1000 : 0);
  if(state->repeat_interval_us == 0)
  {
    lnx_wm_repeat_reset();
  }
}

internal const struct wl_keyboard_listener lnx_wm_keyboard_listener =
{
  lnx_wm_keyboard_keymap,
  lnx_wm_keyboard_enter,
  lnx_wm_keyboard_leave,
  lnx_wm_keyboard_key,
  lnx_wm_keyboard_modifiers,
  lnx_wm_keyboard_repeat_info,
};

//////////////////////////////
//~ rjf: Data Device Listener

//- rjf: wl_data_offer listener (data = LNX_WM_DataOffer wrapper)

internal void
lnx_wm_data_offer_offer(void *data, struct wl_data_offer *offer, const char *mime_type)
{
  LNX_WM_DataOffer *o = (LNX_WM_DataOffer *)data;
  if(o == 0 || mime_type == 0)
  {
    return;
  }
  if(strcmp(mime_type, "text/plain;charset=utf-8") == 0)
  {
    o->mime_flags |= LNX_WM_DataOfferMime_TextPlainUtf8;
  }
  else if(strcmp(mime_type, "text/plain") == 0)
  {
    o->mime_flags |= LNX_WM_DataOfferMime_TextPlain;
  }
  else if(strcmp(mime_type, "UTF8_STRING") == 0)
  {
    o->mime_flags |= LNX_WM_DataOfferMime_Utf8String;
  }
  else if(strcmp(mime_type, "STRING") == 0)
  {
    o->mime_flags |= LNX_WM_DataOfferMime_String;
  }
}

internal void
lnx_wm_data_offer_source_actions(void *data, struct wl_data_offer *offer, uint32_t source_actions)
{
}

internal void
lnx_wm_data_offer_action(void *data, struct wl_data_offer *offer, uint32_t dnd_action)
{
}

internal const struct wl_data_offer_listener lnx_wm_data_offer_listener =
{
  lnx_wm_data_offer_offer,
  lnx_wm_data_offer_source_actions,
  lnx_wm_data_offer_action,
};

//- rjf: wl_data_device listener

internal void
lnx_wm_data_device_data_offer(void *data, struct wl_data_device *data_device, struct wl_data_offer *offer)
{
  LNX_WM_State *state = (LNX_WM_State *)data;

  // rjf: the protocol only has one offer in flight at a time. if a previous
  // one was never selected (e.g. a drag-and-drop offer we ignore), drop it.
  if(state->pending_data_offer != 0)
  {
    lnx_wm_data_offer_release(state, state->pending_data_offer, 0);
  }
  state->pending_data_offer = lnx_wm_data_offer_alloc(state, offer);
  wl_data_offer_add_listener(offer, &lnx_wm_data_offer_listener, state->pending_data_offer);
}

internal void
lnx_wm_data_device_enter(void *data, struct wl_data_device *data_device, uint32_t serial, struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *id)
{
  // rjf: drag-and-drop is not supported. the offer announced for it stays in
  // pending_data_offer and is released when the next offer replaces it (or on
  // teardown), so no stale protocol object is ever used for pastes.
}

internal void
lnx_wm_data_device_leave(void *data, struct wl_data_device *data_device)
{
}

internal void
lnx_wm_data_device_motion(void *data, struct wl_data_device *data_device, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
}

internal void
lnx_wm_data_device_drop(void *data, struct wl_data_device *data_device)
{
}

internal void
lnx_wm_data_device_selection(void *data, struct wl_data_device *data_device, struct wl_data_offer *id)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  LNX_WM_DataOffer *pending = state->pending_data_offer;
  state->pending_data_offer = 0;

  // rjf: some compositors re-send the current selection. keep the existing
  // offer in that case; destroying & re-wrapping it would use a dead proxy.
  if(id != 0 && state->data_offer != 0 && state->data_offer->offer == id)
  {
    if(pending != 0)
    {
      lnx_wm_data_offer_release(state, pending, 0);
    }
    return;
  }

  if(id != 0 && pending != 0 && pending->offer == id)
  {
    //- rjf: normal path: the offer announced by data_offer became the selection
    if(state->data_offer != 0)
    {
      lnx_wm_data_offer_release(state, state->data_offer, 0);
    }
    state->data_offer = pending;
  }
  else
  {
    //- rjf: selection was cleared, or arrived without a matching data_offer
    if(pending != 0)
    {
      lnx_wm_data_offer_release(state, pending, 0);
    }
    if(state->data_offer != 0)
    {
      lnx_wm_data_offer_release(state, state->data_offer, 0);
      state->data_offer = 0;
    }
    if(id != 0)
    {
      LNX_WM_DataOffer *o = lnx_wm_data_offer_alloc(state, id);
      wl_data_offer_add_listener(id, &lnx_wm_data_offer_listener, o);
      state->data_offer = o;
    }
  }
}

internal const struct wl_data_device_listener lnx_wm_data_device_listener =
{
  lnx_wm_data_device_data_offer,
  lnx_wm_data_device_enter,
  lnx_wm_data_device_leave,
  lnx_wm_data_device_motion,
  lnx_wm_data_device_drop,
  lnx_wm_data_device_selection,
};

//- rjf: wl_data_source listener (data = LNX_WM_State)

internal void
lnx_wm_data_source_target(void *data, struct wl_data_source *source, const char *mime_type)
{
}

internal void
lnx_wm_data_source_send(void *data, struct wl_data_source *source, const char *mime_type, int32_t fd)
{
  LNX_WM_State *state = (LNX_WM_State *)data;

  //- rjf: this runs inside the event pump, so the transfer must never block the
  // UI thread. make the fd non-blocking and wait for writability with a bounded
  // poll deadline instead of a potentially blocking write. if the fd cannot be
  // made non-blocking, give up rather than risk an unbounded write.
  int fd_flags = fcntl(fd, F_GETFL, 0);
  if(fd_flags < 0 || fcntl(fd, F_SETFL, fd_flags | O_NONBLOCK) < 0)
  {
    close(fd);
    return;
  }

  //- rjf: write the whole stored buffer for normal consumers, handling short
  // writes, EAGAIN, and EINTR, but never past a ~400 ms total deadline. SIGPIPE
  // is ignored process-wide in wm_init, so a closed read end shows up as EPIPE.
  String8 text = state->clipboard_text;
  U64 offset = 0;
  U64 deadline_us = now_time_us() + 400000;
  while(offset < text.size)
  {
    U64 now_us = now_time_us();
    if(now_us >= deadline_us)
    {
      break;
    }
    ssize_t write_size = write(fd, text.str + offset, text.size - offset);
    if(write_size > 0)
    {
      offset += (U64)write_size;
    }
    else if(write_size == 0)
    {
      break;
    }
    else if(errno == EINTR)
    {
      //- rjf: retry immediately; the top-of-loop deadline still applies
    }
    else if(errno == EAGAIN || errno == EWOULDBLOCK)
    {
      int timeout_ms = (int)(((deadline_us - now_us) + 999) / 1000);
      struct pollfd poll_fd = { .fd = fd, .events = POLLOUT };
      int poll_status = poll(&poll_fd, 1, timeout_ms);
      if(poll_status < 0)
      {
        if(errno != EINTR)
        {
          break;
        }
      }
      else if(poll_status == 0)
      {
        break;
      }
      else if(poll_fd.revents & (POLLERR|POLLHUP|POLLNVAL))
      {
        break;
      }
    }
    else
    {
      //- rjf: EPIPE and other write errors; the destination is gone
      break;
    }
  }
  close(fd);
}

internal void
lnx_wm_data_source_cancelled(void *data, struct wl_data_source *source)
{
  LNX_WM_State *state = (LNX_WM_State *)data;
  if(state->data_source == source)
  {
    state->data_source = 0;
    wl_data_source_destroy(source);
  }
}

internal void
lnx_wm_data_source_dnd_drop_performed(void *data, struct wl_data_source *source)
{
}

internal void
lnx_wm_data_source_dnd_finished(void *data, struct wl_data_source *source)
{
}

internal void
lnx_wm_data_source_action(void *data, struct wl_data_source *source, uint32_t dnd_action)
{
}

internal const struct wl_data_source_listener lnx_wm_data_source_listener =
{
  lnx_wm_data_source_target,
  lnx_wm_data_source_send,
  lnx_wm_data_source_cancelled,
  lnx_wm_data_source_dnd_drop_performed,
  lnx_wm_data_source_dnd_finished,
  lnx_wm_data_source_action,
};

//////////////////////////////
//~ rjf: Output Listener

internal void
lnx_wm_output_geometry(void *data, struct wl_output *output, int32_t x, int32_t y, int32_t physical_width, int32_t physical_height, int32_t subpixel, const char *make, const char *model, int32_t transform)
{
  LNX_WM_Output *o = (LNX_WM_Output *)data;
  if(o == 0)
  {
    return;
  }
  o->pos = v2s32(x, y);
  o->physical_size = v2s32(physical_width, physical_height);
  o->transform = transform;
}

internal void
lnx_wm_output_mode(void *data, struct wl_output *output, uint32_t flags, int32_t width, int32_t height, int32_t refresh)
{
  LNX_WM_Output *o = (LNX_WM_Output *)data;
  if(o == 0)
  {
    return;
  }

  //- rjf: only the current mode describes the output's usable pixels; ignore
  // the preferred/alternate list entries.
  if((flags & WL_OUTPUT_MODE_CURRENT) && width > 0 && height > 0)
  {
    o->mode_dim = v2s32(width, height);
    o->refresh_mhz = refresh;
  }

  //- rjf: seed the graphics system's refresh rate from the first current
  // output mode that reports one. done once, matching the previous behavior.
  if((flags & WL_OUTPUT_MODE_CURRENT) && !lnx_wm_state->default_refresh_rate_set && refresh > 0)
  {
    lnx_wm_state->gfx_info.default_refresh_rate = (F32)refresh / 1000.0f;
    lnx_wm_state->default_refresh_rate_set = 1;
  }
}

internal void
lnx_wm_output_done(void *data, struct wl_output *output)
{
  LNX_WM_Output *o = (LNX_WM_Output *)data;
  if(o != 0)
  {
    o->done = 1;
  }
}

internal void
lnx_wm_output_scale(void *data, struct wl_output *output, int32_t factor)
{
  LNX_WM_Output *o = (LNX_WM_Output *)data;
  if(o != 0 && factor > 0)
  {
    o->scale = factor;
  }
}

internal void
lnx_wm_output_name(void *data, struct wl_output *output, const char *name)
{
  LNX_WM_Output *o = (LNX_WM_Output *)data;
  if(o != 0 && name != 0)
  {
    strncpy(o->name, name, sizeof(o->name) - 1);
    o->name[sizeof(o->name) - 1] = 0;
  }
}

internal void
lnx_wm_output_description(void *data, struct wl_output *output, const char *description)
{
  LNX_WM_Output *o = (LNX_WM_Output *)data;
  if(o != 0 && description != 0)
  {
    strncpy(o->description, description, sizeof(o->description) - 1);
    o->description[sizeof(o->description) - 1] = 0;
  }
}

internal const struct wl_output_listener lnx_wm_output_listener =
{
  lnx_wm_output_geometry,
  lnx_wm_output_mode,
  lnx_wm_output_done,
  lnx_wm_output_scale,
  lnx_wm_output_name,
  lnx_wm_output_description,
};

//////////////////////////////
//~ rjf: xdg_wm_base Listener

internal void
lnx_wm_xdg_wm_base_ping(void *data, struct xdg_wm_base *xdg_wm_base, uint32_t serial)
{
  xdg_wm_base_pong(xdg_wm_base, serial);
}

internal const struct xdg_wm_base_listener lnx_wm_xdg_wm_base_listener =
{
  lnx_wm_xdg_wm_base_ping,
};

//////////////////////////////
//~ rjf: xdg_surface Listener

internal void
lnx_wm_xdg_surface_configure(void *data, struct xdg_surface *xdg_surface, uint32_t serial)
{
  LNX_WM_Window *w = (LNX_WM_Window *)data;
  xdg_surface_ack_configure(xdg_surface, serial);
  w->configured = 1;
  w->resize_pending = 1;
}

internal const struct xdg_surface_listener lnx_wm_xdg_surface_listener =
{
  lnx_wm_xdg_surface_configure,
};

//////////////////////////////
//~ rjf: xdg_toplevel Listener

internal void
lnx_wm_xdg_toplevel_configure(void *data, struct xdg_toplevel *xdg_toplevel, int32_t width, int32_t height, struct wl_array *states)
{
  LNX_WM_Window *w = (LNX_WM_Window *)data;
  if(width > 0 && height > 0)
  {
    w->dim = v2s32(width, height);
  }

  //- rjf: configure carries the complete set of active states, so start from
  // none and re-derive each flag on every event.
  w->is_activated = 0;
  w->is_fullscreen = 0;
  w->is_maximized = 0;
  if(states != 0)
  {
    uint32_t *state = (uint32_t *)states->data;
    U64 state_count = states->size / sizeof(*state);
    for(U64 state_idx = 0; state_idx < state_count; state_idx += 1)
    {
      switch(state[state_idx])
      {
        case XDG_TOPLEVEL_STATE_ACTIVATED:  {w->is_activated = 1;} break;
        case XDG_TOPLEVEL_STATE_FULLSCREEN: {w->is_fullscreen = 1;} break;
        case XDG_TOPLEVEL_STATE_MAXIMIZED:  {w->is_maximized = 1;} break;
      }
    }
  }
  w->configured = 1;
}

internal void
lnx_wm_xdg_toplevel_close(void *data, struct xdg_toplevel *xdg_toplevel)
{
  LNX_WM_Window *w = (LNX_WM_Window *)data;
  w->close_pending = 1;
}

internal void
lnx_wm_xdg_toplevel_configure_bounds(void *data, struct xdg_toplevel *xdg_toplevel, int32_t width, int32_t height)
{
}

internal void
lnx_wm_xdg_toplevel_wm_capabilities(void *data, struct xdg_toplevel *xdg_toplevel, struct wl_array *capabilities)
{
}

internal const struct xdg_toplevel_listener lnx_wm_xdg_toplevel_listener =
{
  lnx_wm_xdg_toplevel_configure,
  lnx_wm_xdg_toplevel_close,
  lnx_wm_xdg_toplevel_configure_bounds,
  lnx_wm_xdg_toplevel_wm_capabilities,
};

//////////////////////////////
//~ rjf: zxdg_toplevel_decoration_v1 Listener

internal void
lnx_wm_decoration_configure(void *data, struct zxdg_toplevel_decoration_v1 *decoration, uint32_t mode)
{
}

internal const struct zxdg_toplevel_decoration_v1_listener lnx_wm_decoration_listener =
{
  lnx_wm_decoration_configure,
};

//////////////////////////////
//~ rjf: @per_os_impl Main Initialization API (Implemented Per-OS)

internal void
wm_init(void)
{
  //- rjf: initialize basics
  Arena *arena = arena_alloc();
  lnx_wm_state = push_array(arena, LNX_WM_State, 1);
  lnx_wm_state->arena = arena;
  lnx_wm_state->clipboard_arena = arena_alloc();

  //- rjf: clipboard transfers write to fds the destination owns. if that peer
  // closes its read end mid-transfer, write() must report EPIPE instead of
  // raising SIGPIPE, whose default action would terminate the debugger and lose
  // the session. this only runs in the Wayland build; the X11 backend is
  // unaffected. regular socket sends elsewhere already use MSG_NOSIGNAL.
  signal(SIGPIPE, SIG_IGN);

  //- rjf: connect to compositor
  lnx_wm_state->display = wl_display_connect(0);
  if(lnx_wm_state->display == 0)
  {
    lnx_wm_fatal(str8_lit("Fatal Error"),
                 str8_lit("Failed to connect to a Wayland display. Make sure WAYLAND_DISPLAY is set and a Wayland compositor is running."));
  }

  //- rjf: fill out default gfx info
  lnx_wm_state->gfx_info.double_click_time = 0.5f;
  lnx_wm_state->gfx_info.caret_blink_time = 0.5f;
  lnx_wm_state->gfx_info.default_refresh_rate = 60.f;
  lnx_wm_state->default_refresh_rate_set = 0;

  //- rjf: default key repeat parameters (overridden by wl_keyboard.repeat_info)
  lnx_wm_state->repeat_key = WM_Key_Null;
  lnx_wm_state->repeat_interval_us = 33000;
  lnx_wm_state->repeat_delay_us = 500000;

  //- rjf: initialize locale, then xkb state (replaced by the compositor
  // keymap when the keyboard is available). Must happen before the registry
  // roundtrip, because acquiring the seat may deliver the keymap immediately.
  setlocale(LC_ALL, "");
  {
    lnx_wm_state->xkb_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if(lnx_wm_state->xkb_context != 0)
    {
      lnx_wm_state->xkb_keymap = xkb_keymap_new_from_names(lnx_wm_state->xkb_context, 0, XKB_KEYMAP_COMPILE_NO_FLAGS);
      if(lnx_wm_state->xkb_keymap != 0)
      {
        lnx_wm_state->xkb_state = xkb_state_new(lnx_wm_state->xkb_keymap);
      }
    }
  }
  lnx_wm_compose_state_rebuild();

  //- rjf: roundtrip registry, binding globals
  {
    lnx_wm_state->registry = wl_display_get_registry(lnx_wm_state->display);
    wl_registry_add_listener(lnx_wm_state->registry, &lnx_wm_registry_listener, lnx_wm_state);
    if(wl_display_roundtrip(lnx_wm_state->display) < 0)
    {
      lnx_wm_fatal(str8_lit("Fatal Error"),
                   str8_lit("Failed to communicate with the Wayland compositor during registry setup."));
    }
  }

  //- rjf: xdg-shell is required
  if(lnx_wm_state->xdg_wm_base == 0)
  {
    lnx_wm_fatal(str8_lit("Fatal Error"),
                 str8_lit("The Wayland compositor does not support xdg-shell (xdg_wm_base), which is required."));
  }

  //- rjf: create the data device for clipboard access. it is created once and
  // shared by all windows. systems without a data device manager (or seat)
  // simply have no clipboard support; wm_set/wm_get handle that safely.
  if(lnx_wm_state->data_device_manager != 0 && lnx_wm_state->seat != 0)
  {
    lnx_wm_state->data_device = wl_data_device_manager_get_data_device(lnx_wm_state->data_device_manager, lnx_wm_state->seat);
    if(lnx_wm_state->data_device != 0)
    {
      wl_data_device_add_listener(lnx_wm_state->data_device, &lnx_wm_data_device_listener, lnx_wm_state);
    }
  }

  //- rjf: initialize cursor theme
  if(lnx_wm_state->shm != 0)
  {
    lnx_wm_state->cursor_theme = wl_cursor_theme_load(0, 24, lnx_wm_state->shm);
  }
  lnx_wm_state->last_set_cursor = WM_Cursor_COUNT;

  //- rjf: create wakeup event for polling
  lnx_wm_state->wakeup_fd = eventfd(0, EFD_CLOEXEC);
}

//////////////////////////////
//~ rjf: @per_os_impl Graphics System Info (Implemented Per-OS)

internal WM_SystemInfo *
wm_get_system_info(void)
{
  return &lnx_wm_state->gfx_info;
}

//////////////////////////////
//~ rjf: @per_os_impl Clipboards (Implemented Per-OS)

internal void
wm_set_clipboard_text(String8 string)
{
  LNX_WM_State *state = lnx_wm_state;
  if(state == 0)
  {
    return;
  }

  //- rjf: keep our own copy; the caller's arena is usually scratch and will be
  // gone before a paste request arrives
  arena_clear(state->clipboard_arena);
  state->clipboard_text = str8_copy(state->clipboard_arena, string);

  //- rjf: discard the old source before claiming the selection again
  if(state->data_source != 0)
  {
    wl_data_source_destroy(state->data_source);
    state->data_source = 0;
  }

  //- rjf: without a device/manager or a triggering input serial there is no
  // safe way to claim the selection. the text is stored, but we do not pretend
  // to own the clipboard; reads fall through to the compositor's selection.
  if(state->data_device == 0 || state->data_device_manager == 0 || state->last_input_serial == 0)
  {
    return;
  }

  //- rjf: create the source & advertise every text format we can serve
  struct wl_data_source *source = wl_data_device_manager_create_data_source(state->data_device_manager);
  if(source == 0)
  {
    return;
  }
  wl_data_source_add_listener(source, &lnx_wm_data_source_listener, state);
  wl_data_source_offer(source, "text/plain;charset=utf-8");
  wl_data_source_offer(source, "text/plain");
  wl_data_source_offer(source, "UTF8_STRING");
  wl_data_source_offer(source, "STRING");
  if(wl_data_source_get_version(source) >= WL_DATA_SOURCE_SET_ACTIONS_SINCE_VERSION)
  {
    wl_data_source_set_actions(source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
  }
  state->data_source = source;
  wl_data_device_set_selection(state->data_device, source, state->last_input_serial);
}

internal String8
wm_get_clipboard_text(Arena *arena)
{
  LNX_WM_State *state = lnx_wm_state;
  String8 result = str8_zero();
  if(state == 0)
  {
    return result;
  }
  if(state->data_source != 0)
  {
    //- rjf: we own the selection; no roundtrip needed
    result = str8_copy(arena, state->clipboard_text);
  }
  else if(state->data_offer != 0)
  {
    result = lnx_wm_clipboard_read_offer(arena, state->data_offer);
  }
  return result;
}

//////////////////////////////
//~ rjf: @per_os_impl Windows (Implemented Per-OS)

internal WM_Window
wm_window_open(Rng2F32 rect, WM_WindowFlags flags, String8 title)
{
  Vec2F32 resolution = dim_2f32(rect);

  //- rjf: allocate window
  LNX_WM_Window *w = lnx_wm_state->free_window;
  if(w != 0)
  {
    SLLStackPop(lnx_wm_state->free_window);
  }
  else
  {
    w = push_array_no_zero(lnx_wm_state->arena, LNX_WM_Window, 1);
  }
  MemoryZeroStruct(w);
  DLLPushBack(lnx_wm_state->first_window, lnx_wm_state->last_window, w);

  //- rjf: store initial geometry & flags
  w->dim = v2s32((S32)resolution.x, (S32)resolution.y);
  w->dim.x = Max(w->dim.x, 1);
  w->dim.y = Max(w->dim.y, 1);
  w->requested_pos = v2f32(rect.x0, rect.y0);
  w->custom_border = ((flags & WM_WindowFlag_CustomBorder) != 0);

  //- rjf: create surface objects
  w->surface = wl_compositor_create_surface(lnx_wm_state->compositor);
  if(w->surface == 0)
  {
    lnx_wm_fatal(str8_lit("Fatal Error"), str8_lit("Failed to create a Wayland surface."));
  }
  w->xdg_surface = xdg_wm_base_get_xdg_surface(lnx_wm_state->xdg_wm_base, w->surface);
  xdg_surface_add_listener(w->xdg_surface, &lnx_wm_xdg_surface_listener, w);
  w->xdg_toplevel = xdg_surface_get_toplevel(w->xdg_surface);
  xdg_toplevel_add_listener(w->xdg_toplevel, &lnx_wm_xdg_toplevel_listener, w);

  //- rjf: title & app id
  {
    Temp scratch = scratch_begin(0, 0);
    String8 title_copy = push_str8_copy(scratch.arena, title);
    xdg_toplevel_set_title(w->xdg_toplevel, (char *)title_copy.str);
    xdg_toplevel_set_app_id(w->xdg_toplevel, "raddbg");

    //- rjf: decoration mode
    if(lnx_wm_state->decoration_manager != 0)
    {
      w->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(lnx_wm_state->decoration_manager, w->xdg_toplevel);
      if(w->decoration != 0)
      {
        zxdg_toplevel_decoration_v1_add_listener(w->decoration, &lnx_wm_decoration_listener, w);
        uint32_t mode = (w->custom_border
                         ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE
                         : ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
        zxdg_toplevel_decoration_v1_set_mode(w->decoration, mode);
      }
    }

    //- rjf: request initial size, wait for the first configure, then release
    // the size constraint so the compositor can resize the window normally.
    xdg_toplevel_set_min_size(w->xdg_toplevel, w->dim.x, w->dim.y);
    xdg_toplevel_set_max_size(w->xdg_toplevel, w->dim.x, w->dim.y);
    wl_surface_commit(w->surface);
    wl_display_roundtrip(lnx_wm_state->display);
    xdg_toplevel_set_min_size(w->xdg_toplevel, 0, 0);
    xdg_toplevel_set_max_size(w->xdg_toplevel, 0, 0);
    wl_surface_commit(w->surface);
    scratch_end(scratch);
  }

  WM_Window handle = {(U64)w};
  return handle;
}

internal void
wm_window_close(WM_Window handle)
{
  if(wm_window_match(handle, wm_window_zero())) {return;}
  LNX_WM_Window *w = lnx_wm_window_from_handle(handle);

  //- rjf: tear down keyboard state if this window owned focus, before the
  // structure is freed/recycled. otherwise repeat can address a stale handle,
  // and incoming enter/leave can observe a recycled window.
  if(lnx_wm_state->keyboard_focus == w)
  {
    lnx_wm_state->keyboard_focus = 0;
    lnx_wm_keyboard_state_clear();
  }

  //- rjf: likewise clear pointer focus before the structure is recycled, so
  // later motion cannot be delivered to a newly-allocated window at this
  // address, and no stale enter serial survives for wm_set_cursor.
  if(lnx_wm_state->pointer_focus == w)
  {
    lnx_wm_pointer_state_clear();
  }

  if(w->decoration != 0)
  {
    zxdg_toplevel_decoration_v1_destroy(w->decoration);
  }
  if(w->xdg_toplevel != 0)
  {
    xdg_toplevel_destroy(w->xdg_toplevel);
  }
  if(w->xdg_surface != 0)
  {
    xdg_surface_destroy(w->xdg_surface);
  }
  if(w->surface != 0)
  {
    wl_surface_destroy(w->surface);
  }
  for(LNX_WM_WindowClientArea *n = w->first_client_area, *next = 0; n != 0; n = next)
  {
    next = n->next;
    SLLStackPush(lnx_wm_state->free_client_area, n);
  }
  DLLRemove(lnx_wm_state->first_window, lnx_wm_state->last_window, w);
  MemoryZeroStruct(w);
  SLLStackPush(lnx_wm_state->free_window, w);
}

internal void
wm_window_set_title(WM_Window handle, String8 title)
{
  if(wm_window_match(handle, wm_window_zero())) {return;}
  LNX_WM_Window *w = lnx_wm_window_from_handle(handle);
  if(w->xdg_toplevel != 0)
  {
    Temp scratch = scratch_begin(0, 0);
    String8 title_copy = push_str8_copy(scratch.arena, title);
    xdg_toplevel_set_title(w->xdg_toplevel, (char *)title_copy.str);
    scratch_end(scratch);
  }
}

internal void
wm_window_first_paint(WM_Window handle)
{
  // rjf: the first swap attaches and commits the first buffer, mapping the
  // surface; no separate action is needed here.
}

internal void
wm_window_focus(WM_Window window)
{
  // rjf: wayland clients cannot force keyboard focus. the compositor assigns it
  // through wl_keyboard.enter; the app observes it via wm_window_is_focused and
  // WM_EventKind_WindowLoseFocus.
}

internal B32
wm_window_is_focused(WM_Window window)
{
  LNX_WM_Window *w = lnx_wm_window_from_handle(window);
  return (w != 0 && lnx_wm_state->keyboard_focus == w);
}

internal B32
wm_window_is_fullscreen(WM_Window window)
{
  LNX_WM_Window *w = lnx_wm_window_from_handle(window);
  return (w != 0 && w->is_fullscreen);
}

internal void
wm_window_set_fullscreen(WM_Window window, B32 fullscreen)
{
  LNX_WM_Window *w = lnx_wm_window_from_handle(window);
  if(w == 0 || w->xdg_toplevel == 0)
  {
    return;
  }
  if(fullscreen)
  {
    // rjf: null output asks the compositor to choose the current monitor.
    xdg_toplevel_set_fullscreen(w->xdg_toplevel, 0);
  }
  else
  {
    xdg_toplevel_unset_fullscreen(w->xdg_toplevel);
  }
}

internal B32
wm_window_is_maximized(WM_Window window)
{
  LNX_WM_Window *w = lnx_wm_window_from_handle(window);
  return (w != 0 && w->is_maximized);
}

internal void
wm_window_set_maximized(WM_Window window, B32 maximized)
{
  LNX_WM_Window *w = lnx_wm_window_from_handle(window);
  if(w == 0 || w->xdg_toplevel == 0)
  {
    return;
  }
  if(maximized)
  {
    xdg_toplevel_set_maximized(w->xdg_toplevel);
  }
  else
  {
    xdg_toplevel_unset_maximized(w->xdg_toplevel);
  }
}

internal B32
wm_window_is_minimized(WM_Window window)
{
  // rjf: xdg-toplevel has no minimized state; the compositor owns iconification
  // and does not report it back.
  return 0;
}

internal void
wm_window_set_minimized(WM_Window window, B32 minimized)
{
  // rjf: only the minimize direction exists in the protocol; there is no
  // client-side "unminimize" request.
  LNX_WM_Window *w = lnx_wm_window_from_handle(window);
  if(minimized && w != 0 && w->xdg_toplevel != 0)
  {
    xdg_toplevel_set_minimized(w->xdg_toplevel);
  }
}

internal void
wm_window_bring_to_front(WM_Window window)
{
  // rjf: wayland clients cannot raise themselves; stacking is compositor-owned.
}

internal void
wm_window_set_monitor(WM_Window window, WM_Monitor monitor)
{
  // rjf: wayland clients cannot place windows on a particular output; the
  // compositor decides placement.
}

internal void
wm_window_clear_custom_border_data(WM_Window handle)
{
  if(wm_window_match(handle, wm_window_zero())) {return;}
  LNX_WM_Window *w = lnx_wm_window_from_handle(handle);
  for(LNX_WM_WindowClientArea *n = w->first_client_area, *next = 0; n != 0; n = next)
  {
    next = n->next;
    SLLStackPush(lnx_wm_state->free_client_area, n);
  }
  w->first_client_area = w->last_client_area = 0;
}

internal void
wm_window_push_custom_title_bar(WM_Window handle, F32 thickness)
{
  if(wm_window_match(handle, wm_window_zero())) {return;}
  LNX_WM_Window *w = lnx_wm_window_from_handle(handle);
  w->custom_title_bar_thickness = thickness;
}

internal void
wm_window_push_custom_edges(WM_Window handle, F32 thickness)
{
  if(wm_window_match(handle, wm_window_zero())) {return;}
  LNX_WM_Window *w = lnx_wm_window_from_handle(handle);
  w->custom_edge_thickness = thickness;
}

internal void
wm_window_push_custom_title_bar_client_area(WM_Window handle, Rng2F32 rect)
{
  if(wm_window_match(handle, wm_window_zero())) {return;}
  LNX_WM_Window *w = lnx_wm_window_from_handle(handle);
  LNX_WM_WindowClientArea *n = lnx_wm_state->free_client_area;
  if(n != 0)
  {
    SLLStackPop(lnx_wm_state->free_client_area);
  }
  else
  {
    n = push_array(lnx_wm_state->arena, LNX_WM_WindowClientArea, 1);
  }
  n->rect = rect;
  SLLQueuePush(w->first_client_area, w->last_client_area, n);
}

internal Rng2F32
wm_rect_from_window(WM_Window handle)
{
  LNX_WM_Window *w = lnx_wm_window_from_handle(handle);
  Rng2F32 result = {0};
  if(w != 0)
  {
    result = r2f32p(w->requested_pos.x, w->requested_pos.y,
                    w->requested_pos.x + (F32)w->dim.x,
                    w->requested_pos.y + (F32)w->dim.y);
  }
  return result;
}

internal Rng2F32
wm_client_rect_from_window(WM_Window handle)
{
  LNX_WM_Window *w = lnx_wm_window_from_handle(handle);
  Rng2F32 result = {0};
  if(w != 0)
  {
    result = r2f32p(0, 0, (F32)w->dim.x, (F32)w->dim.y);
  }
  return result;
}

internal F32
wm_dpi_from_window(WM_Window window)
{
  // rjf: wayland does not expose the window's output, so use the first output
  // (same rule as wm_monitor_from_window) and fall back to 96 when unknown.
  WM_Monitor monitor = wm_monitor_from_window(window);
  if(monitor.u64[0] != 0)
  {
    return wm_dpi_from_monitor(monitor);
  }
  return 96.f;
}

//////////////////////////////
//~ rjf: @per_os_impl External Windows (Implemented Per-OS)

internal WM_ExtWindow
wm_focused_external_window(void)
{
  // rjf: wayland has no global query for the compositor-focused window, so
  // there is no external window to report.
  WM_ExtWindow result = {0};
  return result;
}

internal void
wm_focus_external_window(WM_ExtWindow ext_window)
{
  // rjf: wayland clients cannot focus another client's window. no-op.
}

//////////////////////////////
//~ rjf: @per_os_impl Monitors (Implemented Per-OS)

internal WM_MonitorArray
wm_push_monitors_array(Arena *arena)
{
  WM_MonitorArray result = {0};
  U64 count = 0;
  for(LNX_WM_Output *o = lnx_wm_state->first_output; o != 0; o = o->next)
  {
    count += 1;
  }
  if(count > 0)
  {
    result.v = push_array(arena, WM_Monitor, count);
    result.count = count;
    U64 idx = 0;
    for(LNX_WM_Output *o = lnx_wm_state->first_output; o != 0; o = o->next)
    {
      result.v[idx].u64[0] = (U64)o;
      idx += 1;
    }
  }
  return result;
}

internal WM_Monitor
wm_primary_monitor(void)
{
  WM_Monitor result = {0};
  if(lnx_wm_state->first_output != 0)
  {
    result.u64[0] = (U64)lnx_wm_state->first_output;
  }
  return result;
}

internal WM_Monitor
wm_monitor_from_window(WM_Window window)
{
  // rjf: the protocol has no window->output query, and xdg-toplevel placement
  // is compositor-owned, so report the first output as the closest analogue.
  WM_Monitor result = {0};
  if(lnx_wm_state->first_output != 0)
  {
    result.u64[0] = (U64)lnx_wm_state->first_output;
  }
  return result;
}

internal String8
wm_name_from_monitor(Arena *arena, WM_Monitor monitor)
{
  LNX_WM_Output *o = (LNX_WM_Output *)monitor.u64[0];
  if(o == 0 || o->name[0] == 0)
  {
    return str8_zero();
  }
  return str8_copy(arena, str8_cstring(o->name));
}

internal Vec2F32
wm_dim_from_monitor(WM_Monitor monitor)
{
  LNX_WM_Output *o = (LNX_WM_Output *)monitor.u64[0];
  if(o == 0)
  {
    return v2f32(0, 0);
  }
  // rjf: 90/270-degree transforms (and their flipped variants) present the
  // panel's pixels as a swapped width/height pair to the compositor.
  S32 width = o->mode_dim.x;
  S32 height = o->mode_dim.y;
  if(o->transform == WL_OUTPUT_TRANSFORM_90 || o->transform == WL_OUTPUT_TRANSFORM_270 ||
     o->transform == WL_OUTPUT_TRANSFORM_FLIPPED_90 || o->transform == WL_OUTPUT_TRANSFORM_FLIPPED_270)
  {
    S32 swap = width;
    width = height;
    height = swap;
  }
  return v2f32((F32)width, (F32)height);
}

internal F32
wm_dpi_from_monitor(WM_Monitor monitor)
{
  LNX_WM_Output *o = (LNX_WM_Output *)monitor.u64[0];
  if(o != 0 && o->scale > 0)
  {
    return 96.f * (F32)o->scale;
  }
  return 96.f;
}

//////////////////////////////
//~ rjf: @per_os_impl Events (Implemented Per-OS)

internal void
wm_send_wakeup_event(void)
{
  U64 dummy = 1;
  ssize_t size = LNX_RETRY_ON_EINTR(write(lnx_wm_state->wakeup_fd, &dummy, sizeof(dummy)));
}

internal WM_EventList
wm_get_events(Arena *arena, B32 wait)
{
  WM_EventList evts = {0};
  lnx_wm_state->event_arena = arena;
  lnx_wm_state->event_list = &evts;

  //- rjf: dispatch anything already queued
  wl_display_dispatch_pending(lnx_wm_state->display);

  //- rjf: check whether callbacks already left work to deliver this frame
  B32 have_pending_window_event = 0;
  for(LNX_WM_Window *w = lnx_wm_state->first_window; w != 0; w = w->next)
  {
    if(w->resize_pending || w->close_pending)
    {
      have_pending_window_event = 1;
      break;
    }
  }

  //- rjf: poll the display & wakeup fds, then read + dispatch readable events
  if(wl_display_prepare_read(lnx_wm_state->display) == 0)
  {
    wl_display_flush(lnx_wm_state->display);
    struct pollfd poll_fds[2] =
    {
      { .fd = wl_display_get_fd(lnx_wm_state->display), .events = POLLIN },
      { .fd = lnx_wm_state->wakeup_fd,                  .events = POLLIN },
    };
    int timeout = (wait && evts.count == 0 && !have_pending_window_event ? -1 : 0);

    //- rjf: clamp poll timeout to the next client-side key repeat deadline
    if(lnx_wm_state->repeat_key != WM_Key_Null && lnx_wm_state->repeat_next_us != 0)
    {
      U64 now_us = now_time_us();
      U64 remaining_us = (lnx_wm_state->repeat_next_us > now_us ? lnx_wm_state->repeat_next_us - now_us : 0);
      int repeat_timeout = (int)((remaining_us + 999) / 1000);
      if(timeout < 0 || repeat_timeout < timeout)
      {
        timeout = repeat_timeout;
      }
    }

    int poll_status = poll(poll_fds, ArrayCount(poll_fds), timeout);
    if(poll_status > 0 && (poll_fds[0].revents & POLLIN))
    {
      wl_display_read_events(lnx_wm_state->display);
    }
    else
    {
      wl_display_cancel_read(lnx_wm_state->display);
    }
    if(poll_status > 0 && (poll_fds[1].revents & POLLIN))
    {
      U64 dummy = 0;
      LNX_RETRY_ON_EINTR(read(lnx_wm_state->wakeup_fd, &dummy, sizeof(dummy)));
    }
  }
  wl_display_dispatch_pending(lnx_wm_state->display);

  //- rjf: emit client-side key repeat presses + text (only while the key is still down)
  if(lnx_wm_state->repeat_key != WM_Key_Null && lnx_wm_state->repeat_next_us != 0)
  {
    WM_Key repeat_key = lnx_wm_state->repeat_key;
    B32 still_down = ((lnx_wm_state->key_down_state[repeat_key/64] & (1ull << (repeat_key%64))) != 0);
    if(!still_down || lnx_wm_state->keyboard_focus == 0)
    {
      lnx_wm_repeat_reset();
    }
    else if(now_time_us() >= lnx_wm_state->repeat_next_us)
    {
      U64 now_us = now_time_us();
      U32 repeat_count = ++lnx_wm_state->repeat_count;

      //- rjf: text for each repeat, mirroring the initial press filter. no xkb
      // compose feed here; repeated keys produce their current raw UTF-32.
      U32 character = 0;
      if(lnx_wm_state->xkb_state != 0 && lnx_wm_state->repeat_keycode_valid)
      {
        character = xkb_state_key_get_utf32(lnx_wm_state->xkb_state, lnx_wm_state->repeat_keycode + 8);
      }
      B32 shortcut_mods = ((lnx_wm_state->modifier_state & (WM_Modifier_Ctrl|WM_Modifier_Alt)) != 0);
      if(!shortcut_mods && character >= 32 && character != 127)
      {
        WM_Event *te = lnx_wm_event_push(WM_EventKind_Text);
        if(te != 0)
        {
          te->window.u64[0] = (U64)lnx_wm_state->keyboard_focus;
          te->timestamp_us = now_us;
          te->modifiers = lnx_wm_state->modifier_state;
          te->character = character;
        }
      }

      WM_Event *e = lnx_wm_event_push(WM_EventKind_Press);
      if(e != 0)
      {
        e->window.u64[0] = (U64)lnx_wm_state->keyboard_focus;
        e->timestamp_us = now_us;
        e->key = repeat_key;
        e->right_sided = lnx_wm_state->repeat_right_sided;
        e->modifiers = lnx_wm_state->modifier_state;
        e->is_repeat = 1;
        e->repeat_count = repeat_count;
      }
      lnx_wm_state->repeat_next_us = now_us + lnx_wm_state->repeat_interval_us;
    }
  }

  //- rjf: surface pending window events
  for(LNX_WM_Window *w = lnx_wm_state->first_window; w != 0; w = w->next)
  {
    WM_Window handle = {(U64)w};
    if(w->resize_pending)
    {
      w->resize_pending = 0;
      WM_Event *e = lnx_wm_event_push(WM_EventKind_WindowResize);
      if(e != 0) { e->window = handle; }
    }
    if(w->close_pending)
    {
      w->close_pending = 0;
      WM_Event *e = lnx_wm_event_push(WM_EventKind_WindowClose);
      if(e != 0) { e->window = handle; }
    }
  }

  lnx_wm_state->event_arena = 0;
  lnx_wm_state->event_list = 0;
  return evts;
}

internal WM_Modifiers
wm_get_modifiers(void)
{
  return lnx_wm_state->modifier_state;
}

internal B32
wm_key_is_down(WM_Key key)
{
  B32 result = 0;
  if(key != WM_Key_Null && key < WM_Key_COUNT)
  {
    result = ((lnx_wm_state->key_down_state[key/64] & (1ull << (key%64))) != 0);
  }
  return result;
}

internal Vec2F32
wm_mouse_from_window(WM_Window window)
{
  LNX_WM_Window *w = lnx_wm_window_from_handle(window);
  if(w != 0 && lnx_wm_state->pointer_focus == w)
  {
    return lnx_wm_state->pointer_pos;
  }
  return v2f32(0, 0);
}

//////////////////////////////
//~ rjf: @per_os_impl Cursors (Implemented Per-OS)

internal void
wm_set_cursor(WM_Cursor cursor)
{
  if(lnx_wm_pointer_over_resize_edge())
  {
    return;
  }
  lnx_wm_cursor_apply(cursor, 0);
}

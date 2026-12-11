// Copyright (c) Epic Games Tools
// Licensed under the MIT license (https://opensource.org/license/mit/)

//////////////////////////////
//~ rjf: Keysym Mapping Tests

Test(lnx_wm_key_from_keysym)
{
  {
    B32 right_sided = 0;
    T_Ok(lnx_wm_key_from_keysym(XK_a, &right_sided) == WM_Key_A);
    T_Ok(right_sided == 0);
  }
  {
    B32 right_sided = 0;
    T_Ok(lnx_wm_key_from_keysym(XK_Shift_R, &right_sided) == WM_Key_Shift);
    T_Ok(right_sided == 1);
  }
  {
    T_Ok(lnx_wm_key_from_keysym(XK_F5, 0) == WM_Key_F5);
  }
  {
    T_Ok(lnx_wm_key_from_keysym(XK_KP_5, 0) == WM_Key_Num5);
  }
  {
    T_Ok(lnx_wm_key_from_keysym((KeySym)0x12345678, 0) == WM_Key_Null);
  }
}

//////////////////////////////
//~ rjf: Hit Testing Tests

Test(lnx_wm_hit_test_border)
{
  Rng2F32 window_rect = r2f32p(0.f, 0.f, 100.f, 100.f);
  F32 edge_thickness = 5.f;
  F32 title_bar_thickness = 20.f;

  // rjf: corners
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(2.f, 2.f)) == LNX_WM_HitKind_ResizeTopLeft);
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(98.f, 2.f)) == LNX_WM_HitKind_ResizeTopRight);
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(2.f, 98.f)) == LNX_WM_HitKind_ResizeBottomLeft);
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(98.f, 98.f)) == LNX_WM_HitKind_ResizeBottomRight);

  // rjf: edges
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(2.f, 50.f)) == LNX_WM_HitKind_ResizeLeft);
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(98.f, 50.f)) == LNX_WM_HitKind_ResizeRight);
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(50.f, 2.f)) == LNX_WM_HitKind_ResizeTop);
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(50.f, 98.f)) == LNX_WM_HitKind_ResizeBottom);

  // rjf: title bar & client area
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(50.f, 10.f)) == LNX_WM_HitKind_Move);
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(50.f, 50.f)) == LNX_WM_HitKind_None);

  // rjf: outside window -> no hit
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(-1.f, -1.f)) == LNX_WM_HitKind_None);
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, v2f32(101.f, 101.f)) == LNX_WM_HitKind_None);
}

Test(lnx_wm_hit_test_client_area_in_title_bar)
{
  Rng2F32 window_rect = r2f32p(0.f, 0.f, 100.f, 100.f);
  F32 edge_thickness = 5.f;
  F32 title_bar_thickness = 20.f;
  Vec2F32 pos_in_title_bar = v2f32(50.f, 10.f);

  LNX_WM_WindowClientArea client_area = {0};
  client_area.rect = r2f32p(40.f, 5.f, 60.f, 25.f);

  // rjf: with no client area -> title bar drag
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, 0, pos_in_title_bar) == LNX_WM_HitKind_Move);

  // rjf: client area inside title bar wins over the move hit
  T_Ok(lnx_wm_hit_test(window_rect, edge_thickness, title_bar_thickness, &client_area, pos_in_title_bar) == LNX_WM_HitKind_None);
}

Test(lnx_wm_moveresize_code_from_pos_out_of_window)
{
  LNX_WM_Window window = {0};
  window.custom_border = 1;
  window.resize_draw = 1;
  window.last_synced_rect = r2f32p(0.f, 0.f, 100.f, 100.f);
  window.custom_edge_thickness = 5.f;
  window.custom_title_bar_thickness = 20.f;

  // rjf: outside the window -> non-client, no move/resize code
  {
    B32 in_client_area = 1;
    int code = lnx_moveresize_code_from_pos(&window, v2f32(-1.f, -1.f), &in_client_area);
    T_Ok(in_client_area == 0);
    T_Ok(code == 0);
  }
  {
    B32 in_client_area = 1;
    int code = lnx_moveresize_code_from_pos(&window, v2f32(101.f, 101.f), &in_client_area);
    T_Ok(in_client_area == 0);
    T_Ok(code == 0);
  }

  // rjf: in-window client area -> client, no move/resize code
  {
    B32 in_client_area = 0;
    int code = lnx_moveresize_code_from_pos(&window, v2f32(50.f, 50.f), &in_client_area);
    T_Ok(in_client_area == 1);
    T_Ok(code == 0);
  }

  // rjf: title bar -> non-client move
  {
    B32 in_client_area = 1;
    int code = lnx_moveresize_code_from_pos(&window, v2f32(50.f, 10.f), &in_client_area);
    T_Ok(in_client_area == 0);
    T_Ok(code == _NET_WM_MOVERESIZE_MOVE);
  }
}

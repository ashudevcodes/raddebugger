// Copyright (c) Epic Games Tools
// Licensed under the MIT license (https://opensource.org/license/mit/)

#ifndef LINUX_WINDOW_MANAGER_COMMON_H
#define LINUX_WINDOW_MANAGER_COMMON_H

//////////////////////////////
//~ rjf: Window Client Area

typedef struct LNX_WM_WindowClientArea LNX_WM_WindowClientArea;
struct LNX_WM_WindowClientArea
{
  LNX_WM_WindowClientArea *next;
  Rng2F32 rect;
};

//////////////////////////////
//~ rjf: Hit Testing

typedef enum LNX_WM_HitKind
{
  LNX_WM_HitKind_None,
  LNX_WM_HitKind_Move,
  LNX_WM_HitKind_ResizeLeft,
  LNX_WM_HitKind_ResizeRight,
  LNX_WM_HitKind_ResizeTop,
  LNX_WM_HitKind_ResizeBottom,
  LNX_WM_HitKind_ResizeTopLeft,
  LNX_WM_HitKind_ResizeTopRight,
  LNX_WM_HitKind_ResizeBottomLeft,
  LNX_WM_HitKind_ResizeBottomRight,
} LNX_WM_HitKind;

internal LNX_WM_HitKind
lnx_wm_hit_test(Rng2F32 window_rect,
                F32 edge_thickness,
                F32 title_bar_thickness,
                LNX_WM_WindowClientArea *first_client_area,
                Vec2F32 pos)
{
  LNX_WM_HitKind result = LNX_WM_HitKind_None;
  B32 in_non_client_area = 0;
  Rng2F32 inside_edges = pad_2f32(window_rect, -edge_thickness);
  Rng2F32 inside_edges_and_title_bar = inside_edges;
  inside_edges_and_title_bar.y0 += title_bar_thickness;
  if(!contains_2f32(inside_edges_and_title_bar, pos))
  {
    in_non_client_area = 1;
    for EachNode(n, LNX_WM_WindowClientArea, first_client_area)
    {
      if(contains_2f32(n->rect, pos))
      {
        in_non_client_area = 0;
        break;
      }
    }
  }
  if(in_non_client_area)
  {
    Rng2F32 title_bar_rect = r2f32p(window_rect.x0 + edge_thickness,
                                    window_rect.y0 + edge_thickness,
                                    window_rect.x1 - edge_thickness,
                                    window_rect.y0 + edge_thickness + title_bar_thickness);
    if(contains_2f32(title_bar_rect, pos))
    {
      result = LNX_WM_HitKind_Move;
    }
    else if(contains_2f32(window_rect, pos) && !contains_2f32(inside_edges, pos))
    {
      if(pos.x <= inside_edges.x0 && pos.y <= inside_edges.y0)
      {
        result = LNX_WM_HitKind_ResizeTopLeft;
      }
      else if(pos.x <= inside_edges.x0 && pos.y >= inside_edges.y1)
      {
        result = LNX_WM_HitKind_ResizeBottomLeft;
      }
      else if(pos.x >= inside_edges.x1 && pos.y <= inside_edges.y0)
      {
        result = LNX_WM_HitKind_ResizeTopRight;
      }
      else if(pos.x >= inside_edges.x1 && pos.y >= inside_edges.y1)
      {
        result = LNX_WM_HitKind_ResizeBottomRight;
      }
      else if(pos.x <= inside_edges.x0)
      {
        result = LNX_WM_HitKind_ResizeLeft;
      }
      else if(pos.x >= inside_edges.x1)
      {
        result = LNX_WM_HitKind_ResizeRight;
      }
      else if(pos.y <= inside_edges.y0)
      {
        result = LNX_WM_HitKind_ResizeTop;
      }
      else if(pos.y >= inside_edges.y1)
      {
        result = LNX_WM_HitKind_ResizeBottom;
      }
    }
  }
  return result;
}

#endif // LINUX_WINDOW_MANAGER_COMMON_H

// Copyright (c) Epic Games Tools
// Licensed under the MIT license (https://opensource.org/license/mit/)

//////////////////////////////
//~ rjf: @per_os_impl OpenGL OS Hooks

internal void
r_ogl_lnx_wayland_fatal(String8 message)
{
  fprintf(stderr, "[X] Fatal Error\n%.*s\n\n", str8_varg(message));
  sh_message(1, str8_lit("Fatal Error"), message);
  abort_self(1);
}

internal VoidProc *
r_ogl_os_load_procedure(char *name)
{
  VoidProc *result = (VoidProc *)eglGetProcAddress(name);
  return result;
}

internal void
r_ogl_os_init(CmdLine *cmdln)
{
  //- rjf: set up state
  {
    Arena *arena = arena_alloc();
    r_ogl_lnx_state = push_array(arena, R_OGL_LNX_State, 1);
    r_ogl_lnx_state->arena = arena;
  }

  //- rjf: get EGL display for the Wayland connection
  {
    r_ogl_lnx_state->display = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, (void *)lnx_wm_state->display, 0);
    if(r_ogl_lnx_state->display == EGL_NO_DISPLAY)
    {
      r_ogl_lnx_state->display = eglGetDisplay((EGLNativeDisplayType)lnx_wm_state->display);
    }
    if(r_ogl_lnx_state->display == EGL_NO_DISPLAY)
    {
      r_ogl_lnx_wayland_fatal(str8_lit("Failed to get an EGL display for the Wayland connection."));
    }
  }

  //- rjf: initialize EGL
  EGLint egl_version_major = 0;
  EGLint egl_version_minor = 0;
  if(!eglInitialize(r_ogl_lnx_state->display, &egl_version_major, &egl_version_minor))
  {
    r_ogl_lnx_wayland_fatal(str8_lit("Couldn't initialize the EGL display."));
  }
  if(egl_version_major < 1 || (egl_version_major == 1 && egl_version_minor < 5))
  {
    Temp scratch = scratch_begin(0, 0);
    String8 message = push_str8f(scratch.arena, "Unsupported EGL version (%i.%i, need at least 1.5)", egl_version_major, egl_version_minor);
    r_ogl_lnx_wayland_fatal(message);
    scratch_end(scratch);
  }

  //- rjf: pick GL API
  if(!eglBindAPI(EGL_OPENGL_API))
  {
    r_ogl_lnx_wayland_fatal(str8_lit("Couldn't bind EGL to the OpenGL API."));
  }

  //- rjf: choose EGL config. Prefer a config which can also back a pbuffer
  // (used for GL calls before any window exists); some software drivers only
  // expose window-capable configs, so relax the filter in that case.
  {
    EGLint filters[][32] =
    {
      {
        EGL_SURFACE_TYPE,      EGL_WINDOW_BIT|EGL_PBUFFER_BIT,
        EGL_CONFORMANT,        EGL_OPENGL_BIT,
        EGL_RENDERABLE_TYPE,   EGL_OPENGL_BIT,
        EGL_COLOR_BUFFER_TYPE, EGL_RGB_BUFFER,
        EGL_RED_SIZE,          8,
        EGL_GREEN_SIZE,        8,
        EGL_BLUE_SIZE,         8,
        EGL_DEPTH_SIZE,        24,
        EGL_STENCIL_SIZE,      8,
        EGL_NONE,
      },
      {
        EGL_SURFACE_TYPE,      EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE,   EGL_OPENGL_BIT,
        EGL_COLOR_BUFFER_TYPE, EGL_RGB_BUFFER,
        EGL_RED_SIZE,          8,
        EGL_GREEN_SIZE,        8,
        EGL_BLUE_SIZE,         8,
        EGL_DEPTH_SIZE,        24,
        EGL_STENCIL_SIZE,      8,
        EGL_NONE,
      },
      {
        EGL_SURFACE_TYPE,      EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE,   EGL_OPENGL_BIT,
        EGL_RED_SIZE,          8,
        EGL_GREEN_SIZE,        8,
        EGL_BLUE_SIZE,         8,
        EGL_NONE,
      },
      {
        EGL_SURFACE_TYPE,      EGL_WINDOW_BIT,
        EGL_NONE,
      },
    };
    for EachElement(filter_idx, filters)
    {
      EGLConfig configs[256] = {0};
      EGLint configs_count = 0;
      if(eglChooseConfig(r_ogl_lnx_state->display, filters[filter_idx], configs, ArrayCount(configs), &configs_count) && configs_count > 0)
      {
        r_ogl_lnx_state->config = configs[0];
        r_ogl_lnx_state->can_pbuffer = (filter_idx == 0);
        break;
      }
    }
    if(r_ogl_lnx_state->config == 0)
    {
      r_ogl_lnx_wayland_fatal(str8_lit("Couldn't choose an EGL configuration."));
    }
  }

  //- rjf: construct context
  {
    B32 debug_mode = cmd_line_has_flag(cmdln, str8_lit("opengl_debug"));
#if BUILD_DEBUG
    debug_mode = 1;
#endif
    EGLint options[] =
    {
      EGL_CONTEXT_MAJOR_VERSION, 3,
      EGL_CONTEXT_MINOR_VERSION, 3,
      EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
      debug_mode ? EGL_CONTEXT_OPENGL_DEBUG : EGL_NONE, EGL_TRUE,
      EGL_NONE,
    };
    r_ogl_lnx_state->context = eglCreateContext(r_ogl_lnx_state->display, r_ogl_lnx_state->config, EGL_NO_CONTEXT, options);
    if(r_ogl_lnx_state->context == EGL_NO_CONTEXT)
    {
      r_ogl_lnx_wayland_fatal(str8_lit("Couldn't create an OpenGL context with EGL."));
    }
  }

  //- rjf: bind context to a 1x1 pbuffer so GL calls work before any window
  // exists. If the driver has no pbuffer-capable config, fall back to a
  // surfaceless context (EGL_KHR_surfaceless_context).
  {
    B32 bound = 0;
    if(r_ogl_lnx_state->can_pbuffer)
    {
      EGLint pbuffer_attribs[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
      r_ogl_lnx_state->init_surface = eglCreatePbufferSurface(r_ogl_lnx_state->display, r_ogl_lnx_state->config, pbuffer_attribs);
      if(r_ogl_lnx_state->init_surface != EGL_NO_SURFACE &&
         eglMakeCurrent(r_ogl_lnx_state->display, r_ogl_lnx_state->init_surface, r_ogl_lnx_state->init_surface, r_ogl_lnx_state->context))
      {
        bound = 1;
      }
    }
    if(!bound)
    {
      if(!eglMakeCurrent(r_ogl_lnx_state->display, EGL_NO_SURFACE, EGL_NO_SURFACE, r_ogl_lnx_state->context))
      {
        r_ogl_lnx_wayland_fatal(str8_lit("Couldn't make the EGL context current with no surface."));
      }
    }
  }
}

internal R_Handle
r_ogl_os_window_equip(WM_Window window)
{
  LNX_WM_Window *window_os = (LNX_WM_Window *)window.u64[0];
  R_OGL_LNX_Window *w = r_ogl_lnx_state->free_window;
  if(w != 0)
  {
    SLLStackPop(r_ogl_lnx_state->free_window);
  }
  else
  {
    w = push_array(r_ogl_lnx_state->arena, R_OGL_LNX_Window, 1);
  }
  MemoryZeroStruct(w);

  //- rjf: create the Wayland EGL window & surface
  {
    Rng2F32 client_rect = wm_client_rect_from_window(window);
    Vec2F32 client_dim = dim_2f32(client_rect);
    w->dim = v2s32(Max((S32)client_dim.x, 1), Max((S32)client_dim.y, 1));
    w->egl_window = wl_egl_window_create(window_os->surface, w->dim.x, w->dim.y);
    if(w->egl_window == 0)
    {
      r_ogl_lnx_wayland_fatal(str8_lit("Couldn't create a Wayland EGL window."));
    }
    w->surface = eglCreateWindowSurface(r_ogl_lnx_state->display, r_ogl_lnx_state->config, (EGLNativeWindowType)w->egl_window, 0);
    if(w->surface == EGL_NO_SURFACE)
    {
      r_ogl_lnx_wayland_fatal(str8_lit("Couldn't create an EGL window surface."));
    }
  }

  R_Handle result = {(U64)w};
  return result;
}

internal void
r_ogl_os_window_unequip(WM_Window os, R_Handle r)
{
  R_OGL_LNX_Window *w = (R_OGL_LNX_Window *)r.u64[0];
  if(w != 0)
  {
    // rjf: release the surface before destroying it, then return to the
    // pre-window pbuffer so GL calls remain valid between windows.
    if(r_ogl_lnx_state->init_surface != EGL_NO_SURFACE)
    {
      eglMakeCurrent(r_ogl_lnx_state->display, r_ogl_lnx_state->init_surface, r_ogl_lnx_state->init_surface, r_ogl_lnx_state->context);
    }
    else
    {
      eglMakeCurrent(r_ogl_lnx_state->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }
    if(w->surface != EGL_NO_SURFACE)
    {
      eglDestroySurface(r_ogl_lnx_state->display, w->surface);
    }
    if(w->egl_window != 0)
    {
      wl_egl_window_destroy(w->egl_window);
    }
    w->surface = EGL_NO_SURFACE;
    w->egl_window = 0;
    SLLStackPush(r_ogl_lnx_state->free_window, w);
  }
}

internal void
r_ogl_os_select_window(WM_Window os, R_Handle r)
{
  R_OGL_Window *outer = (R_OGL_Window *)r.u64[0];
  R_OGL_LNX_Window *w_r = (R_OGL_LNX_Window *)outer->os.u64[0];

  //- rjf: keep the EGL window in sync with the window-manager client rect
  {
    Rng2F32 client_rect = wm_client_rect_from_window(os);
    Vec2F32 client_dim = dim_2f32(client_rect);
    Vec2S32 dim = v2s32(Max((S32)client_dim.x, 1), Max((S32)client_dim.y, 1));
    if(dim.x != w_r->dim.x || dim.y != w_r->dim.y)
    {
      wl_egl_window_resize(w_r->egl_window, dim.x, dim.y, 0, 0);
      w_r->dim = dim;
    }
  }

  eglMakeCurrent(r_ogl_lnx_state->display, w_r->surface, w_r->surface, r_ogl_lnx_state->context);
}

internal void
r_ogl_os_window_swap(WM_Window os, R_Handle r)
{
  R_OGL_Window *outer = (R_OGL_Window *)r.u64[0];
  R_OGL_LNX_Window *w_r = (R_OGL_LNX_Window *)outer->os.u64[0];
  eglSwapBuffers(r_ogl_lnx_state->display, w_r->surface);
}

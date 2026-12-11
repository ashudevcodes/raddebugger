// Copyright (c) Epic Games Tools
// Licensed under the MIT license (https://opensource.org/license/mit/)

#ifndef WINDOW_MANAGER_INC_H
#define WINDOW_MANAGER_INC_H

#include "window_manager.h"

// rjf: compile-time backend selection. build.sh defines WM_WAYLAND=1 for the
// Wayland build; every other build defaults to the X11 backend.
#if !defined(WM_WAYLAND)
# define WM_WAYLAND 0
#endif

#if WM_STUB
# include "window_manager_stub.h"
#elif OS_WINDOWS
# include "win32/window_manager/win32_window_manager.h"
#elif OS_LINUX && WM_WAYLAND
# include "linux/window_manager/wayland/linux_window_manager_wayland.h"
#elif OS_LINUX
# include "linux/window_manager/linux_window_manager.h"
#else
# error Window manager layer not implemented for this operating system.
#endif

#endif // WINDOW_MANAGER_INC_H

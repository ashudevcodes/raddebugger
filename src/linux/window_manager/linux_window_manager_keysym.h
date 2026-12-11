// Copyright (c) Epic Games Tools
// Licensed under the MIT license (https://opensource.org/license/mit/)

#ifndef LINUX_WINDOW_MANAGER_KEYSYM_H
#define LINUX_WINDOW_MANAGER_KEYSYM_H

#include <X11/X.h>
#include <X11/keysym.h>

//////////////////////////////
//~ rjf: Keysym -> Key Mapping

internal WM_Key
lnx_wm_key_from_keysym(KeySym ks, B32 *out_is_right_sided)
{
  WM_Key key = WM_Key_Null;
  B32 is_right_sided = 0;
  switch(ks)
  {
    default:
    {
      if(0){}
      else if(XK_F1 <= ks && ks <= XK_F24) { key = (WM_Key)(WM_Key_F1 + (ks - XK_F1)); }
      else if('0' <= ks && ks <= '9')      { key = WM_Key_0 + (ks-'0'); }
    }break;
    case XK_Escape:{key = WM_Key_Esc;};break;
    case XK_BackSpace:{key = WM_Key_Backspace;}break;
    case XK_Delete:{key = WM_Key_Delete;}break;
    case XK_Return:{key = WM_Key_Return;}break;
    case XK_Pause:{key = WM_Key_Pause;}break;
    case XK_Tab:{key = WM_Key_Tab;}break;
    case XK_Left:{key = WM_Key_Left;}break;
    case XK_Right:{key = WM_Key_Right;}break;
    case XK_Up:{key = WM_Key_Up;}break;
    case XK_Down:{key = WM_Key_Down;}break;
    case XK_Home:{key = WM_Key_Home;}break;
    case XK_End:{key = WM_Key_End;}break;
    case XK_Page_Up:{key = WM_Key_PageUp;}break;
    case XK_Page_Down:{key = WM_Key_PageDown;}break;
    case XK_Alt_L:{ key = WM_Key_Alt; }break;
    case XK_Alt_R:{ key = WM_Key_Alt; is_right_sided = 1;}break;
    case XK_Shift_L:{ key = WM_Key_Shift; }break;
    case XK_Shift_R:{ key = WM_Key_Shift; is_right_sided = 1;}break;
    case XK_Control_L:{ key = WM_Key_Ctrl; }break;
    case XK_Control_R:{ key = WM_Key_Ctrl; is_right_sided = 1;}break;
    case XK_Caps_Lock:{key = WM_Key_CapsLock;}break;
    case XK_Menu:{key = WM_Key_Menu;}break;
    case XK_Scroll_Lock:{key = WM_Key_ScrollLock;}break;
    case XK_Insert:{key = WM_Key_Insert;}break;
    case XK_Num_Lock:{key = WM_Key_NumLock;}break;
    case XK_KP_Divide:{key = WM_Key_NumSlash;}break;
    case XK_KP_Multiply:{key = WM_Key_NumStar;}break;
    case XK_KP_Subtract:{key = WM_Key_NumMinus;}break;
    case XK_KP_Add:{key = WM_Key_NumPlus;}break;
    case XK_KP_Decimal:{key = WM_Key_NumPeriod;}break;
    case XK_KP_0:{key = WM_Key_Num0;}break;
    case XK_KP_1:{key = WM_Key_Num1;}break;
    case XK_KP_2:{key = WM_Key_Num2;}break;
    case XK_KP_3:{key = WM_Key_Num3;}break;
    case XK_KP_4:{key = WM_Key_Num4;}break;
    case XK_KP_5:{key = WM_Key_Num5;}break;
    case XK_KP_6:{key = WM_Key_Num6;}break;
    case XK_KP_7:{key = WM_Key_Num7;}break;
    case XK_KP_8:{key = WM_Key_Num8;}break;
    case XK_KP_9:{key = WM_Key_Num9;}break;
    case '-':{key = WM_Key_Minus;}break;
    case '=':{key = WM_Key_Equal;}break;
    case '[':{key = WM_Key_LeftBracket;}break;
    case ']':{key = WM_Key_RightBracket;}break;
    case ';':{key = WM_Key_Semicolon;}break;
    case '\'':{key = WM_Key_Quote;}break;
    case '.':{key = WM_Key_Period;}break;
    case ',':{key = WM_Key_Comma;}break;
    case '/':{key = WM_Key_Slash;}break;
    case '\\':{key = WM_Key_BackSlash;}break;
    case '\t':{key = WM_Key_Tab;}break;
    case 'a':case 'A':{key = WM_Key_A;}break;
    case 'b':case 'B':{key = WM_Key_B;}break;
    case 'c':case 'C':{key = WM_Key_C;}break;
    case 'd':case 'D':{key = WM_Key_D;}break;
    case 'e':case 'E':{key = WM_Key_E;}break;
    case 'f':case 'F':{key = WM_Key_F;}break;
    case 'g':case 'G':{key = WM_Key_G;}break;
    case 'h':case 'H':{key = WM_Key_H;}break;
    case 'i':case 'I':{key = WM_Key_I;}break;
    case 'j':case 'J':{key = WM_Key_J;}break;
    case 'k':case 'K':{key = WM_Key_K;}break;
    case 'l':case 'L':{key = WM_Key_L;}break;
    case 'm':case 'M':{key = WM_Key_M;}break;
    case 'n':case 'N':{key = WM_Key_N;}break;
    case 'o':case 'O':{key = WM_Key_O;}break;
    case 'p':case 'P':{key = WM_Key_P;}break;
    case 'q':case 'Q':{key = WM_Key_Q;}break;
    case 'r':case 'R':{key = WM_Key_R;}break;
    case 's':case 'S':{key = WM_Key_S;}break;
    case 't':case 'T':{key = WM_Key_T;}break;
    case 'u':case 'U':{key = WM_Key_U;}break;
    case 'v':case 'V':{key = WM_Key_V;}break;
    case 'w':case 'W':{key = WM_Key_W;}break;
    case 'x':case 'X':{key = WM_Key_X;}break;
    case 'y':case 'Y':{key = WM_Key_Y;}break;
    case 'z':case 'Z':{key = WM_Key_Z;}break;
    case ' ':{key = WM_Key_Space;}break;
    case '`':{key = WM_Key_Tick;}break;
  }
  if(out_is_right_sided)
  {
    out_is_right_sided[0] = is_right_sided;
  }
  return key;
}

#endif // LINUX_WINDOW_MANAGER_KEYSYM_H

// Draws the menu's picture over the finished frame.
#pragma once
#include "menu/menu.h"

enum { OVERLAY_BUTTONS, OVERLAY_MENU, OVERLAYS };
void overlay_show(int which, const MenuPicture *picture, int width, int height); // of the window, in pixels

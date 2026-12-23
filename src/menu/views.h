// The two pictures: the menu itself and the frame counter.
#pragma once
#include "menu/menu.h"

enum { COUNTER_W = 372, COUNTER_H = 66 };
void draw_menu(const MenuFacts *facts);
void draw_counter(const MenuFacts *facts);

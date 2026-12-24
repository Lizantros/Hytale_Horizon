// The choices of the player, kept in .horizon/settings.txt.
#pragma once

enum { SET_TERRAIN, SET_DISTANCE, SET_DETAIL, SET_FRAMEGEN, SET_REFLEX, SET_COUNTER, SET_KEY, SET_LANGUAGE,
       SET_SMOOTH, SET_WATER, SET_TARGET, SET_LIGHTS, SET_SHADOWS, SET_AHEAD,
       // Not in the menu. To find what a problem comes from, one part at a time; read at the start.
       SET_HOOK, SET_SHADERS, SET_OVERLAY, SET_CHECK, SET_SEAMS, SETTINGS };
typedef struct {
    const char *name;
    int standard, count, value[6];
} Setting;
extern const Setting settingInfo[SETTINGS];
extern int setting[SETTINGS]; // whole ints, read from any thread
void settings_load(void);
void settings_save(void);

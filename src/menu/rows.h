// What the menu says, in both languages, and which setting each row changes.
#pragma once
#include "core/settings.h"

typedef const char *Text[2]; // English, French
#define SAME(text) {text, text}
#define SAY(text) ((text)[french()])
static inline int french(void) { return setting[SET_LANGUAGE] == 2; }

enum { CHOICE, SWITCH, FACT };
enum { FACT_WORLD, FACT_HIDE, FACT_VIEW, FACT_FRAMES, FACT_STATUS };
typedef struct {
    int page, kind, which; // SET_* or FACT_*
    Text name, help;
    Text value[6];
} Row;
enum { PAGE_TERRAIN, PAGE_LOOKS, PAGE_SMOOTHNESS, PAGE_INTERFACE, PAGES };
enum { ROWS_COUNT = 14 };
extern const Text pageName[PAGES], pageTitle[PAGES];
extern const Row rows[ROWS_COUNT];

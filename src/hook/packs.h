// The lines that go into shaders for distant terrain, and the player's shader pack: SHADERS.md.
// Read once, when first asked for. One caller at a time.
#pragma once

const char *packs_usual(void);     // for the game's own shaders; NULL when the file is missing
const char *packs_interface(void); // the same with the interface, for its lighting and for shaders that ask for it
const char *packs_land(void);      // and with the shader pack; NULL without one

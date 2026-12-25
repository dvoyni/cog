// cog/plugins/text_input.h: text input's api, which platform's plugins implement: typed text, an IME's composition and
// the on-screen keyboard. Transcribed from docs/api.md, text_input; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_TEXT_INPUT_H
#define COG_PUBLIC_TEXT_INPUT_H

#include "../core.h"
#include "../math.h"

#ifdef __cplusplus
extern "C" {
#endif

// Text input's kinds: each chooses the on-screen keyboard and what the IME offers, where the system has kinds
typedef enum cog_text_input {
    COG_TEXT_INPUT_OFF,
    COG_TEXT_INPUT_TEXT, COG_TEXT_INPUT_NUMBER, COG_TEXT_INPUT_DECIMAL, COG_TEXT_INPUT_EMAIL, COG_TEXT_INPUT_URL,
    COG_TEXT_INPUT_PASSWORD
} cog_text_input;

// The composition: the text an IME is composing and has not committed, whole, as it stands when the update starts
typedef struct cog_text_composition {
    const char *text;           // UTF-8, terminated; "" for none; valid until the update returns
    uint32_t selection_start;   // the caret, or the selected range, in bytes into text; equal for a caret
    uint32_t selection_end;
} cog_text_composition;

typedef struct cog_text_input_api {
    COG_THREADSAFE void (*set_text_input)(cog_text_input kind);   // default off; on enables the IME, shows the on-screen keyboard; the kind it has asks for the keyboard again
    COG_THREADSAFE void (*set_text_input_area)(cog_rect area, float caret_x);   // window pixels: the field's line, the caret in from its left; places the candidates
    COG_THREADSAFE const char *(*get_text_input)(void);   // UTF-8 typed since the previous update, without control keys; valid until the update returns
    COG_THREADSAFE cog_text_composition (*get_text_composition)(void);
    COG_THREADSAFE cog_rect (*get_keyboard_area)(void);   // window pixels the on-screen keyboard covers; empty where none shows
} cog_text_input_api;

#define COG_TEXT_INPUT_API         "cog.text_input"
#define COG_TEXT_INPUT_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_text_input_api *cog_text_input_api_get(void);   // the registered text input at this header's version, or NULL

static inline const cog_text_input_api *cog_text_input_api_get(void) {
    return (const cog_text_input_api *)cog_api_get(COG_TEXT_INPUT_API, COG_TEXT_INPUT_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_TEXT_INPUT_H

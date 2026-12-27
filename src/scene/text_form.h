// What a text is made from, which a file writes where its id would stand (architecture.md, ECS, A prefab's file): the form
// scene's and ui's components give their texts by. It is outside scene's implementation, over gfx's api alone, so ui
// shares it whatever scene is composed.

#ifndef COG_SCENE_TEXT_FORM_H
#define COG_SCENE_TEXT_FORM_H

#include "cog.h"

// {"font": "fonts/ui.ttf", "string": "Turret", "style": {"size": 0.3}}, a string left out being empty.
extern const cog_resource_form scene_text_form;

#endif // COG_SCENE_TEXT_FORM_H

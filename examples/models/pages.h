#pragma once

// Khronos' sample models, one a page, on the desktop alone: a folder of them is a developer's own, beside cog's source.

#include <cog.h>

#if defined __APPLE__
#include <TargetConditionals.h>
#endif

#if defined _WIN32 || (defined __linux__ && !defined __ANDROID__) || (defined __APPLE__ && TARGET_OS_OSX)
#define HAS_PAGES 1

// Finds the models in folder, "<model>/<variant>/<file>.gltf" or .glb as Khronos lays them out, and returns how many.
// None is loaded before its page. Once, after the composition. level_scene is what the level's page draws.
uint32_t find_pages(const char *folder, cog_scene level_scene);

// Turns the page where an arrow key says so, and plays the model's next clip where Space does. True while a page is
// shown in place of the level: the first, before the first model and after the last, is the level's.
bool update_pages(void);
#endif

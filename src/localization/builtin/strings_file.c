// cog's loader of "*.strings.json": an object with an object of keys and texts for each language, read by cog's JSON
// reader and inserted as it is read (architecture.md, Localization). A file wrong part-way fails its id, and core then
// destroys the table with what it holds.

#include "core/api.h"
#include "localization/builtin/localization.h"

void localization_load_strings_file(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    // Makes the table for a file with no texts too.
    localization_table_insert(res, "", nullptr, 0);
    // A language, a key and its text, terminated, one after another: each takes less than it does in the file.
    char *language = core_api->alloc(file.size + 1);
    cog_json in = cog_json_open(file);
    cog_json_string name;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        char *key = language + cog_json_copy_string(&in, name, language, name.size + 1) + 1;
        cog_json_begin_object(&in);
        while (cog_json_take_field(&in, &name)) {
            char *text = key + cog_json_copy_string(&in, name, key, name.size + 1) + 1;
            cog_json_string string = cog_json_read_string(&in);
            cog_json_copy_string(&in, string, text, string.size + 1);
            if (!in.problem[0]) localization_table_insert(res, language, &(cog_translation){key, text}, 1);
        }
    }
    if (!cog_json_close(&in)) core_api->resource_fail(res, "%s", in.problem);
    core_api->free(language);
}

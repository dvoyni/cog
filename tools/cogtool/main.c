// cogtool, cog's command-line program (architecture.md, Files: Pack files; Shipping; Repository):
//
//     cogtool pack [--resource-set <set>] <folder> <out.pack>
//                                                   packs every file under the folder, the set's versions in place of
//                                                   the originals
//     cogtool list <pack>                           prints each path in the pack and its size
//     cogtool bundle <platform> <flags> <binary>... packages a built game for a platform
//
// A failure prints one line and exits with 1; wrong arguments to pack and list, or no command, exit with 2.

#include "cogtool.h"

#include <string.h>

static const char usage[] = "usage: cogtool pack [--resource-set <set>] <folder> <out.pack>, cogtool list <pack>, "
                            "or cogtool bundle <platform> <flags> <binary>...";

// Runs cogtool pack with the arguments after "pack": false where they are wrong.
static bool run_pack(int argc, char **args, int *exit_code) {
    const char *paths[2], *set = nullptr;
    int path_count = 0;
    for (int i = 0; i < argc; i++) {
        if (strcmp(args[i], "--resource-set") == 0) {
            if (set || ++i == argc) return false;
            set = args[i];
        } else {
            if (path_count == 2) return false;
            paths[path_count++] = args[i];
        }
    }
    if (path_count < 2) return false;
    *exit_code = pack_command(paths[0], paths[1], set);
    return true;
}

int main(int argc, char **argv) {
    char **args = system_start(&argc, argv);
    int exit_code;
    if (argc >= 2 && strcmp(args[1], "pack") == 0 && run_pack(argc - 2, args + 2, &exit_code)) return exit_code;
    if (argc == 3 && strcmp(args[1], "list") == 0) return list_command(args[2]);
    if (argc >= 2 && strcmp(args[1], "bundle") == 0) return bundle_command(argc - 2, args + 2);
    fprintf(stderr, "cogtool: %s\n", usage);
    return 2;
}

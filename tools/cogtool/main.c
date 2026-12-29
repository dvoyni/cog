// cogtool, cog's command-line program (architecture.md, Files: Pack files; Shipping; Repository):
//
//     cogtool pack [--resource-set <set>] <folder> <out.pack>
//                                                   packs every file under the folder, the set's versions
//                                                   under their plain names
//     cogtool list <pack>                           prints each path in the pack and its size
//     cogtool write-traits [--dry-run] <folder>     writes {"linear": true} beside each image the folder's models use
//                                                   as data, where it has no traits, and prints each file it wrote,
//                                                   or, with --dry-run, would write
//     cogtool cut-landscape <name>.landscape.json <folder>
//                                                   cuts one large land into terrains, written into the folder with a
//                                                   prefab of them all
//     cogtool bundle <platform> <flags> <binary>... packages a built game for a platform
//
// A failure prints one line and exits with 1; wrong arguments to pack, list, write-traits and
// cut-landscape, or no command, exit with 2.

#include "cogtool.h"

#include <string.h>

static const char usage[] = "usage: cogtool pack [--resource-set <set>] <folder> <out.pack>, cogtool list <pack>, "
                            "cogtool write-traits [--dry-run] <folder>, cogtool cut-landscape "
                            "<name>.landscape.json <folder>, or cogtool bundle <platform> <flags> <binary>...";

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

// Runs cogtool write-traits with the arguments after "write-traits": false where they are wrong.
static bool run_write_traits(int argc, char **args, int *exit_code) {
    const char *folder = nullptr;
    bool is_dry_run = false;
    for (int i = 0; i < argc; i++) {
        if (strcmp(args[i], "--dry-run") == 0) {
            is_dry_run = true;
        } else {
            if (folder) return false;
            folder = args[i];
        }
    }
    if (!folder) return false;
    *exit_code = write_traits_command(folder, is_dry_run);
    return true;
}

int main(int argc, char **argv) {
    char **args = system_start(&argc, argv);
    int exit_code;
    if (argc >= 2 && strcmp(args[1], "pack") == 0 && run_pack(argc - 2, args + 2, &exit_code)) return exit_code;
    if (argc == 3 && strcmp(args[1], "list") == 0) return list_command(args[2]);
    if (argc >= 2 && strcmp(args[1], "write-traits") == 0 && run_write_traits(argc - 2, args + 2, &exit_code))
        return exit_code;
    if (argc == 4 && strcmp(args[1], "cut-landscape") == 0) return cut_landscape_command(args[2], args[3]);
    if (argc >= 2 && strcmp(args[1], "bundle") == 0) return bundle_command(argc - 2, args + 2);
    fprintf(stderr, "cogtool: %s\n", usage);
    return 2;
}

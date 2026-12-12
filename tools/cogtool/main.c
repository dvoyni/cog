// cogtool, cog's command-line program (architecture.md, Files: Pack files; Shipping; Repository):
//
//     cogtool pack <folder> <out.pack>              packs every file under the folder
//     cogtool list <pack>                           prints each path in the pack and its size
//     cogtool bundle <platform> <flags> <binary>... packages a built game for a platform
//
// A failure prints one line and exits with 1; wrong arguments to pack and list, or no command, exit with 2.

#include "cogtool.h"

#include <string.h>

static const char usage[] = "usage: cogtool pack <folder> <out.pack>, cogtool list <pack>, or cogtool bundle "
                            "<platform> <flags> <binary>...";

int main(int argc, char **argv) {
    char **args = system_start(&argc, argv);
    if (argc == 4 && strcmp(args[1], "pack") == 0) return pack_command(args[2], args[3]);
    if (argc == 3 && strcmp(args[1], "list") == 0) return list_command(args[2]);
    if (argc >= 2 && strcmp(args[1], "bundle") == 0) return bundle_command(argc - 2, args + 2);
    fprintf(stderr, "cogtool: %s\n", usage);
    return 2;
}

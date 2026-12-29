// Compatibility launcher for Clang 17: Blood's ui package requests -std=c23,
// which Clang 17 rejects even though -std=c2x accepts the same C23 features.
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    char **args = calloc((size_t)argc + 2, sizeof(char *));
    if (!args) return 111;
    args[0] = "clang.exe";
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-std=c23") == 0) {
            args[i] = "-std=c2x";
        } else {
            args[i] = argv[i];
        }
    }
    args[argc] = NULL;
    intptr_t rc = _spawnvp(_P_WAIT, "clang.exe", (const char *const *)args);
    if (rc == -1) {
        perror("spawn clang");
        return 112;
    }
    return (int)rc;
}

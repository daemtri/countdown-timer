// Embeds a Windows .ico file into an existing PE executable as its main icon
// resource group (RT_GROUP_ICON #1 + RT_ICON #1..#N) using the Win32 resource
// update API. Usage: embed_icon <exe> <ico>
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static wchar_t *widen_arg(const char *s) {
    int n = MultiByteToWideChar(CP_ACP, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) return NULL;
    if (MultiByteToWideChar(CP_ACP, 0, s, -1, w, n) <= 0) {
        free(w);
        return NULL;
    }
    return w;
}

static unsigned int rd16(const unsigned char *p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int rd32(const unsigned char *p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static void wr16(unsigned char *p, unsigned int v) {
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
}

static int fail_update(HANDLE update, const char *what) {
    DWORD err = GetLastError();
    if (update) EndUpdateResourceW(update, TRUE);
    fprintf(stderr, "embed_icon: %s failed (Win32 error %lu)\n", what, (unsigned long)err);
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: embed_icon <exe> <ico>\n");
        return 2;
    }
    FILE *f = fopen(argv[2], "rb");
    if (!f) {
        perror("embed_icon: open ico");
        return 1;
    }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 1; }
    long size = ftell(f);
    if (size < 6) { fclose(f); fprintf(stderr, "embed_icon: icon file too small\n"); return 1; }
    rewind(f);
    unsigned char *data = (unsigned char *)malloc((size_t)size);
    if (!data) { fclose(f); return 1; }
    if (fread(data, 1, (size_t)size, f) != (size_t)size) { fclose(f); free(data); return 1; }
    fclose(f);

    if (rd16(data) != 0 || rd16(data + 2) != 1) {
        fprintf(stderr, "embed_icon: not a valid .ico file\n");
        free(data);
        return 1;
    }
    int count = (int)rd16(data + 4);
    if (count <= 0 || count > 64 || size < 6 + count * 16) {
        fprintf(stderr, "embed_icon: invalid icon directory\n");
        free(data);
        return 1;
    }
    for (int i = 0; i < count; i++) {
        const unsigned char *e = data + 6 + i * 16;
        unsigned int bytes = rd32(e + 8);
        unsigned int off = rd32(e + 12);
        if ((unsigned long long)off + bytes > (unsigned long long)size) {
            fprintf(stderr, "embed_icon: icon image %d is out of bounds\n", i);
            free(data);
            return 1;
        }
    }

    wchar_t *wexe = widen_arg(argv[1]);
    if (!wexe) { free(data); return 1; }
    HANDLE update = BeginUpdateResourceW(wexe, FALSE);
    if (!update) {
        fprintf(stderr, "embed_icon: cannot open executable for resource update (Win32 error %lu)\n",
                (unsigned long)GetLastError());
        free(wexe);
        free(data);
        return 1;
    }
    free(wexe);

    WORD lang = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);
    for (int i = 0; i < count; i++) {
        const unsigned char *e = data + 6 + i * 16;
        unsigned int bytes = rd32(e + 8);
        unsigned int off = rd32(e + 12);
        WORD id = (WORD)(i + 1);
        if (!UpdateResourceW(update, RT_ICON, (LPCWSTR)MAKEINTRESOURCEW(id), lang, data + off, bytes)) {
            free(data);
            return fail_update(update, "UpdateResource(RT_ICON)");
        }
    }

    size_t group_size = 6 + (size_t)count * 14;
    unsigned char *group = (unsigned char *)calloc(1, group_size);
    if (!group) {
        free(data);
        return fail_update(update, "alloc icon group");
    }
    wr16(group, 0);
    wr16(group + 2, 1);
    wr16(group + 4, (unsigned int)count);
    for (int i = 0; i < count; i++) {
        const unsigned char *e = data + 6 + i * 16;
        unsigned char *ge = group + 6 + i * 14;
        memcpy(ge, e, 12); // width, height, colors, reserved, planes, bitcount, bytes
        wr16(ge + 12, (unsigned int)(i + 1));
    }
    if (!UpdateResourceW(update, RT_GROUP_ICON, (LPCWSTR)MAKEINTRESOURCEW(1), lang, group, (DWORD)group_size)) {
        free(group);
        free(data);
        return fail_update(update, "UpdateResource(RT_GROUP_ICON)");
    }
    free(group);
    free(data);

    if (!EndUpdateResourceW(update, FALSE)) {
        fprintf(stderr, "embed_icon: EndUpdateResource failed (Win32 error %lu)\n",
                (unsigned long)GetLastError());
        return 1;
    }
    printf("embedded %d icon image(s) from %s into %s\n", count, argv[2], argv[1]);
    return 0;
}

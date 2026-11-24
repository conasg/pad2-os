/* Build with -I pointing at the generated Pad2Splash.h. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STATIC static
#define VOID void
#define CONST const
typedef uint8_t UINT8;
typedef uint32_t UINT32;
typedef size_t UINTN;
#include "Pad2Splash.h"

int main(int argc, char **argv)
{
    enum { Width = 3000, Height = 2120 };
    if (argc != 3 || (strcmp(argv[1], "android") && strcmp(argv[1], "linux"))) {
        fprintf(stderr, "usage: %s android|linux OUTPUT.ppm\n", argv[0]);
        return 1;
    }
    UINT32 *fb = malloc((size_t)Width * Height * sizeof(*fb));
    if (!fb) return 1;
    for (size_t i = 0; i < (size_t)Width * Height; ++i)
        fb[i] = 0xdeadbeef;
    if (!strcmp(argv[1], "android")) Pad2SplashDraw(fb, Width, Height);
    else Pad2SplashLinuxDraw(fb, Width, Height);
    FILE *out = fopen(argv[2], "wbx");
    if (!out) {
        perror(argv[2]);
        free(fb);
        return 1;
    }
    int ok = fprintf(out, "P6\n%d %d\n255\n", Width, Height) > 0;
    for (size_t y = 0; ok && y < Height; ++y) {
        UINT8 row[Width * 3];
        for (size_t x = 0; x < Width; ++x) {
            UINT32 pixel = fb[y * Width + x];
            if (pixel >> 24) ok = 0;
            row[3 * x] = (UINT8)(pixel >> 16);
            row[3 * x + 1] = (UINT8)(pixel >> 8);
            row[3 * x + 2] = (UINT8)pixel;
        }
        if (fwrite(row, 1, sizeof(row), out) != sizeof(row)) ok = 0;
    }
    if (fclose(out) != 0) ok = 0;
    free(fb);
    if (!ok) fputs("framebuffer validation or PPM write failed\n", stderr);
    return ok ? 0 : 1;
}

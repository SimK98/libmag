#include "mag.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <wchar.h>
#endif

/* Do not use assert for calls: test side effects must survive NDEBUG. */
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                           \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, uint32_t v)
{
    put16(p, (unsigned)(v & 65535));
    put16(p + 2, (unsigned)(v >> 16));
}

static unsigned dot(const MAGIMAGE *i, size_t x, size_t y)
{
    const uint8_t *p = mag_get_pixels_const(i) + y * mag_get_stride(i);

    x += mag_get_pixel_offset(i);
    return mag_get_bpp(i) == 8 ? p[x] : (p[x / 2] >> (x % 2 ? 0 : 4)) & 15u;
}

static unsigned char *save(const MAGIMAGE *i, size_t *n)
{
    unsigned char *p;
    size_t size = 0;

    CHECK(mag_save_memory(i, NULL, 0, &size) == MAG_OK);
    p = (unsigned char *)malloc(size);
    CHECK(p);
    CHECK(mag_save_memory(i, p, size, &size) == MAG_OK);
    *n = size;
    return p;
}

static unsigned char *dib(const MAGIMAGE *i, size_t *n)
{
    unsigned char *p;
    size_t size = 0;

    CHECK(mag_to_dib(i, NULL, 0, &size) == MAG_OK);
    p = (unsigned char *)malloc(size);
    CHECK(p);
    CHECK(mag_to_dib(i, p, size, &size) == MAG_OK);
    *n = size;
    return p;
}

static void same(const MAGIMAGE *a, const MAGIMAGE *b)
{
    MAGHEADER ha;
    MAGHEADER hb;
    size_t na;
    size_t nb;
    const void *pa;
    const void *pb;
    unsigned j;

    CHECK(!mag_get_header(a, &ha));
    CHECK(!mag_get_header(b, &hb));
    CHECK(!memcmp(ha.machine_name, hb.machine_name, sizeof(ha.machine_name)));
    CHECK(!memcmp(ha.user_name, hb.user_name, sizeof(ha.user_name)));
    CHECK(ha.machine_code == hb.machine_code && ha.machine_flags == hb.machine_flags &&
          ha.screen_mode == hb.screen_mode);
    CHECK(ha.x_start == hb.x_start && ha.x_end == hb.x_end && ha.y_start == hb.y_start &&
          ha.y_end == hb.y_end);
    CHECK(mag_get_pixels_size(a) == mag_get_pixels_size(b));
    CHECK(!memcmp(mag_get_pixels_const(a), mag_get_pixels_const(b), mag_get_pixels_size(a)));
    for (j = 0; j < mag_get_colors(a); j++) {
        const MAGCOLOR *p = mag_get_palette_const(a) + j;
        const MAGCOLOR *q = mag_get_palette_const(b) + j;
        CHECK(p->r == q->r && p->g == q->g && p->b == q->b);
    }
    pa = mag_get_comment_raw(a, &na);
    pb = mag_get_comment_raw(b, &nb);
    CHECK(na == nb);
    if (na) {
        CHECK(!memcmp(pa, pb, na));
    }
}

static void reject(const unsigned char *p, size_t n, int expected)
{
    MAGIMAGE *i = NULL;
    int r = mag_load_memory(p, n, &i);

    CHECK(r != MAG_OK && !i);
    if (expected) {
        CHECK(r == expected);
    }
}

/* An independent, literal-heavy stream: six words/row, 17 rows.
   At most one nonzero code per row at word 4 or 5 (zero-based).
   Flags are assembled independently of libmag's encoder. */
static void reference_fixture(unsigned bpp)
{
    unsigned char file[2048];
    unsigned char raw[17 * 12];
    unsigned char prev[3] = {0, 0, 0};
    const unsigned rx[16] = {0, 1, 2, 4, 0, 1, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0};
    const unsigned ry[16] = {0, 0, 0, 0, 1, 1, 2, 2, 2, 4, 4, 4, 8, 8, 8, 16};
    unsigned code_by_row[17] = {0, 4, 5, 1, 2, 3, 6, 7, 8, 9, 10, 11, 12, 13, 14, 0, 15};
    unsigned char *p = file + 33;
    unsigned a = 32 + (1u << bpp) * 3;
    unsigned b = a + 8;
    unsigned c;
    unsigned bi = 0;
    unsigned ci = 0;
    unsigned y;
    unsigned x;
    unsigned g;
    unsigned code;
    unsigned k;
    unsigned diff;
    MAGIMAGE *i = NULL;
    MAGIMAGE *j = NULL;
    size_t size;
    size_t n;
    unsigned char *saved;

    memset(file, 0, sizeof(file));
    memcpy(file, "MAKI02  PC98 ", 13);
    memset(file + 13, ' ', 19);
    file[32] = 0x1a;
    p[3] = (unsigned char)(bpp == 8 ? 0x81 : 0x06);
    put16(p + 8, 12 * 8 / bpp - 1);
    put16(p + 10, 16);
    for (y = 0; y < 17; y++) {
        for (g = 0; g < 3; g++) {
            unsigned char v =
                (unsigned char)(g == 2 ? (y % 2 ? code_by_row[y] << 4 : code_by_row[y]) : 0);
            diff = v ^ prev[g];
            prev[g] = v;
            if (diff) {
                p[a + (y * 3 + g) / 8] |= (unsigned char)(128u >> ((y * 3 + g) % 8));
                p[b + bi++] = (unsigned char)diff;
            }
        }
    }
    c = b + ((bi + 1) & ~1u);
    put32(p + 12, a);
    put32(p + 16, b);
    put32(p + 20, c - b);
    put32(p + 24, c);
    for (y = 0; y < 17; y++) {
        for (x = 0; x < 6; x++) {
            k = y * 12 + x * 2;
            code = x == (y % 2 ? 4u : 5u) ? code_by_row[y] : 0;
            if (code) {
                unsigned src = (y - ry[code]) * 12 + (x - rx[code]) * 2;
                raw[k] = raw[src];
                raw[k + 1] = raw[src + 1];
            } else {
                raw[k] = (unsigned char)(y * 7 + x);
                raw[k + 1] = (unsigned char)(0xd0 + x);
                p[c + ci++] = raw[k];
                p[c + ci++] = raw[k + 1];
            }
        }
    }
    put32(p + 28, ci);
    size = 33 + c + ci;
    CHECK(!mag_load_memory(file, size, &i));
    CHECK(mag_get_stride(i) == 12);
    CHECK(!memcmp(raw, mag_get_pixels_const(i), sizeof(raw)));
    saved = save(i, &n);
    CHECK(!mag_load_memory(saved, n, &j));
    same(i, j);
    free(saved);
    mag_free_image(j);
    mag_free_image(i);
    /* Nonzero code 1 at x=0,y=1 crosses a row, even though linear address is valid.
       Move the first set A bit from row 1, group 2 to row 1, group 0,
       and replace its B delta with 0x10. */
    p[a] &= (unsigned char)~(128u >> 5);
    p[a] |= 128u >> 3;
    p[b] = 0x10;
    reject(file, size, MAG_ERR_CORRUPTED);
}

static void roundtrip(unsigned bpp)
{
    MAGIMAGE *a = NULL;
    MAGIMAGE *b = NULL;
    MAGIMAGE *c = NULL;
    MAGHEADER h;
    MAGHEADER old;
    MAGCOLOR *pal;
    uint8_t *p;
    unsigned char *m;
    unsigned char *m2;
    unsigned char *d;
    unsigned char *top;
    size_t n;
    size_t n2;
    size_t dn;
    size_t k;
    size_t y;
    size_t x;
    size_t s;
    size_t off;
    size_t ds;
    char buf[20];
    const unsigned char comment[] = {0x81, 0x40, 0, 'x', '\r', '\n', ' '};

    /* Exercise a partial image whose visible origin is not word-aligned. */
    CHECK(!mag_create(13, 19, bpp, &a));
    CHECK(!mag_set_position(a, 3, 8));
    CHECK(mag_get_pixel_offset(a) == 3);
    CHECK(mag_get_stride(a) == (bpp == 4 ? 8 : 16));
    CHECK(!mag_set_screen_mode(a, (uint8_t)(bpp == 4 ? 0x37 : 0x81)));
    CHECK(mag_get_colors(a) == (1u << bpp));
    CHECK(!mag_get_header(a, &h));
    h.machine_code = bpp == 8 ? 3 : 0x88;
    h.machine_flags = 0x11;
    h.machine_name[1] = 0;
    h.user_name[2] = 0;
    h.user_name[3] = 'Q';
    h.machine_name[4] = 0x7f;
    h.user_name[18] = 0;
    CHECK(!mag_set_header(a, &h));

    /* Preserve embedded NULs and all fixed-length metadata bytes. */
    CHECK(!mag_set_comment_raw(a, comment, sizeof(comment)));
    CHECK(mag_get_comment(a, NULL, 0) == sizeof(comment) + 1);
    CHECK(mag_get_comment(a, buf, sizeof(buf)) == sizeof(comment) + 1 &&
          !memcmp(buf, comment, sizeof(comment)) && !buf[sizeof(comment)]);
    CHECK(mag_get_machine_name(a, buf, 2) == 6 && !buf[0]);
    CHECK(mag_get_user_name(a, buf, sizeof(buf)) == 20 && buf[3] == 'Q' && buf[19] == 0);
    CHECK(mag_set_machine_name(a, "123456") != 0);
    CHECK(mag_set_comment(a, "bad\x1a") != 0);
    CHECK(mag_set_screen_mode(a, (uint8_t)(mag_get_screen_mode(a) ^ 0x80)) != 0);
    CHECK(!mag_get_header(a, &old));
    CHECK(old.screen_mode == h.screen_mode);
    p = mag_get_pixels(a);
    for (k = 0; k < mag_get_pixels_size(a); k++) {
        p[k] = (uint8_t)(k * 73u + 13u);
    }
    pal = mag_get_palette(a);
    for (k = 0; k < mag_get_colors(a); k++) {
        pal[k].r = (uint8_t)(k * 17u + 1u);
        pal[k].g = (uint8_t)(k * 16u + 15u);
        pal[k].b = (uint8_t)(255u - k);
    }

    /* Identical input must produce identical compressed bytes. */
    m = save(a, &n);
    m2 = save(a, &n2);
    CHECK(n == n2 && !memcmp(m, m2, n));
    memset(m2, 0x5a, n);
    n2 = 0;
    CHECK(mag_save_memory(a, m2, n - 1, &n2) == MAG_ERR_BUFFER_TOO_SMALL && n2 == n);
    for (k = 0; k < n; k++) {
        CHECK(m2[k] == 0x5a);
    }
    CHECK(!mag_load_memory(m, n, &b));
    same(a, b);
    for (k = 0; k < n; k++) {
        reject(m, k, 0);
    }
    m2 = (unsigned char *)realloc(m2, n + 1);
    CHECK(m2);
    memcpy(m2, m, n);
    m2[n] = 42;
    reject(m2, n + 1, MAG_ERR_UNSUPPORTED);

    /* DIB conversion preserves the visible pixels, not MAG boundary padding. */
    d = dib(a, &dn);
    CHECK(!mag_from_dib(d, dn, &c));
    CHECK(mag_get_x(c) == 0 && mag_get_y(c) == 0);
    for (y = 0; y < 19; y++) {
        for (x = 0; x < 13; x++) {
            CHECK(dot(a, x, y) == dot(c, x, y));
        }
    }
    mag_free_image(c);
    c = NULL;

    /* Build a top-down DIB independently from the bottom-up output. */
    off = 40 + 4 * mag_get_colors(a);
    ds = ((13 * bpp + 31) / 32) * 4;
    top = (unsigned char *)malloc(dn);
    CHECK(top);
    memcpy(top, d, off);
    put32(top + 8, (uint32_t)(0u - 19u));
    for (y = 0; y < 19; y++) {
        memcpy(top + off + y * ds, d + off + (18 - y) * ds, ds);
    }
    CHECK(!mag_from_dib(top, dn, &c));
    for (y = 0; y < 19; y++) {
        for (x = 0; x < 13; x++) {
            CHECK(dot(a, x, y) == dot(c, x, y));
        }
    }
    mag_free_image(c);
    c = NULL;
    put32(top + 8, 0x80000000u);
    CHECK(mag_from_dib(top, dn, &c) == MAG_ERR_CORRUPTED && !c);
    for (k = 0; k < dn; k++) {
        CHECK(mag_from_dib(d, k, &c) != MAG_OK && !c);
    }
    s = 0;
    memset(top, 0x55, dn);
    CHECK(mag_to_dib(a, top, dn - 1, &s) == MAG_ERR_BUFFER_TOO_SMALL && s == dn);
    for (k = 0; k < dn; k++) {
        CHECK(top[k] == 0x55);
    }

    /* Changing the position must preserve visible pixels. */
    CHECK(!mag_set_position(b, 4, 10));
    for (y = 0; y < 19; y++) {
        for (x = 0; x < 13; x++) {
            CHECK(dot(a, x, y) == dot(b, x, y));
        }
    }
    CHECK(mag_set_position(b, 65535, 0) != MAG_OK);
    CHECK(mag_get_x(b) == 4);
    free(top);
    free(d);
    free(m2);
    free(m);
    mag_free_image(a);
    mag_free_image(b);
}

static void partial_palette(void)
{
    unsigned char d[52] = {0};
    MAGIMAGE *i = NULL;

    put32(d, 40);
    put32(d + 4, 3);
    put32(d + 8, 1);
    put16(d + 12, 1);
    put16(d + 14, 4);
    put32(d + 32, 2);
    d[44] = 0x17;
    d[48] = 0x10;
    d[49] = 0x1f;
    CHECK(!mag_from_dib(d, sizeof(d), &i));
    CHECK(dot(i, 2, 0) == 1 && mag_get_palette(i)[1].b == 0x17 && mag_get_palette(i)[2].b == 0);
    mag_free_image(i);
    i = NULL;
    d[48] = 0x20;
    CHECK(mag_from_dib(d, sizeof(d), &i) == MAG_ERR_CORRUPTED && !i);
}

static void performance(void)
{
    MAGIMAGE *i = NULL;
    size_t j;
    size_t n;
    uint32_t seed = 1;
    unsigned char *p;
    unsigned char *m;
    clock_t t;

    CHECK(!mag_create(640, 400, 4, &i));
    p = mag_get_pixels(i);
    for (j = 0; j < mag_get_pixels_size(i); j++) {
        seed = seed * 1664525u + 1013904223u;
        p[j] = (uint8_t)(seed >> 24);
    }
    t = clock();
    m = save(i, &n);
    printf("640x400 4bpp random, query + encode: %.3f ms, %lu bytes\n",
           1000.0 * (clock() - t) / CLOCKS_PER_SEC,
           (unsigned long)n);
    CHECK(!mag_save("libmag-test-output.mag", i));
    {
        MAGIMAGE *jimage = NULL;
        CHECK(!mag_load("libmag-test-output.mag", &jimage));
        same(i, jimage);
        mag_free_image(jimage);
    }
    remove("libmag-test-output.mag");
    free(m);
    mag_free_image(i);
}

/* The narrow API uses the same path bytes as the C runtime. */
static void file_path_fixture(void)
{
#ifdef __linux__
    const char *path = "libmag-test-\xff.mag";
#else
    const char *path = "libmag-test-narrow.mag";
#endif
    MAGIMAGE *image = NULL;
    MAGIMAGE *loaded = NULL;
    FILE *file;

    CHECK(mag_create(8, 2, 4, &image) == MAG_OK);
    CHECK(mag_save(path, image) == MAG_OK);
    file = fopen(path, "rb");
    CHECK(file != NULL);
    CHECK(fclose(file) == 0);
    CHECK(mag_load_ex(path, MAG_LOAD_RECOVER, &loaded) == MAG_OK);
    same(image, loaded);
    mag_free_image(loaded);
    loaded = NULL;
    CHECK(mag_load_ex(path, 2u, &loaded) == MAG_ERR_ARGUMENT && !loaded);
    CHECK(mag_save(path, NULL) == MAG_ERR_ARGUMENT);
    CHECK(mag_load(path, &loaded) == MAG_OK);
    same(image, loaded);
    mag_free_image(loaded);
    loaded = NULL;
    CHECK(remove(path) == 0);
    CHECK(mag_load(path, &loaded) == MAG_ERR_OPEN && !loaded);
    CHECK(mag_load(NULL, &loaded) == MAG_ERR_ARGUMENT && !loaded);
    CHECK(mag_save(NULL, image) == MAG_ERR_ARGUMENT);
    mag_free_image(image);
}

#ifdef _WIN32
static void wide_file_path_fixture(void)
{
    /* Japanese characters and a character outside CP932. */
    const wchar_t *path = L"libmag-test-\x753b\x50cf-\x2603.mag";
    MAGIMAGE *image = NULL;
    MAGIMAGE *loaded = NULL;
    unsigned char *encoded;
    size_t size;
    FILE *file;

    CHECK(mag_create(8, 1, 4, &image) == MAG_OK);
    mag_get_pixels(image)[0] = 0x12;
    mag_get_pixels(image)[1] = 0x34;
    mag_get_pixels(image)[2] = 0x56;
    mag_get_pixels(image)[3] = 0x78;
    CHECK(mag_save_w(path, image) == MAG_OK);
    CHECK(mag_load_w(path, &loaded) == MAG_OK);
    same(image, loaded);
    mag_free_image(loaded);
    loaded = NULL;
    CHECK(mag_load_ex_w(path, MAG_LOAD_RECOVER, &loaded) == MAG_OK);
    same(image, loaded);
    mag_free_image(loaded);
    loaded = NULL;
    CHECK(mag_load_ex_w(path, 2u, &loaded) == MAG_ERR_ARGUMENT && !loaded);
    CHECK(mag_save_w(path, NULL) == MAG_ERR_ARGUMENT);
    CHECK(mag_load_w(path, &loaded) == MAG_OK);
    same(image, loaded);
    mag_free_image(loaded);
    loaded = NULL;

    /* Truncate one literal byte and exercise recovery via the wide API. */
    encoded = save(image, &size);
    CHECK(size > 1);
    file = _wfopen(path, L"wb");
    CHECK(file != NULL);
    CHECK(fwrite(encoded, 1, size - 1, file) == size - 1);
    CHECK(fclose(file) == 0);
    free(encoded);
    CHECK(mag_load_w(path, &loaded) == MAG_ERR_CORRUPTED && !loaded);
    CHECK(mag_load_ex_w(path, MAG_LOAD_RECOVER, &loaded) == MAG_WARN_PARTIAL && loaded);
    mag_free_image(loaded);
    loaded = NULL;
    CHECK(_wremove(path) == 0);
    CHECK(mag_load_w(path, &loaded) == MAG_ERR_OPEN && !loaded);
    CHECK(mag_load_w(NULL, &loaded) == MAG_ERR_ARGUMENT && !loaded);
    CHECK(mag_load_ex_w(path, 0, NULL) == MAG_ERR_ARGUMENT);
    CHECK(mag_save_w(NULL, image) == MAG_ERR_ARGUMENT);
    mag_free_image(image);
}
#endif

/* Test external files without redistributing the user's image assets. */
static void test_external_file(const char *filename)
{
    MAGIMAGE *original = NULL;
    MAGIMAGE *reloaded = NULL;
    MAGIMAGE *converted = NULL;
    const MAGCOLOR *palette;
    const MAGCOLOR *converted_palette;
    unsigned char *encoded;
    unsigned char *bitmap;
    size_t encoded_size;
    size_t bitmap_size;
    size_t x;
    size_t y;
    unsigned color;
    int result;

    result = mag_load(filename, &original);
    if (result != MAG_OK) {
        fprintf(stderr, "%s: %s\n", filename, mag_strerror(result));
    }
    CHECK(result == MAG_OK);
    encoded = save(original, &encoded_size);
    CHECK(mag_load_memory(encoded, encoded_size, &reloaded) == MAG_OK);
    same(original, reloaded);

    bitmap = dib(original, &bitmap_size);
    CHECK(mag_from_dib(bitmap, bitmap_size, &converted) == MAG_OK);
    CHECK(mag_get_width(original) == mag_get_width(converted));
    CHECK(mag_get_height(original) == mag_get_height(converted));
    CHECK(mag_get_bpp(original) == mag_get_bpp(converted));
    palette = mag_get_palette_const(original);
    converted_palette = mag_get_palette_const(converted);
    for (color = 0; color < mag_get_colors(original); color++) {
        CHECK(palette[color].r == converted_palette[color].r);
        CHECK(palette[color].g == converted_palette[color].g);
        CHECK(palette[color].b == converted_palette[color].b);
    }
    for (y = 0; y < mag_get_height(original); y++) {
        for (x = 0; x < mag_get_width(original); x++) {
            CHECK(dot(original, x, y) == dot(converted, x, y));
        }
    }
    printf("%s: %u x %u, %u bpp, re-encoded %lu bytes, PASS\n",
           filename,
           (unsigned)mag_get_width(original),
           (unsigned)mag_get_height(original),
           mag_get_bpp(original),
           (unsigned long)encoded_size);
    free(bitmap);
    free(encoded);
    mag_free_image(converted);
    mag_free_image(reloaded);
    mag_free_image(original);
}

static void short_text_fixture(void)
{
    MAGIMAGE *original = NULL;
    MAGIMAGE *reloaded = NULL;
    MAGHEADER header;
    unsigned char *encoded;
    size_t size;

    CHECK(mag_create(8, 1, 4, &original) == MAG_OK);
    encoded = save(original, &size);
    CHECK(encoded[32] == 0x1a);
    /* Remove the optional separator, leaving all relative offsets unchanged. */
    memmove(encoded + 31, encoded + 32, size - 32);
    CHECK(mag_load_memory(encoded, size - 1, &reloaded) == MAG_OK);
    CHECK(mag_get_header(reloaded, &header) == MAG_OK);
    CHECK(header.user_name[18] == ' ');
    CHECK(mag_get_comment(reloaded, NULL, 0) == 1);
    mag_free_image(original);
    original = reloaded;
    reloaded = NULL;
    free(encoded);
    encoded = save(original, &size);
    CHECK(encoded[31] == 0x1a);
    CHECK(mag_load_memory(encoded, size, &reloaded) == MAG_OK);
    same(original, reloaded);
    free(encoded);
    mag_free_image(original);
    mag_free_image(reloaded);
}

/* The public text fields include all 24 bytes, but never a terminator. */
static void header_text_fixture(void)
{
    MAGIMAGE *image = NULL;
    MAGIMAGE *loaded = NULL;
    MAGHEADER header;
    MAGHEADER invalid;
    unsigned char *encoded;
    unsigned char *shortened;
    char machine[6];
    char author[20];
    size_t size;
    size_t short_size;

    CHECK(mag_create(8, 1, 4, &image) == MAG_OK);
    CHECK(mag_set_machine_name(image, "PC-98") == MAG_OK);
    CHECK(mag_set_user_name(image, "1234567890123456789") == MAG_OK);
    CHECK(mag_get_machine_name(image, NULL, 0) == sizeof(machine));
    CHECK(mag_get_user_name(image, NULL, 0) == sizeof(author));
    CHECK(mag_get_machine_name(image, machine, sizeof(machine)) == sizeof(machine));
    CHECK(mag_get_user_name(image, author, sizeof(author)) == sizeof(author));
    CHECK(!strcmp(machine, "PC-98"));
    CHECK(!strcmp(author, "1234567890123456789"));
    CHECK(mag_set_machine_name(image, "123456") != MAG_OK);
    CHECK(mag_set_user_name(image, "12345678901234567890") != MAG_OK);
    CHECK(mag_get_header(image, &header) == MAG_OK);
    invalid = header;
    invalid.machine_name[4] = 0x1a;
    CHECK(mag_set_header(image, &invalid) == MAG_ERR_ARGUMENT);
    invalid = header;
    invalid.user_name[18] = 0x1a;
    CHECK(mag_set_header(image, &invalid) == MAG_ERR_ARGUMENT);
    encoded = save(image, &size);
    CHECK(!memcmp(encoded + 8, "PC-981234567890123456789", 24));
    CHECK(encoded[32] == 0x1a && encoded[33] == 0);
    encoded[33] = 1;
    reject(encoded, size, MAG_ERR_CORRUPTED);
    encoded[33] = 0;
    CHECK(mag_load_memory(encoded, size, &loaded) == MAG_OK);
    same(image, loaded);
    mag_free_image(loaded);
    loaded = NULL;

    /* The 31-byte input is padded in the public header only. Adding a
       comment or a non-space nineteenth author byte restores full output. */
    memmove(encoded + 31, encoded + 32, size - 32);
    CHECK(mag_load_memory(encoded, size - 1, &loaded) == MAG_OK);
    CHECK(mag_get_header(loaded, &header) == MAG_OK);
    CHECK(header.user_name[18] == ' ');
    CHECK(mag_set_position(loaded, 8, 1) == MAG_OK);
    shortened = save(loaded, &short_size);
    CHECK(shortened[31] == 0x1a);
    free(shortened);
    CHECK(mag_set_user_name(loaded, "123456789012345678X") == MAG_OK);
    shortened = save(loaded, &short_size);
    CHECK(shortened[31] == 'X' && shortened[32] == 0x1a);
    free(shortened);
    mag_free_image(loaded);
    loaded = NULL;
    CHECK(mag_load_memory(encoded, size - 1, &loaded) == MAG_OK);
    CHECK(mag_get_header(loaded, &header) == MAG_OK);
    header.user_name[18] = 'Y';
    CHECK(mag_set_header(loaded, &header) == MAG_OK);
    shortened = save(loaded, &short_size);
    CHECK(shortened[31] == 'Y' && shortened[32] == 0x1a);
    free(shortened);
    mag_free_image(loaded);
    loaded = NULL;
    CHECK(mag_load_memory(encoded, size - 1, &loaded) == MAG_OK);
    CHECK(mag_set_comment(loaded, "comment") == MAG_OK);
    shortened = save(loaded, &short_size);
    CHECK(shortened[31] == ' ' && !memcmp(shortened + 32, "comment", 7));
    CHECK(shortened[39] == 0x1a);
    free(shortened);
    CHECK(mag_set_comment(loaded, "") == MAG_OK);
    shortened = save(loaded, &short_size);
    CHECK(shortened[31] == ' ' && shortened[32] == 0x1a);
    free(shortened);
    free(encoded);
    mag_free_image(loaded);
    mag_free_image(image);
}

/* Check every possible truncation of the fixed text, including a bare
   signature as in PS.MAG. Relative binary offsets must not change. */
static void truncated_text_fixture(unsigned bpp)
{
    MAGIMAGE *original = NULL;
    MAGIMAGE *loaded = NULL;
    MAGIMAGE *reloaded = NULL;
    MAGHEADER header;
    unsigned char *encoded;
    unsigned char *shortened;
    unsigned char *normalized;
    unsigned char expected[24];
    size_t size;
    size_t shortened_size;
    size_t normalized_size;
    size_t text_size;
    size_t k;

    CHECK(mag_create(13, 3, bpp, &original) == MAG_OK);
    CHECK(mag_set_machine_name(original, "PC98") == MAG_OK);
    CHECK(mag_set_user_name(original, "ABCDEFGHIJKLMNOPQR") == MAG_OK);
    CHECK(mag_get_header(original, &header) == MAG_OK);
    header.machine_name[4] = 0x7f;
    header.user_name[18] = 0;
    header.user_name[2] = 0;
    CHECK(mag_set_header(original, &header) == MAG_OK);
    for (k = 0; k < mag_get_pixels_size(original); k++) {
        mag_get_pixels(original)[k] = (uint8_t)(k * 73u + 13u);
    }
    encoded = save(original, &size);
    CHECK(encoded[32] == 0x1a);
    shortened = (unsigned char *)malloc(size);
    CHECK(shortened);

    for (text_size = 8; text_size <= 32; text_size++) {
        memcpy(shortened, encoded, text_size);
        memcpy(shortened + text_size, encoded + 32, size - 32);
        shortened_size = size - (32 - text_size);

        CHECK(mag_load_memory(shortened, shortened_size, &loaded) == MAG_OK);
        CHECK(mag_get_header(loaded, &header) == MAG_OK);
        memset(expected, ' ', sizeof(expected));
        memcpy(expected, encoded + 8, text_size - 8);
        CHECK(!memcmp(header.machine_name, expected, sizeof(header.machine_name)));
        CHECK(!memcmp(header.user_name, expected + 5, sizeof(header.user_name)));
        CHECK(mag_get_comment(loaded, NULL, 0) == 1);
        CHECK(mag_get_pixels_size(loaded) == mag_get_pixels_size(original));
        CHECK(!memcmp(mag_get_pixels_const(loaded), mag_get_pixels_const(original),
                      mag_get_pixels_size(original)));

        normalized = save(loaded, &normalized_size);
        if (text_size == 31) {
            CHECK(normalized[31] == 0x1a);
            CHECK(normalized_size == size - 1);
        } else {
            CHECK(normalized[32] == 0x1a);
            CHECK(normalized_size == size);
            CHECK(!memcmp(normalized + 8, expected, sizeof(expected)));
            CHECK(!memcmp(normalized + 33, encoded + 33, size - 33));
        }
        CHECK(mag_load_memory(normalized, normalized_size, &reloaded) == MAG_OK);
        same(loaded, reloaded);

        /* A short text section does not excuse a truncated binary header. */
        for (k = 0; k < 32; k++) {
            reject(shortened, text_size + 1 + k, MAG_ERR_CORRUPTED);
        }
        free(normalized);
        mag_free_image(reloaded);
        mag_free_image(loaded);
        reloaded = NULL;
        loaded = NULL;
    }
    free(shortened);
    free(encoded);
    mag_free_image(original);
}

/* Hand-built MKI stream with two block rows, two separated blocks in the
   first row, and literals split across the two pixel-size fields. */
static void maki_fixture(int version_b, unsigned extension_flags)
{
    unsigned char file[1110];
    unsigned char expected[256];
    static const unsigned char flags[] = {0x81, 0x42, 0x10, 0x08, 0x20, 0x01};
    static const unsigned char literals[] = {0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0};
    MAGIMAGE *image = NULL;
    MAGIMAGE *reloaded = NULL;
    MAGIMAGE *converted = NULL;
    MAGHEADER header;
    const MAGCOLOR *palette;
    unsigned char *encoded;
    unsigned char *bitmap;
    size_t encoded_size;
    size_t bitmap_size;
    size_t i;
    size_t distance = version_b ? 128 : 64;

    memset(file, 0, sizeof(file));
    memcpy(file, version_b ? "MAKI01B " : "MAKI01A ", 8);
    memcpy(file + 8, "PC98:Author", 11);
    file[19] = 0x1a;
    file[33] = 6;  /* Flag B size, big-endian. */
    file[35] = 3;  /* Pixel segment A size. */
    file[37] = 5;  /* Pixel segment B size. */
    file[39] = (uint8_t)extension_flags;
    file[41] = 8;  /* Start X. */
    file[43] = 3;  /* Start Y. */
    file[45] = 72; /* Exclusive end X. */
    file[47] = 11; /* Exclusive end Y. */
    for (i = 0; i < 48; i++) {
        file[48 + i] = (uint8_t)(i * 5 + 1);
    }
    file[96] = 0x81;
    file[97] = 0x80;
    memcpy(file + 1096, flags, sizeof(flags));
    memcpy(file + 1102, literals, sizeof(literals));

    /* Explicit coordinates of nonzero difference bytes, independent of
       the flag parser. XOR propagation is checked over every output byte. */
    memset(expected, 0, sizeof(expected));
    expected[0] = 0x12;
    expected[31] = 0x34;
    expected[32 + 3] = 0x56;
    expected[64 + 1] = 0x78;
    expected[96 + 2] = 0x9a;
    expected[96 + 28] = 0xbc;
    expected[128 + 2] = 0xde;
    expected[224 + 3] = 0xf0;
    for (i = distance; i < sizeof(expected); i++) {
        expected[i] ^= expected[i - distance];
    }

    CHECK(mag_load_memory(file, sizeof(file), &image) == MAG_OK);
    CHECK(mag_get_header(image, &header) == MAG_OK);
    CHECK(header.x_start == 8 && header.x_end == 71);
    CHECK(header.y_start == 3 && header.y_end == 10);
    CHECK(header.screen_mode == ((extension_flags & 1u) |
          ((extension_flags & 2u) ? MAG_MODE_8COLORS | MAG_MODE_DIGITAL : 0)));
    CHECK(!memcmp(header.machine_name, "PC98 ", sizeof(header.machine_name)));
    CHECK(!memcmp(header.user_name, "Author             ", sizeof(header.user_name)));
    CHECK(mag_get_bpp(image) == 4);
    CHECK(mag_get_pixels_size(image) == sizeof(expected));
    CHECK(mag_get_colors(image) == 16);
    CHECK(!memcmp(mag_get_pixels_const(image), expected, sizeof(expected)));
    palette = mag_get_palette_const(image);
    for (i = 0; i < 16; i++) {
        CHECK(palette[i].g == file[48 + i * 3]);
        CHECK(palette[i].r == file[49 + i * 3]);
        CHECK(palette[i].b == file[50 + i * 3]);
    }
    encoded = save(image, &encoded_size);
    CHECK(!memcmp(encoded, "MAKI02  ", 8));
    CHECK(mag_load_memory(encoded, encoded_size, &reloaded) == MAG_OK);
    same(image, reloaded);

    /* DIB stores the indices and palette, not the MAKI display flags. */
    bitmap = dib(image, &bitmap_size);
    CHECK(mag_from_dib(bitmap, bitmap_size, &converted) == MAG_OK);
    CHECK(mag_get_bpp(converted) == 4);
    CHECK(mag_get_colors(converted) == 16);
    CHECK(mag_get_pixels_size(converted) == sizeof(expected));
    CHECK(!memcmp(mag_get_pixels_const(converted), expected, sizeof(expected)));
    for (i = 0; i < 16; i++) {
        const MAGCOLOR *entry = mag_get_palette_const(converted) + i;
        CHECK(entry->g == palette[i].g);
        CHECK(entry->r == palette[i].r);
        CHECK(entry->b == palette[i].b);
    }
    free(bitmap);
    mag_free_image(converted);
    free(encoded);
    mag_free_image(reloaded);
    mag_free_image(image);

    /* Every prefix shorter than the complete file must fail safely. */
    for (i = 0; i < sizeof(file); i++) {
        int recovery_result;

        reject(file, i, 0);
        recovery_result = mag_load_memory_ex(file, i, MAG_LOAD_RECOVER, &image);
        CHECK(recovery_result != MAG_OK);
        CHECK((recovery_result == MAG_WARN_PARTIAL) == (image != NULL));
        mag_free_image(image);
    }
    CHECK(mag_load_memory_ex(file, sizeof(file) - 1, MAG_LOAD_RECOVER, &image) == MAG_WARN_PARTIAL);
    CHECK(!memcmp(mag_get_pixels_const(image), expected, 224 + 3));
    CHECK(mag_get_pixels_const(image)[224 + 3] == 0);
    mag_free_image(image);
    file[39] = 4;
    reject(file, sizeof(file), MAG_ERR_UNSUPPORTED);
    file[38] = 1;
    reject(file, sizeof(file), MAG_ERR_UNSUPPORTED);
    file[38] = 0;
    file[39] = (uint8_t)extension_flags;
    file[45] = 8;
    reject(file, sizeof(file), MAG_ERR_CORRUPTED);
    file[45] = 71;
    reject(file, sizeof(file), MAG_ERR_UNSUPPORTED);
    file[45] = 72;
    file[33] = 4;
    file[37] = 7;
    reject(file, sizeof(file), MAG_ERR_CORRUPTED);
    file[33] = 6;
    file[37] = 5;
    file[96] = 0x80; /* An unconsumed flag B pair remains. */
    reject(file, sizeof(file), MAG_ERR_CORRUPTED);
    file[96] = 0x81;
    file[98] = 0x80; /* Flag beyond the compatibility raster. */
    reject(file, sizeof(file), MAG_ERR_CORRUPTED);
    file[98] = 0;
    file[1096] = 0xf1; /* More literal bytes than available. */
    reject(file, sizeof(file), MAG_ERR_CORRUPTED);
    file[1096] = 0x01; /* Fewer literal bytes than declared. */
    reject(file, sizeof(file), MAG_ERR_CORRUPTED);
}

/* Exercise the full fixed flag A extent and a 200-line image. */
static void maki_fullscreen_fixture(unsigned height, unsigned extension_flags, int version_b)
{
    unsigned char file[1099];
    MAGIMAGE *image = NULL;
    size_t last_block = 80 * (height / 4) - 1;
    size_t i;
    size_t pixel_size = 320 * height;

    memset(file, 0, sizeof(file));
    memcpy(file, version_b ? "MAKI01B " : "MAKI01A ", 8);
    file[33] = 2;
    /* The sole literal is on the final line: in segment B at height 400. */
    file[height == 400 ? 37 : 35] = 1;
    file[39] = (uint8_t)extension_flags;
    file[44] = 2;
    file[45] = 128;
    file[46] = (uint8_t)(height >> 8);
    file[47] = (uint8_t)height;
    file[96 + last_block / 8] = (uint8_t)(0x80u >> (last_block & 7));
    file[1097] = 1;
    file[1098] = 0xab;

    CHECK(mag_load_memory(file, sizeof(file), &image) == MAG_OK);
    CHECK(mag_get_width(image) == 640);
    CHECK(mag_get_height(image) == height);
    CHECK(mag_get_pixels_size(image) == pixel_size);
    CHECK(mag_get_screen_mode(image) == ((extension_flags & 1u) |
          ((extension_flags & 2u) ? MAG_MODE_8COLORS | MAG_MODE_DIGITAL : 0)));
    CHECK(mag_get_bpp(image) == 4);
    CHECK(mag_get_colors(image) == 16);
    for (i = 0; i < pixel_size - 1; i++) {
        CHECK(mag_get_pixels_const(image)[i] == 0);
    }
    CHECK(mag_get_pixels_const(image)[pixel_size - 1] == 0xab);
    mag_free_image(image);

    if (height == 400) {
        /* Correct total size but an incorrect A/B boundary. */
        file[35] = 1;
        file[37] = 0;
        reject(file, sizeof(file), MAG_ERR_CORRUPTED);
    }
}

/* Recovery is opt-in and never writes a partial compression word. */
static void recovery_fixture(unsigned int bpp)
{
    MAGIMAGE *image = NULL;
    MAGIMAGE *loaded = NULL;
    MAGIMAGE *reloaded = NULL;
    unsigned char *file;
    unsigned char *encoded;
    unsigned char *pixels;
    size_t size;
    size_t encoded_size;
    size_t i;
    int result;

    CHECK(mag_create(8, 2, bpp, &image) == MAG_OK);
    pixels = mag_get_pixels(image);
    for (i = 0; i < mag_get_pixels_size(image); i++) {
        pixels[i] = (unsigned char)(i + 1);
    }
    file = save(image, &size);
    CHECK(mag_load_memory_ex(file, size, MAG_LOAD_RECOVER, &loaded) == MAG_OK);
    same(image, loaded);
    mag_free_image(loaded);
    CHECK(mag_load_memory_ex(file, size, 2u, &loaded) == MAG_ERR_ARGUMENT);
    CHECK(!loaded);
    CHECK(mag_load_memory(file, size - 1, &loaded) == MAG_ERR_CORRUPTED);
    CHECK(!loaded);
    CHECK(mag_load_memory_ex(file, size - 1, MAG_LOAD_RECOVER, &loaded) == MAG_WARN_PARTIAL);
    CHECK(loaded);
    i = mag_get_pixels_size(image) - 2;
    CHECK(!memcmp(mag_get_pixels_const(loaded), pixels, i));
    CHECK(mag_get_pixels_const(loaded)[i] == 0);
    CHECK(mag_get_pixels_const(loaded)[i + 1] == 0);
    encoded = save(loaded, &encoded_size);
    CHECK(mag_load_memory(encoded, encoded_size, &reloaded) == MAG_OK);
    same(loaded, reloaded);
    free(encoded);
    mag_free_image(reloaded);
    mag_free_image(loaded);

    /* Test every truncation boundary, including headers, flags and literals. */
    for (i = 0; i < size; i++) {
        result = mag_load_memory_ex(file, i, MAG_LOAD_RECOVER, &loaded);
        CHECK(result != MAG_OK);
        CHECK((result == MAG_WARN_PARTIAL) == (loaded != NULL));
        mag_free_image(loaded);
    }
    /* A noncanonical trailing region remains unsupported. */
    encoded = (unsigned char *)malloc(size + 1);
    CHECK(encoded);
    memcpy(encoded, file, size);
    encoded[size] = 1;
    CHECK(mag_load_memory_ex(encoded, size + 1, MAG_LOAD_RECOVER, &loaded) == MAG_ERR_UNSUPPORTED);
    CHECK(!loaded);
    free(encoded);
    free(file);
    mag_free_image(image);
}

/* A valid-sized stream with an unused flag B byte is corrupt, not unsupported. */
static void recovery_flag_fixture(void)
{
    unsigned char file[33 + 80 + 2 + 2 + 4];
    unsigned char *header = file + 33;
    MAGIMAGE *image = NULL;

    memset(file, 0, sizeof(file));
    memcpy(file, "MAKI02  ", 8);
    memset(file + 8, ' ', 24);
    file[32] = 0x1a;
    put16(header + 8, 7);
    put32(header + 12, 80);
    put32(header + 16, 82);
    put32(header + 20, 2);
    put32(header + 24, 84);
    put32(header + 28, 4);
    header[84] = 0x12;
    header[85] = 0x34;
    header[86] = 0x56;
    header[87] = 0x78;
    CHECK(mag_load_memory(file, sizeof(file), &image) == MAG_ERR_CORRUPTED);
    CHECK(!image);
    CHECK(mag_load_memory_ex(file, sizeof(file), MAG_LOAD_RECOVER, &image) == MAG_WARN_PARTIAL);
    CHECK(!memcmp(mag_get_pixels_const(image), header + 84, 4));
    mag_free_image(image);

    /* A reference to the left of the first word is never recovered. */
    header[80] = 0x80;
    header[82] = 0x10;
    CHECK(mag_load_memory_ex(file, sizeof(file), MAG_LOAD_RECOVER, &image) == MAG_ERR_CORRUPTED);
    CHECK(!image);
}

/* Four groups per row; only the final partial flag byte is damaged.
   Several masks consume the same stream, but only one reproduces all rows. */
static void repair_tail_fixture(unsigned int bpp)
{
    unsigned char file[33 + 800 + 2 + 2 + 44];
    unsigned char expected[48];
    unsigned char *header = file + 33;
    size_t a = 32 + (1u << bpp) * 3;
    size_t b = a + 2;
    size_t p = b + 2;
    size_t size = 33 + p + 44;
    unsigned int group;
    unsigned char value;
    MAGIMAGE *image = NULL;

    memset(file, 0, sizeof(file));
    memcpy(file, "MAKI02  ", 8);
    memset(file + 8, ' ', 24);
    file[32] = 0x1a;
    header[3] = bpp == 8 ? MAG_MODE_256COLORS : 0;
    put16(header + 8, 128 / bpp - 1);
    put16(header + 10, 2);
    put32(header + 12, (unsigned long)a);
    put32(header + 16, (unsigned long)b);
    put32(header + 20, 1);
    put32(header + 24, (unsigned long)p);
    put32(header + 28, 44);
    for (group = 1; group <= 4; group++) {
        memset(header + 32 + group * 3, group * 50, 3);
        value = (unsigned char)(bpp == 4 ? group * 17 : group);
        memset(expected + (group - 1) * 4, value, 4);
    }
    memcpy(expected + 16, expected, 16);
    memcpy(expected + 32, expected, 16);
    memcpy(header + p, expected, 32);
    memcpy(header + p + 32, expected, 4);
    memcpy(header + p + 36, expected + 8, 8);
    header[b] = 0x44;
    header[a + 1] = 0x40;
    CHECK(mag_load_memory_ex(file, size, MAG_LOAD_RECOVER, &image) == MAG_OK);
    CHECK(!memcmp(mag_get_pixels_const(image), expected, sizeof(expected)));
    mag_free_image(image);

    header[a + 1] = 0;
    CHECK(mag_load_memory(file, size, &image) == MAG_ERR_CORRUPTED && !image);
    CHECK(mag_load_memory_ex(file, size, MAG_LOAD_RECOVER, &image) == MAG_WARN_PARTIAL);
    CHECK(!memcmp(mag_get_pixels_const(image), expected, sizeof(expected)));
    mag_free_image(image);

    /* The same stream with a counted alignment byte also needs repair. */
    put32(header + 20, 2);
    CHECK(mag_load_memory_ex(file, size, MAG_LOAD_RECOVER, &image) == MAG_WARN_PARTIAL);
    CHECK(!memcmp(mag_get_pixels_const(image), expected, sizeof(expected)));
    mag_free_image(image);

    /* Truncation must not trigger the inference based on complete regions. */
    CHECK(mag_load_memory_ex(file, size - 1, MAG_LOAD_RECOVER, &image) == MAG_WARN_PARTIAL);
    CHECK(!memcmp(mag_get_pixels_const(image), expected, 32));
    mag_free_image(image);
}

/* A missing bit can look like one alignment byte. Check both too few
   and too many literals, plus the genuinely padded, undamaged case. */
static void repair_tail_padding_fixture(unsigned int bpp)
{
    unsigned char file[33 + 804 + 20];
    unsigned char expected[36];
    unsigned char *header = file + 33;
    MAGIMAGE *image = NULL;
    size_t a = 32 + (1u << bpp) * 3;
    size_t b = a + 2;
    size_t p = b + 2;
    size_t y;
    size_t literal_size;
    size_t file_size;
    unsigned int variant;

    memset(file, 0, sizeof(file));
    memcpy(file, "MAKI02  ", 8);
    memset(file + 8, ' ', 24);
    file[32] = 0x1a;
    header[3] = bpp == 8 ? MAG_MODE_256COLORS : 0;
    put16(header + 8, 32 / bpp - 1);
    put16(header + 10, 8);
    put32(header + 12, (uint32_t)a);
    put32(header + 16, (uint32_t)b);
    put32(header + 20, 2);
    put32(header + 24, (uint32_t)p);
    header[a] = 0x80;
    header[b] = 0x01;

    for (y = 0; y < 8; y++) {
        header[p + y * 2] = (unsigned char)(y + 1);
        header[p + y * 2 + 1] = (unsigned char)(y + 17);
        memcpy(expected + y * 4, header + p + y * 2, 2);
        memcpy(expected + y * 4 + 2, header + p + y * 2, 2);
    }

    for (variant = 0; variant < 3; variant++) {
        header[a + 1] = variant == 2 ? 0 : 0x80;
        if (variant == 0) {
            /* 01 XOR 45 = 44: both words reference the previous row. */
            header[b + 1] = 0x45;
            literal_size = 16;
            memcpy(expected + 32, expected + 28, 4);
        } else if (variant == 1) {
            /* 01 XOR 01 = 00: both words are literals. */
            header[b + 1] = 0x01;
            literal_size = 20;
            memset(header + p + 16, 0x23, 4);
            memcpy(expected + 32, header + p + 16, 4);
        } else {
            /* A nonzero padding byte is permitted; do not infer a flag. */
            header[b + 1] = 0x45;
            literal_size = 18;
            memset(header + p + 16, 0x34, 2);
            memset(expected + 32, 0x34, 4);
        }
        put32(header + 28, (uint32_t)literal_size);
        file_size = 33 + p + literal_size;
        CHECK(mag_load_memory_ex(file, file_size, MAG_LOAD_RECOVER, &image) == MAG_OK);
        CHECK(!memcmp(mag_get_pixels_const(image), expected, sizeof(expected)));
        mag_free_image(image);

        if (variant != 2) {
            header[a + 1] = 0;
            CHECK(mag_load_memory(file, file_size, &image) == MAG_ERR_CORRUPTED && !image);
            CHECK(mag_load_memory_ex(file, file_size, MAG_LOAD_RECOVER, &image) == MAG_WARN_PARTIAL);
            CHECK(!memcmp(mag_get_pixels_const(image), expected, sizeof(expected)));
            mag_free_image(image);
        }
    }
}

/* A tail spanning scanlines must use the candidate's own previous-row flags. */
static void repair_tail_cross_row_fixture(void)
{
    unsigned char file[33 + 80 + 2 + 2 + 32];
    unsigned char *header = file + 33;
    unsigned char expected[44];
    MAGIMAGE *image = NULL;
    unsigned int y;

    memset(file, 0, sizeof(file));
    memcpy(file, "MAKI02  ", 8);
    memset(file + 8, ' ', 24);
    file[32] = 0x1a;
    put16(header + 8, 7);
    put16(header + 10, 10);
    put32(header + 12, 80);
    put32(header + 16, 82);
    put32(header + 20, 1);
    put32(header + 24, 84);
    put32(header + 28, 32);
    header[82] = 0x44;
    for (y = 0; y < 8; y++) {
        memset(expected + y * 4, y * 17, 4);
    }
    memset(expected + 32, 0x77, 12);
    memcpy(header + 84, expected, 32);
    CHECK(mag_load_memory(file, sizeof(file), &image) == MAG_ERR_CORRUPTED && !image);
    CHECK(mag_load_memory_ex(file, sizeof(file), MAG_LOAD_RECOVER, &image) == MAG_WARN_PARTIAL);
    CHECK(!memcmp(mag_get_pixels_const(image), expected, sizeof(expected)));
    mag_free_image(image);
}

/* Verify resource limits, coordinate arithmetic and hostile size fields. */
static void security_fixture(void)
{
    MAGIMAGE *image = NULL;
    MAGIMAGE *loaded = NULL;
    unsigned char *encoded;
    unsigned char *header;
    unsigned char *bitmap;
    size_t size;
    size_t dib_size;
    unsigned int offset;
    unsigned int j;
    uint32_t original;
    static const unsigned int fields[] = {12, 16, 20, 24, 28};

    CHECK(mag_create(1, 1, 8, &image) == MAG_OK);
    CHECK(mag_set_position(image, 65535u, 65535u) == MAG_OK);
    CHECK(mag_get_stride(image) == 4 && mag_get_pixel_offset(image) == 3);
    mag_get_pixels(image)[3] = 0x52;
    encoded = save(image, &size);
    CHECK(mag_load_memory(encoded, size, &loaded) == MAG_OK);
    same(image, loaded);
    mag_free_image(loaded);
    loaded = NULL;
    header = encoded + 33;
    for (j = 0; j < sizeof(fields) / sizeof(fields[0]); j++) {
        offset = fields[j];
        original = (uint32_t)header[offset] | ((uint32_t)header[offset + 1] << 8) |
                   ((uint32_t)header[offset + 2] << 16) | ((uint32_t)header[offset + 3] << 24);
        put32(header + offset, 0xffffffffu);
        reject(encoded, size, MAG_ERR_CORRUPTED);
        put32(header + offset, original);
    }
    /* A set flag A bit cannot be satisfied by an empty flag B region. */
    free(encoded);
    mag_free_image(image);
    image = NULL;
    CHECK(mag_create(4, 1, 8, &image) == MAG_OK);
    mag_get_pixels(image)[0] = 0x12;
    mag_get_pixels(image)[1] = 0x34;
    mag_get_pixels(image)[2] = 0x56;
    mag_get_pixels(image)[3] = 0x78;
    encoded = save(image, &size);
    header = encoded + 33;
    header[32 + 768] = 0x80;
    reject(encoded, size, MAG_ERR_CORRUPTED);
    free(encoded);

    bitmap = dib(image, &dib_size);
    put32(bitmap + 4, 0x7fffffffu);
    CHECK(mag_from_dib(bitmap, dib_size, &loaded) == MAG_ERR_LIMIT && !loaded);
    put32(bitmap + 4, 4);
    put32(bitmap + 20, 0xffffffffu);
    CHECK(mag_from_dib(bitmap, dib_size, &loaded) == MAG_ERR_CORRUPTED && !loaded);
    put32(bitmap + 20, 4);
    put32(bitmap + 32, 0xffffffffu);
    CHECK(mag_from_dib(bitmap, dib_size, &loaded) == MAG_ERR_CORRUPTED && !loaded);
    free(bitmap);
    mag_free_image(image);
}

int main(int argc, char **argv)
{
    MAGIMAGE *i = NULL;
    size_t n = 1;
    int arg;
    int version_b;
    unsigned extension_flags;

    CHECK(mag_create(4096, 4096, 8, &i) == MAG_ERR_LIMIT && !i);
    CHECK(mag_create(0, 1, 4, &i) == MAG_ERR_ARGUMENT);
    CHECK(mag_get_width(NULL) == 0);
    CHECK(mag_save_memory(NULL, NULL, 0, &n) == MAG_ERR_ARGUMENT && n == 0);
    reference_fixture(4);
    reference_fixture(8);
    roundtrip(4);
    roundtrip(8);
    partial_palette();
    security_fixture();
    recovery_fixture(4);
    recovery_fixture(8);
    recovery_flag_fixture();
    repair_tail_fixture(4);
    repair_tail_fixture(8);
    repair_tail_cross_row_fixture();
    repair_tail_padding_fixture(4);
    repair_tail_padding_fixture(8);
    performance();
    file_path_fixture();
#ifdef _WIN32
    wide_file_path_fixture();
#endif
    short_text_fixture();
    header_text_fixture();
    truncated_text_fixture(4);
    truncated_text_fixture(8);
    for (version_b = 0; version_b <= 1; version_b++) {
        for (extension_flags = 0; extension_flags <= 3; extension_flags++) {
            maki_fixture(version_b, extension_flags);
            maki_fullscreen_fixture(200, extension_flags, version_b);
            maki_fullscreen_fixture(400, extension_flags, version_b);
        }
    }
    for (arg = 1; arg < argc; arg++) {
        test_external_file(argv[arg]);
    }
    puts("All tests passed");
    return 0;
}

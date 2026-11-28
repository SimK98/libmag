#include "mag.h"
#include <stdlib.h>
#include <string.h>

static void compare_images(const MAGIMAGE *a, const MAGIMAGE *b)
{
    MAGHEADER ha;
    MAGHEADER hb;
    size_t size_a;
    size_t size_b;
    const void *comment_a;
    const void *comment_b;
    unsigned int color;
    const MAGCOLOR *pa;
    const MAGCOLOR *pb;

    if (mag_get_header(a, &ha) != MAG_OK || mag_get_header(b, &hb) != MAG_OK) {
        abort();
    }
    if (memcmp(ha.machine_name, hb.machine_name, sizeof(ha.machine_name)) ||
        memcmp(ha.user_name, hb.user_name, sizeof(ha.user_name)) ||
        ha.machine_code != hb.machine_code ||
        ha.machine_flags != hb.machine_flags || ha.screen_mode != hb.screen_mode ||
        ha.x_start != hb.x_start || ha.y_start != hb.y_start ||
        ha.x_end != hb.x_end || ha.y_end != hb.y_end) {
        abort();
    }
    if (mag_get_pixels_size(a) != mag_get_pixels_size(b) ||
        memcmp(mag_get_pixels_const(a), mag_get_pixels_const(b), mag_get_pixels_size(a))) {
        abort();
    }
    pa = mag_get_palette_const(a);
    pb = mag_get_palette_const(b);
    for (color = 0; color < mag_get_colors(a); color++) {
        if (pa[color].r != pb[color].r || pa[color].g != pb[color].g ||
            pa[color].b != pb[color].b) {
            abort();
        }
    }
    comment_a = mag_get_comment_raw(a, &size_a);
    comment_b = mag_get_comment_raw(b, &size_b);
    if (size_a != size_b || (size_a && memcmp(comment_a, comment_b, size_a))) {
        abort();
    }
}

/* Verify the normalized DIB, not MAG-only metadata or off-screen pixels. */
static void verify_dib(const MAGIMAGE *image)
{
    MAGIMAGE *reloaded = NULL;
    void *dib;
    void *roundtrip;
    size_t required;
    size_t actual;
    int result;

    if (mag_to_dib(image, NULL, 0, &required) != MAG_OK) {
        abort();
    }
    dib = malloc(required);
    if (!dib) {
        return;
    }
    if (mag_to_dib(image, dib, required, &actual) != MAG_OK || actual != required) {
        abort();
    }
    result = mag_from_dib(dib, actual, &reloaded);
    if (result == MAG_ERR_MEMORY) {
        if (reloaded) {
            abort();
        }
        free(dib);
        return;
    }
    if (result != MAG_OK || !reloaded) {
        abort();
    }
    if (mag_to_dib(reloaded, NULL, 0, &actual) != MAG_OK || actual != required) {
        abort();
    }
    roundtrip = malloc(required);
    if (roundtrip) {
        if (mag_to_dib(reloaded, roundtrip, required, &actual) != MAG_OK ||
            actual != required || memcmp(dib, roundtrip, required)) {
            abort();
        }
        free(roundtrip);
    }
    mag_free_image(reloaded);
    free(dib);
}

static void verify_mag(const MAGIMAGE *image)
{
    MAGIMAGE *reloaded = NULL;
    void *encoded;
    size_t required;
    size_t actual;
    int result;

    result = mag_save_memory(image, NULL, 0, &required);
    if (result == MAG_ERR_MEMORY) {
        return;
    }
    if (result != MAG_OK) {
        abort();
    }
    encoded = malloc(required);
    if (!encoded) {
        return;
    }
    result = mag_save_memory(image, encoded, required, &actual);
    if (result != MAG_ERR_MEMORY) {
        if (result != MAG_OK || actual != required) {
            abort();
        }
        result = mag_load_memory(encoded, actual, &reloaded);
        if (result != MAG_ERR_MEMORY) {
            if (result != MAG_OK || !reloaded) {
                abort();
            }
            compare_images(image, reloaded);
        } else if (reloaded) {
            abort();
        }
        mag_free_image(reloaded);
    }
    free(encoded);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    MAGIMAGE *image = NULL;
    int result;

    result = mag_load_memory_ex(data, size, MAG_LOAD_RECOVER, &image);
    if ((result == MAG_OK || result == MAG_WARN_PARTIAL) != (image != NULL)) {
        abort();
    }
    /* A recovered image has the same API contract as a normal image. */
    if (image) {
        verify_mag(image);
        verify_dib(image);
    }
    mag_free_image(image);
    image = NULL;

    result = mag_load_memory(data, size, &image);
    if (result != MAG_OK) {
        if (image) {
            abort();
        }
        result = mag_from_dib(data, size, &image);
    }
    if (result != MAG_OK) {
        if (image) {
            abort();
        }
        return 0;
    }
    if (!image) {
        abort();
    }
    verify_mag(image);
    verify_dib(image);
    mag_free_image(image);
    return 0;
}

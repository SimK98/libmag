/* Read image information without converting the palette or the pixels. */
#include "sample_path.h"

int SAMPLE_MAIN(int argc, SAMPLE_PATH **argv)
{
    MAGIMAGE *image = NULL;
    MAGHEADER header;
    int result;

    if (argc != 2) {
        fprintf(stderr, "Usage: maginfo input.mag\n");
        return 1;
    }
    result = sample_load(argv[1], &image);
    if (result != MAG_OK) {
        fprintf(stderr, "%s\n", mag_strerror(result));
        return 1;
    }
    result = mag_get_header(image, &header);
    if (result != MAG_OK) {
        mag_free_image(image);
        return 1;
    }
    printf("Image: %u x %u, %u bpp\n",
           (unsigned)mag_get_width(image),
           (unsigned)mag_get_height(image),
           mag_get_bpp(image));
    printf("Palette: %u entries\n", mag_get_colors(image));
    printf("Rectangle: (%u, %u) - (%u, %u)\n",
           (unsigned)header.x_start, (unsigned)header.y_start,
           (unsigned)header.x_end, (unsigned)header.y_end);
    printf("Machine: %02X, flags: %02X, screen mode: %02X\n",
           (unsigned)header.machine_code, (unsigned)header.machine_flags,
           (unsigned)header.screen_mode);
    printf("Stride: %lu bytes, left padding: %u pixels\n",
           (unsigned long)mag_get_stride(image), mag_get_pixel_offset(image));
    printf("Pixel aspect (horizontal:vertical): %s\n",
           (header.screen_mode & MAG_MODE_200LINES) ? "1:2" : "1:1");
    /* Text metadata can contain legacy encodings and control bytes. */
    mag_free_image(image);
    return 0;
}

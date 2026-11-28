/* Convert MAG or MKI to an indexed BMP using the packed DIB API. */
#include "sample_path.h"
#include <stdlib.h>
#include <string.h>

static void write_le32(unsigned char *p, uint32_t value)
{
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

static int save_bmp(const SAMPLE_PATH *path, const MAGIMAGE *image)
{
    unsigned char file_header[14] = { 'B', 'M' };
    unsigned char *dib;
    size_t size;
    FILE *file;
    int result;

    /* The library supplies the DIB header, palette and bottom-up pixels. */
    result = mag_to_dib(image, NULL, 0, &size);
    if (result != MAG_OK) {
        return result;
    }
    dib = (unsigned char *)malloc(size);
    if (!dib) {
        return MAG_ERR_MEMORY;
    }
    result = mag_to_dib(image, dib, size, &size);
    if (result != MAG_OK) {
        free(dib);
        return result;
    }

    /* BITMAPFILEHEADER is 14 bytes on disk, independent of C struct padding. */
    write_le32(file_header + 2, (uint32_t)(sizeof(file_header) + size));
    write_le32(file_header + 10, 14u + 40u + mag_get_colors(image) * 4u);

    file = sample_open_output(path);
    if (!file) {
        free(dib);
        return MAG_ERR_OPEN;
    }
    if (fwrite(file_header, 1, sizeof(file_header), file) != sizeof(file_header) ||
        fwrite(dib, 1, size, file) != size) {
        result = MAG_ERR_WRITE;
    }
    if (fclose(file) != 0) {
        result = MAG_ERR_WRITE;
    }
    free(dib);
    return result;
}

int SAMPLE_MAIN(int argc, SAMPLE_PATH **argv)
{
    MAGIMAGE *image = NULL;
    int result;
    unsigned int flags = 0;
    int input = 1;

    if (argc == 4) {
#ifdef _WIN32
        if (wcscmp(argv[1], L"--recover") == 0) {
#else
        if (strcmp(argv[1], "--recover") == 0) {
#endif
            flags = MAG_LOAD_RECOVER;
            input = 2;
        }
    }
    if (argc != input + 2) {
        fprintf(stderr, "Usage: mag2bmp [--recover] input.mag output.bmp\n");
        return 1;
    }
    result = sample_load_ex(argv[input], flags, &image);
    if (result == MAG_WARN_PARTIAL) {
        fprintf(stderr, "Warning: %s\n", mag_strerror(result));
        result = MAG_OK;
    }
    if (result == MAG_OK) {
        result = save_bmp(argv[input + 1], image);
    }
    mag_free_image(image);
    if (result != MAG_OK) {
        fprintf(stderr, "%s\n", mag_strerror(result));
        return 1;
    }
    return 0;
}

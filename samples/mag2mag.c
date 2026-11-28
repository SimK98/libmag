/* Recompress a MAG file or convert an old MAKI file to MAG. */
#include "sample_path.h"

int SAMPLE_MAIN(int argc, SAMPLE_PATH **argv)
{
    MAGIMAGE *image = NULL;
    int result;

    if (argc != 3) {
        fprintf(stderr, "Usage: mag2mag input.mki output.mag\n");
        return 1;
    }
    result = sample_load(argv[1], &image);
    if (result == MAG_OK) {
        result = sample_save(argv[2], image);
    }
    mag_free_image(image);
    if (result != MAG_OK) {
        fprintf(stderr, "%s\n", mag_strerror(result));
        return 1;
    }
    return 0;
}

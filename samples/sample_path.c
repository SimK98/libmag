#include "sample_path.h"

int sample_load(const SAMPLE_PATH *path, MAGIMAGE **image)
{
#ifdef _WIN32
    return mag_load_w(path, image);
#else
    return mag_load(path, image);
#endif
}

int sample_load_ex(const SAMPLE_PATH *path, unsigned int flags, MAGIMAGE **image)
{
#ifdef _WIN32
    return mag_load_ex_w(path, flags, image);
#else
    return mag_load_ex(path, flags, image);
#endif
}

int sample_save(const SAMPLE_PATH *path, const MAGIMAGE *image)
{
#ifdef _WIN32
    return mag_save_w(path, image);
#else
    return mag_save(path, image);
#endif
}

FILE *sample_open_output(const SAMPLE_PATH *path)
{
#ifdef _WIN32
    return _wfopen(path, L"wb");
#else
    return fopen(path, "wb");
#endif
}

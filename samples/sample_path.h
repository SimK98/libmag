#ifndef SAMPLE_PATH_H
#define SAMPLE_PATH_H

#include "../mag.h"
#include <stdio.h>

#ifdef _WIN32
#include <wchar.h>
typedef wchar_t SAMPLE_PATH;
#define SAMPLE_MAIN wmain
#else
typedef char SAMPLE_PATH;
#define SAMPLE_MAIN main
#endif

/* Use native narrow paths or Windows UTF-16 paths. */
int sample_load(const SAMPLE_PATH *path, MAGIMAGE **image);
int sample_load_ex(const SAMPLE_PATH *path, unsigned int flags, MAGIMAGE **image);
int sample_save(const SAMPLE_PATH *path, const MAGIMAGE *image);
FILE *sample_open_output(const SAMPLE_PATH *path);

#endif

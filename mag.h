#ifndef LIBMAG_H
#define LIBMAG_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) && defined(LIBMAG_EXPORTS)
#define MAG_API __declspec(dllexport)
#elif defined(_WIN32) && defined(LIBMAG_IMPORTS)
#define MAG_API __declspec(dllimport)
#else
#define MAG_API
#endif

#ifdef _WIN32
#define MAG_CALL __cdecl
#else
#define MAG_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define LIBMAG_VERSION_MAJOR  0
#define LIBMAG_VERSION_MINOR  1
#define LIBMAG_VERSION_PATCH  0
#define LIBMAG_VERSION_STRING "0.1.0"

#define MAG_MODE_200LINES  0x01u
#define MAG_MODE_8COLORS   0x02u
#define MAG_MODE_DIGITAL   0x04u
#define MAG_MODE_256COLORS 0x80u

#define MAG_MAX_WIDTH        4096u
#define MAG_MAX_HEIGHT       4096u
#define MAG_MAX_PIXELS       4194304u
#define MAG_MAX_FILE_SIZE    (16u * 1024u * 1024u)
#define MAG_MAX_COMMENT_SIZE (64u * 1024u)

enum {
    MAG_OK = 0,
    MAG_WARN_PARTIAL = 1,
    MAG_ERR_ARGUMENT = -1,
    MAG_ERR_OPEN = -2,
    MAG_ERR_READ = -3,
    MAG_ERR_WRITE = -4,
    MAG_ERR_FORMAT = -5,
    MAG_ERR_UNSUPPORTED = -6,
    MAG_ERR_CORRUPTED = -7,
    MAG_ERR_MEMORY = -8,
    MAG_ERR_LIMIT = -9,
    MAG_ERR_BUFFER_TOO_SMALL = -10
};

#define MAG_LOAD_RECOVER 0x01u

typedef struct MAGIMAGE MAGIMAGE;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} MAGCOLOR;

typedef struct {
    /* Fixed-length text fields, including the original separator bytes.
       These arrays are not NUL-terminated. */
    char machine_name[5];
    char user_name[19];


    uint8_t machine_code;
    uint8_t machine_flags;
    uint8_t screen_mode;
    uint16_t x_start;
    uint16_t y_start;
    uint16_t x_end;
    uint16_t y_end;
} MAGHEADER;

/* File and memory I/O.
   Narrow filenames follow fopen; Windows wide filenames follow _wfopen.
   A NULL output buffer with zero capacity queries the exact required size.
   Output buffers are owned and released by the caller. */
MAG_API int MAG_CALL mag_load(const char *filename, MAGIMAGE **image);
MAG_API int MAG_CALL mag_save(const char *filename, const MAGIMAGE *image);
/* Opt-in recovery: MAG_WARN_PARTIAL returns an owned, possibly damaged image.
   Unwritten pixels remain index 0. Negative results always return NULL.
   Unknown flags, unsupported formats and unsafe headers are not recovered. */
MAG_API int MAG_CALL mag_load_ex(const char *filename, unsigned int flags, MAGIMAGE **image);
#ifdef _WIN32
MAG_API int MAG_CALL mag_load_w(const wchar_t *filename, MAGIMAGE **image);
MAG_API int MAG_CALL mag_load_ex_w(const wchar_t *filename, unsigned int flags, MAGIMAGE **image);
MAG_API int MAG_CALL mag_save_w(const wchar_t *filename, const MAGIMAGE *image);
#endif
MAG_API int MAG_CALL mag_load_memory_ex(const void *data, size_t size,
                                       unsigned int flags, MAGIMAGE **image);
MAG_API int MAG_CALL mag_load_memory(const void *data, size_t size, MAGIMAGE **image);
MAG_API int MAG_CALL mag_save_memory(const MAGIMAGE *image,
                                     void *buffer,
                                     size_t buffer_size,
                                     size_t *written);

/* Image lifetime. Release successfully returned images with mag_free_image. */
MAG_API int MAG_CALL mag_create(uint32_t width,
                                uint32_t height,
                                unsigned int bpp,
                                MAGIMAGE **image);
MAG_API void MAG_CALL mag_free_image(MAGIMAGE *image);

/* Image information */
MAG_API uint32_t MAG_CALL mag_get_width(const MAGIMAGE *image);
MAG_API uint32_t MAG_CALL mag_get_height(const MAGIMAGE *image);
MAG_API unsigned int MAG_CALL mag_get_bpp(const MAGIMAGE *image);
MAG_API unsigned int MAG_CALL mag_get_colors(const MAGIMAGE *image);
MAG_API uint16_t MAG_CALL mag_get_x(const MAGIMAGE *image);
MAG_API uint16_t MAG_CALL mag_get_y(const MAGIMAGE *image);
MAG_API size_t MAG_CALL mag_get_stride(const MAGIMAGE *image);
MAG_API size_t MAG_CALL mag_get_pixels_size(const MAGIMAGE *image);
MAG_API unsigned int MAG_CALL mag_get_pixel_offset(const MAGIMAGE *image);

/* MAG-specific information */
MAG_API uint8_t MAG_CALL mag_get_machine_code(const MAGIMAGE *image);
MAG_API uint8_t MAG_CALL mag_get_machine_flags(const MAGIMAGE *image);
MAG_API uint8_t MAG_CALL mag_get_screen_mode(const MAGIMAGE *image);
MAG_API int MAG_CALL mag_set_machine_code(MAGIMAGE *image, uint8_t code);
MAG_API int MAG_CALL mag_set_machine_flags(MAGIMAGE *image, uint8_t flags);
MAG_API int MAG_CALL mag_set_screen_mode(MAGIMAGE *image, uint8_t mode);
MAG_API int MAG_CALL mag_set_position(MAGIMAGE *image, uint16_t x, uint16_t y);

/* Text metadata. Fixed-length getters require 6 and 20 bytes,
   respectively, including the terminating NUL. */
MAG_API size_t MAG_CALL mag_get_machine_name(const MAGIMAGE *image, char *buffer, size_t size);
MAG_API size_t MAG_CALL mag_get_user_name(const MAGIMAGE *image, char *buffer, size_t size);
MAG_API size_t MAG_CALL mag_get_comment(const MAGIMAGE *image, char *buffer, size_t size);
MAG_API int MAG_CALL mag_set_machine_name(MAGIMAGE *image, const char *name);
MAG_API int MAG_CALL mag_set_user_name(MAGIMAGE *image, const char *name);
MAG_API int MAG_CALL mag_set_comment(MAGIMAGE *image, const char *comment);

/* Borrowed arrays. Do not free these pointers.
   Reacquire them after changing image metadata or geometry. */
MAG_API uint8_t *MAG_CALL mag_get_pixels(MAGIMAGE *image);
MAG_API const uint8_t *MAG_CALL mag_get_pixels_const(const MAGIMAGE *image);
MAG_API MAGCOLOR *MAG_CALL mag_get_palette(MAGIMAGE *image);
MAG_API const MAGCOLOR *MAG_CALL mag_get_palette_const(const MAGIMAGE *image);

/* Advanced metadata. MAGHEADER is a field-wise copy, not an on-disk struct. */
MAG_API int MAG_CALL mag_get_header(const MAGIMAGE *image, MAGHEADER *header);
MAG_API int MAG_CALL mag_set_header(MAGIMAGE *image, const MAGHEADER *header);
MAG_API const void *MAG_CALL mag_get_comment_raw(const MAGIMAGE *image, size_t *size);
MAG_API int MAG_CALL mag_set_comment_raw(MAGIMAGE *image, const void *data, size_t size);

/* Packed DIB conversion */
MAG_API int MAG_CALL mag_to_dib(const MAGIMAGE *image,
                                void *buffer,
                                size_t buffer_size,
                                size_t *written);
MAG_API int MAG_CALL mag_from_dib(const void *dib, size_t dib_size, MAGIMAGE **image);

/* Error information */
MAG_API const char *MAG_CALL mag_strerror(int error);

#ifdef __cplusplus
}
#endif
#endif /* LIBMAG_H */

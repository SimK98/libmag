#include "mag.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <wchar.h>
#endif

/* Geometry is derived from the header; pixels include alignment padding. */
struct MAGIMAGE {
    MAGHEADER header;
    MAGCOLOR palette[256];
    uint8_t *pixels;
    uint8_t *comment;
    size_t comment_size;
    /* Some files omit the final space when there is no comment. */
    int short_text_header;
};

typedef struct {
    size_t width;
    size_t height;
    size_t stride;
    size_t bytes;
    size_t offset;
    unsigned bpp;
    unsigned colors;
} Layout;

/* Back-reference distances, measured in 16-bit words horizontally. */
static const uint8_t dx[16] = {0, 1, 2, 4, 0, 1, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0};
static const uint8_t dy[16] = {0, 0, 0, 0, 1, 1, 2, 2, 2, 4, 4, 4, 8, 8, 8, 16};
/* Recommended MAGBIBLE search order. */
static const uint8_t order[15] = {1, 4, 5, 6, 7, 9, 10, 2, 8, 11, 12, 13, 14, 3, 15};

/* Explicit byte order; no unaligned integer accesses. */
static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((unsigned)p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t read_be16(const uint8_t *p)
{
    return (uint16_t)(((unsigned)p[0] << 8) | p[1]);
}

/* Count only meaningful bits, excluding alignment padding. */
static size_t count_set_bits(const uint8_t *data, size_t bit_count)
{
    size_t bit;
    size_t count = 0;

    for (bit = 0; bit < bit_count; bit++) {
        if (data[bit / 8] & (0x80u >> (bit & 7))) {
            count++;
        }
    }
    return count;
}

static void write_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void write_le32(uint8_t *p, uint32_t v)
{
    write_le16(p, (uint16_t)v);
    write_le16(p + 2, (uint16_t)(v >> 16));
}

static size_t align_even(size_t n)
{
    return n + (n & 1u);
}

/* Number of physically present bytes within a declared file region. */
static size_t available_bytes(size_t size, size_t offset, size_t declared)
{
    size_t available;

    if (offset >= size) {
        return 0;
    }
    available = size - offset;
    return available < declared ? available : declared;
}

/* Image geometry and lifetime */

static int layout(const MAGHEADER *header, Layout *geometry)
{
    uint32_t aligned_left;
    uint32_t aligned_right;
    uint32_t group_width;
    uint32_t width;
    uint32_t height;

    if (header->x_end < header->x_start ||
        header->y_end < header->y_start) {
        return MAG_ERR_ARGUMENT;
    }
    /* Known MSX YJK extension is not a palette image (file(1) magic notes).
       Other machine extensions are not exhaustively identified. */
    if (header->machine_code == 3 && header->machine_flags == 0x44) {
        return MAG_ERR_UNSUPPORTED;
    }
    width = (uint32_t)header->x_end - header->x_start + 1;
    height = (uint32_t)header->y_end - header->y_start + 1;
    if (width > MAG_MAX_WIDTH || height > MAG_MAX_HEIGHT || height > MAG_MAX_PIXELS / width) {
        return MAG_ERR_LIMIT;
    }
    geometry->bpp = (header->screen_mode & MAG_MODE_256COLORS) ? 8u : 4u;
    geometry->colors = 1u << geometry->bpp;

    /* Two compression words per flag group: 8 dots at 4bpp, 4 at 8bpp. */
    group_width = 32u / geometry->bpp;
    aligned_left = (uint32_t)header->x_start / group_width * group_width;
    aligned_right = ((uint32_t)header->x_end / group_width + 1u) * group_width;
    geometry->width = width;
    geometry->height = height;
    geometry->offset = header->x_start - aligned_left;
    geometry->stride = (aligned_right - aligned_left) / (8u / geometry->bpp);
    if (geometry->stride == 0 || height > (8u * 1024u * 1024u) / geometry->stride) {
        return MAG_ERR_LIMIT;
    }

    geometry->bytes = geometry->stride * height;
    return MAG_OK;
}

static int image_layout(const MAGIMAGE *image, Layout *geometry)
{
    return image ? layout(&image->header, geometry) : MAG_ERR_ARGUMENT;
}

static int allocate_image(const MAGHEADER *header, MAGIMAGE **out_image)
{
    Layout geometry;
    MAGIMAGE *image;
    int result = layout(header, &geometry);

    if (result) {
        return result;
    }
    image = (MAGIMAGE *)calloc(1, sizeof(*image));
    if (!image) {
        return MAG_ERR_MEMORY;
    }
    image->pixels = (uint8_t *)calloc(1, geometry.bytes);
    if (!image->pixels) {
        free(image);
        return MAG_ERR_MEMORY;
    }
    image->header = *header;
    *out_image = image;
    return MAG_OK;
}

void MAG_CALL mag_free_image(MAGIMAGE *image)
{
    if (image) {
        free(image->pixels);
        free(image->comment);
        free(image);
    }
}

int MAG_CALL mag_create(uint32_t width, uint32_t height, unsigned int bpp, MAGIMAGE **out_image)
{
    MAGHEADER header;

    if (!out_image) {
        return MAG_ERR_ARGUMENT;
    }
    *out_image = NULL;
    if (!width || !height || (bpp != 4 && bpp != 8)) {
        return MAG_ERR_ARGUMENT;
    }
    if (width > MAG_MAX_WIDTH || height > MAG_MAX_HEIGHT || height > MAG_MAX_PIXELS / width) {
        return MAG_ERR_LIMIT;
    }
    memset(&header, 0, sizeof(header));
    memcpy(header.machine_name, "PC98 ", sizeof(header.machine_name));
    memset(header.user_name, ' ', sizeof(header.user_name));
    header.screen_mode = (uint8_t)(bpp == 8 ? MAG_MODE_256COLORS : 0);
    header.x_end = (uint16_t)(width - 1);
    header.y_end = (uint16_t)(height - 1);
    return allocate_image(&header, out_image);
}

/* Public image accessors */

uint32_t MAG_CALL mag_get_width(const MAGIMAGE *image)
{
    return image ? (uint32_t)image->header.x_end - image->header.x_start + 1 : 0;
}

uint32_t MAG_CALL mag_get_height(const MAGIMAGE *image)
{
    return image ? (uint32_t)image->header.y_end - image->header.y_start + 1 : 0;
}

unsigned int MAG_CALL mag_get_bpp(const MAGIMAGE *image)
{
    return image ? ((image->header.screen_mode & MAG_MODE_256COLORS) ? 8u : 4u) : 0;
}

unsigned int MAG_CALL mag_get_colors(const MAGIMAGE *image)
{
    return image ? 1u << mag_get_bpp(image) : 0;
}

uint16_t MAG_CALL mag_get_x(const MAGIMAGE *image)
{
    return image ? image->header.x_start : 0;
}

uint16_t MAG_CALL mag_get_y(const MAGIMAGE *image)
{
    return image ? image->header.y_start : 0;
}

size_t MAG_CALL mag_get_stride(const MAGIMAGE *image)
{
    Layout geometry;

    return image_layout(image, &geometry) ? 0 : geometry.stride;
}

size_t MAG_CALL mag_get_pixels_size(const MAGIMAGE *image)
{
    Layout geometry;

    return image_layout(image, &geometry) ? 0 : geometry.bytes;
}

unsigned int MAG_CALL mag_get_pixel_offset(const MAGIMAGE *image)
{
    Layout geometry;

    return image_layout(image, &geometry) ? 0 : (unsigned)geometry.offset;
}

uint8_t MAG_CALL mag_get_machine_code(const MAGIMAGE *image)
{
    return image ? image->header.machine_code : 0;
}

uint8_t MAG_CALL mag_get_machine_flags(const MAGIMAGE *image)
{
    return image ? image->header.machine_flags : 0;
}

uint8_t MAG_CALL mag_get_screen_mode(const MAGIMAGE *image)
{
    return image ? image->header.screen_mode : 0;
}

uint8_t *MAG_CALL mag_get_pixels(MAGIMAGE *image)
{
    return image ? image->pixels : NULL;
}

const uint8_t *MAG_CALL mag_get_pixels_const(const MAGIMAGE *image)
{
    return image ? image->pixels : NULL;
}

MAGCOLOR *MAG_CALL mag_get_palette(MAGIMAGE *image)
{
    return image ? image->palette : NULL;
}

const MAGCOLOR *MAG_CALL mag_get_palette_const(const MAGIMAGE *image)
{
    return image ? image->palette : NULL;
}

static unsigned get_pixel_index(const uint8_t *p, size_t x, unsigned bpp)
{
    return bpp == 8 ? p[x] : (p[x / 2] >> (x & 1 ? 0 : 4)) & 15u;
}

static void set_pixel_index(uint8_t *p, size_t x, unsigned bpp, unsigned v)
{
    if (bpp == 8) {
        p[x] = (uint8_t)v;
    } else if (x & 1) {
        p[x / 2] = (uint8_t)((p[x / 2] & 0xf0u) | v);
    } else {
        p[x / 2] = (uint8_t)((p[x / 2] & 0x0fu) | (v << 4));
    }
}

static int valid_header_text(const MAGHEADER *h)
{
    return !memchr(h->machine_name, 0x1a, sizeof(h->machine_name)) &&
           !memchr(h->user_name, 0x1a, sizeof(h->user_name));
}

int MAG_CALL mag_get_header(const MAGIMAGE *image, MAGHEADER *header)
{
    if (!image || !header) {
        return MAG_ERR_ARGUMENT;
    }
    *header = image->header;
    return MAG_OK;
}

int MAG_CALL mag_set_header(MAGIMAGE *image, const MAGHEADER *header)
{
    Layout old_layout;
    Layout new_layout;
    size_t x;
    size_t y;
    uint8_t *new_pixels;
    int result;

    if (!image || !header || !valid_header_text(header)) {
        return MAG_ERR_ARGUMENT;
    }
    result = layout(header, &new_layout);
    if (result) {
        return result;
    }
    result = image_layout(image, &old_layout);
    if (result) {
        return result;
    }
    if (old_layout.width != new_layout.width || old_layout.height != new_layout.height ||
        old_layout.bpp != new_layout.bpp) {
        return MAG_ERR_ARGUMENT;
    }

    /* Moving across an alignment boundary requires repacking visible pixels.
       calloc also clears the newly introduced boundary pixels. */
    if (old_layout.offset != new_layout.offset || old_layout.stride != new_layout.stride) {
        new_pixels = (uint8_t *)calloc(1, new_layout.bytes);
        if (!new_pixels) {
            return MAG_ERR_MEMORY;
        }
        for (y = 0; y < old_layout.height; y++) {
            for (x = 0; x < old_layout.width; x++) {
                set_pixel_index(new_pixels + y * new_layout.stride,
                                x + new_layout.offset,
                                new_layout.bpp,
                                get_pixel_index(image->pixels + y * old_layout.stride,
                                                x + old_layout.offset,
                                                old_layout.bpp));
            }
        }
        free(image->pixels);
        image->pixels = new_pixels;
    }
    image->header = *header;
    if (header->user_name[sizeof(header->user_name) - 1] != ' ') {
        image->short_text_header = 0;
    }
    return MAG_OK;
}

int MAG_CALL mag_set_position(MAGIMAGE *image, uint16_t x, uint16_t y)
{
    MAGHEADER header;
    uint32_t x_end;
    uint32_t y_end;

    if (!image) {
        return MAG_ERR_ARGUMENT;
    }
    x_end = (uint32_t)x + mag_get_width(image) - 1;
    y_end = (uint32_t)y + mag_get_height(image) - 1;
    if (x_end > 65535u || y_end > 65535u) {
        return MAG_ERR_ARGUMENT;
    }
    header = image->header;
    header.x_start = x;
    header.y_start = y;
    header.x_end = (uint16_t)x_end;
    header.y_end = (uint16_t)y_end;
    return mag_set_header(image, &header);
}

int MAG_CALL mag_set_machine_code(MAGIMAGE *image, uint8_t code)
{
    MAGHEADER header;

    if (!image) {
        return MAG_ERR_ARGUMENT;
    }
    header = image->header;
    header.machine_code = code;
    return mag_set_header(image, &header);
}

int MAG_CALL mag_set_machine_flags(MAGIMAGE *image, uint8_t flags)
{
    MAGHEADER header;

    if (!image) {
        return MAG_ERR_ARGUMENT;
    }
    header = image->header;
    header.machine_flags = flags;
    return mag_set_header(image, &header);
}

int MAG_CALL mag_set_screen_mode(MAGIMAGE *image, uint8_t mode)
{
    MAGHEADER header;

    if (!image) {
        return MAG_ERR_ARGUMENT;
    }
    header = image->header;
    header.screen_mode = mode;
    return mag_set_header(image, &header);
}

/* Text metadata */

/* A zero-capacity query includes the terminating NUL in the returned size. */
static size_t copy_text(const void *p, size_t n, char *b, size_t cap)
{
    if (!b && cap) {
        return 0;
    }
    if (b && cap >= n + 1) {
        if (n) {
            memcpy(b, p, n);
        }
        b[n] = 0;
    } else if (b && cap) {
        b[0] = 0;
    }
    return n + 1;
}

size_t MAG_CALL mag_get_machine_name(const MAGIMAGE *image, char *buffer, size_t size)
{
    if (!image) {
        return 0;
    }
    return copy_text(image->header.machine_name, sizeof(image->header.machine_name),
                     buffer, size);
}

size_t MAG_CALL mag_get_user_name(const MAGIMAGE *image, char *buffer, size_t size)
{
    if (!image) {
        return 0;
    }
    return copy_text(image->header.user_name, sizeof(image->header.user_name),
                     buffer, size);
}

size_t MAG_CALL mag_get_comment(const MAGIMAGE *image, char *buffer, size_t size)
{
    return image ? copy_text(image->comment, image->comment_size, buffer, size) : 0;
}

static int measure_text(const char *s, size_t limit, size_t *n)
{
    size_t k;

    if (!s) {
        return MAG_ERR_ARGUMENT;
    }
    for (k = 0; k <= limit; k++) {
        if (!s[k]) {
            *n = k;
            return MAG_OK;
        }
        if ((unsigned char)s[k] == 0x1a) {
            return MAG_ERR_ARGUMENT;
        }
    }
    return MAG_ERR_LIMIT;
}

static int set_fixed_text(char *dst, size_t cap, const char *s)
{
    size_t n;
    int r = measure_text(s, cap, &n);

    if (r) {
        return r;
    }
    memmove(dst, s, n);
    memset(dst + n, ' ', cap - n);
    return MAG_OK;
}

int MAG_CALL mag_set_machine_name(MAGIMAGE *image, const char *name)
{
    if (!image) {
        return MAG_ERR_ARGUMENT;
    }
    return set_fixed_text(image->header.machine_name, sizeof(image->header.machine_name), name);
}

int MAG_CALL mag_set_user_name(MAGIMAGE *image, const char *name)
{
    int result;

    if (!image) {
        return MAG_ERR_ARGUMENT;
    }
    result = set_fixed_text(image->header.user_name, sizeof(image->header.user_name), name);
    if (result == MAG_OK && image->header.user_name[sizeof(image->header.user_name) - 1] != ' ') {
        image->short_text_header = 0;
    }
    return result;
}

const void *MAG_CALL mag_get_comment_raw(const MAGIMAGE *image, size_t *size)
{
    if (!size) {
        return NULL;
    }
    *size = image ? image->comment_size : 0;
    return image ? image->comment : NULL;
}

int MAG_CALL mag_set_comment_raw(MAGIMAGE *image, const void *data, size_t size)
{
    uint8_t *new_comment = NULL;

    if (!image || (!data && size)) {
        return MAG_ERR_ARGUMENT;
    }
    if (size > MAG_MAX_COMMENT_SIZE) {
        return MAG_ERR_LIMIT;
    }
    if (size) {
        if (memchr(data, 0x1a, size)) {
            return MAG_ERR_ARGUMENT;
        }
        new_comment = (uint8_t *)malloc(size);
        if (!new_comment) {
            return MAG_ERR_MEMORY;
        }
        memcpy(new_comment, data, size);
    }

    /* Commit the replacement only after the new copy has succeeded. */
    free(image->comment);
    image->comment = new_comment;
    image->comment_size = size;
    if (size) {
        image->short_text_header = 0;
    }
    return MAG_OK;
}

int MAG_CALL mag_set_comment(MAGIMAGE *image, const char *comment)
{
    size_t size;
    int result;

    if (!image) {
        return MAG_ERR_ARGUMENT;
    }
    result = measure_text(comment, MAG_MAX_COMMENT_SIZE, &size);
    return result ? result : mag_set_comment_raw(image, comment, size);
}

const char *MAG_CALL mag_strerror(int error)
{
    switch (error) {
    case MAG_WARN_PARTIAL:
        return "Partial image recovered from corrupted data";
    case MAG_OK:
        return "Success";
    case MAG_ERR_ARGUMENT:
        return "Invalid argument";
    case MAG_ERR_OPEN:
        return "Cannot open file";
    case MAG_ERR_READ:
        return "Read error";
    case MAG_ERR_WRITE:
        return "Write error";
    case MAG_ERR_FORMAT:
        return "Not a MAG or MAKI image";
    case MAG_ERR_UNSUPPORTED:
        return "Unsupported format or extension";
    case MAG_ERR_CORRUPTED:
        return "Corrupted image";
    case MAG_ERR_MEMORY:
        return "Out of memory";
    case MAG_ERR_LIMIT:
        return "Resource limit exceeded";
    case MAG_ERR_BUFFER_TOO_SMALL:
        return "Output buffer too small";
    default:
        return "Unknown error";
    }
}

/* The old 24-byte identification field is not a MAG text header.
   Preserve the machine name and as much of the remaining text as possible.
   The common colon/space delimiter is normalized to a MAG separator. */
static int import_maki_text(MAGIMAGE *image, const uint8_t *text)
{
    size_t text_size = 0;
    size_t machine_size;
    size_t author_start;
    size_t author_size;

    while (text_size < 24 && text[text_size] != 0x1a && text[text_size] != 0) {
        text_size++;
    }
    memset(image->header.machine_name, ' ', sizeof(image->header.machine_name));
    memset(image->header.user_name, ' ', sizeof(image->header.user_name));

    machine_size = text_size < 4 ? text_size : 4;
    memcpy(image->header.machine_name, text, machine_size);
    author_start = machine_size;
    if (author_start < text_size &&
        (text[author_start] == ':' || text[author_start] == ' ')) {
        author_start++;
    }
    author_size = text_size - author_start;
    /* Keep the original MAKI-to-MAG conversion policy: leave the final
       byte as a space and move any excess identification text to the comment. */
    if (author_size > sizeof(image->header.user_name) - 1) {
        author_size = sizeof(image->header.user_name) - 1;
    }
    memcpy(image->header.user_name, text + author_start, author_size);
    author_start += author_size;

    return mag_set_comment_raw(image, text + author_start, text_size - author_start);
}

/* MAKI01A/B decoder. See docs/maki-references.md for format references. */
static int load_maki(const uint8_t *data, size_t size, int recover, MAGIMAGE **out_image)
{
    const size_t flag_a_offset = 96;
    const size_t flag_b_offset = 1096;
    size_t flag_b_size;
    size_t pixel_a_size;
    size_t pixel_size;
    size_t pixel_offset;
    size_t width;
    size_t height;
    size_t blocks_per_row;
    size_t block_count;
    size_t active_blocks;
    size_t flag_a_available;
    size_t flag_b_available;
    size_t pixel_available;
    size_t decoded_bytes = 0;
    int damaged = 0;
    size_t delta_y;
    size_t flag_a_bit = 0;
    size_t flag_b_read = 0;
    size_t pixel_read = 0;
    size_t block_y;
    size_t block_x;
    size_t row;
    size_t byte_x;
    size_t dst;
    unsigned extension_flags;
    unsigned color;
    uint16_t right;
    uint16_t bottom;
    uint8_t packed_flags;
    uint8_t value;
    uint8_t *block_flags = NULL;
    MAGHEADER header;
    Layout geometry;
    MAGIMAGE *image = NULL;
    int result;

    if (size < flag_a_offset) {
        return MAG_ERR_CORRUPTED;
    }

    flag_b_size = read_be16(data + 32);
    pixel_a_size = read_be16(data + 34);
    pixel_size = pixel_a_size + read_be16(data + 36);
    extension_flags = read_be16(data + 38);
    /* Bit 0 describes the pixel aspect ratio, not the stored height.
       Bit 1 selects digital 8-color display without changing the packed
       4bpp pixels or the 16-entry palette. */
    if (extension_flags & ~3u) {
        return MAG_ERR_UNSUPPORTED;
    }

    memset(&header, 0, sizeof(header));

    if (extension_flags & 1u) {
        header.screen_mode |= MAG_MODE_200LINES;
    }
    if (extension_flags & 2u) {
        header.screen_mode |= MAG_MODE_8COLORS | MAG_MODE_DIGITAL;
    }
    header.x_start = read_be16(data + 40);
    header.y_start = read_be16(data + 42);
    right = read_be16(data + 44);
    bottom = read_be16(data + 46);
    /* MKI stores exclusive end coordinates, MAG inclusive coordinates. */
    if (right <= header.x_start || bottom <= header.y_start) {
        return MAG_ERR_CORRUPTED;
    }
    header.x_end = (uint16_t)(right - 1);
    header.y_end = (uint16_t)(bottom - 1);
    width = (size_t)right - header.x_start;
    height = (size_t)bottom - header.y_start;

    /* The documented format uses a full 640x400 raster. Retain the
       previously accepted block-aligned extension for compatibility.
       The fixed 1000-byte flag A can represent at most 8000 blocks. */
    if ((header.x_start & 7u) || (width & 63u) || (height & 3u)) {
        return MAG_ERR_UNSUPPORTED;
    }
    blocks_per_row = width / 8;
    if (height / 4 > 8000u / blocks_per_row) {
        return MAG_ERR_CORRUPTED;
    }
    block_count = blocks_per_row * (height / 4);
    pixel_offset = flag_b_offset + flag_b_size;
    flag_a_available = available_bytes(size, flag_a_offset, 1000);
    flag_b_available = available_bytes(size, flag_b_offset, flag_b_size);
    pixel_available = available_bytes(size, pixel_offset, pixel_size);

    /* Do not count missing bytes or form pointers outside the input. */
    if (flag_a_available != 1000 || flag_b_available != flag_b_size ||
        pixel_offset > size || pixel_size != size - pixel_offset) {
        damaged = 1;
    } else {
        active_blocks = count_set_bits(data + flag_a_offset, block_count);
        if (active_blocks * 2 != flag_b_size ||
            count_set_bits(data + flag_a_offset, 8000u) != active_blocks ||
            count_set_bits(data + flag_b_offset, flag_b_size * 8) != pixel_size) {
            damaged = 1;
        }
    }
    if (damaged && !recover) {
        return MAG_ERR_CORRUPTED;
    }

    result = layout(&header, &geometry);
    if (result != MAG_OK) {
        return result;
    }
    result = allocate_image(&header, &image);
    if (result != MAG_OK) {
        return result;
    }
    result = import_maki_text(image, data + 8);
    if (result != MAG_OK) {
        goto fail;
    }
    for (color = 0; color < 16; color++) {
        image->palette[color].g = data[48 + color * 3];
        image->palette[color].r = data[49 + color * 3];
        image->palette[color].b = data[50 + color * 3];
    }

    /* Each flag A bit describes an 8-dot by 4-line block. A set bit
       supplies two flag B bytes: one high-to-low nibble per scanline.
       Only four scanlines of masks need to be kept at a time. */
    block_flags = (uint8_t *)malloc(blocks_per_row * 4);
    if (!block_flags) {
        result = MAG_ERR_MEMORY;
        goto fail;
    }
    delta_y = data[6] == 'B' ? 4 : 2;
    result = MAG_ERR_CORRUPTED;
    for (block_y = 0; block_y < height; block_y += 4) {
        /* In the documented 640x400 raster, segment B begins at line 200.
           Validate the boundary as well as the combined literal count.
           The split is not defined for nonstandard geometries. */
        if (width == 640 && height == 400 && block_y == 200 &&
            pixel_read != pixel_a_size) {
            goto fail;
        }

        memset(block_flags, 0, blocks_per_row * 4);
        for (block_x = 0; block_x < blocks_per_row; block_x++, flag_a_bit++) {
            if (flag_a_bit / 8 >= flag_a_available) {
                goto fail;
            }
            if (!(data[flag_a_offset + flag_a_bit / 8] &
                  (0x80u >> (flag_a_bit & 7)))) {
                continue;
            }
            if (flag_b_available - flag_b_read < 2) {
                goto fail;
            }
            for (row = 0; row < 4; row += 2) {
                packed_flags = data[flag_b_offset + flag_b_read++];
                block_flags[row * blocks_per_row + block_x] = packed_flags >> 4;
                block_flags[(row + 1) * blocks_per_row + block_x] = packed_flags & 15u;
            }
        }

        /* A mask bit selects a literal XOR byte (two 4bpp pixels).
           The two stored pixel segments form one sequential byte stream. */
        for (row = 0; row < 4; row++) {
            for (byte_x = 0; byte_x < geometry.stride; byte_x++) {
                value = 0;
                if (block_flags[row * blocks_per_row + byte_x / 4] &
                    (8u >> (byte_x & 3))) {
                    if (pixel_read >= pixel_available ||
                        (width == 640 && height == 400 && block_y < 200 &&
                         pixel_read >= pixel_a_size)) {
                        goto fail;
                    }
                    value = data[pixel_offset + pixel_read++];
                }
                dst = (block_y + row) * geometry.stride + byte_x;
                if (block_y + row >= delta_y) {
                    value ^= image->pixels[dst - delta_y * geometry.stride];
                }
                image->pixels[dst] = value;
                decoded_bytes++;
            }
        }
    }
    if (flag_b_read != flag_b_size || pixel_read != pixel_size) {
        goto fail;
    }

    free(block_flags);
    *out_image = image;
    return damaged ? MAG_WARN_PARTIAL : MAG_OK;

fail:
    free(block_flags);
    if (recover && result == MAG_ERR_CORRUPTED && decoded_bytes != 0) {
        *out_image = image;
        return MAG_WARN_PARTIAL;
    }
    mag_free_image(image);
    return result;
}

/* Read a pixel from the unchanged prefix or the candidate suffix. */
static unsigned repair_pixel(const MAGIMAGE *image, const Layout *geometry,
                             size_t prefix, const uint8_t *tail, size_t x, size_t y)
{
    size_t offset = y * geometry->stride + x / (8u / geometry->bpp);
    unsigned value = offset < prefix ? image->pixels[offset] : tail[offset - prefix];

    if (geometry->bpp == 4) {
        return x & 1u ? value & 15u : value >> 4;
    }
    return value;
}

static unsigned color_distance(const MAGCOLOR *a, const MAGCOLOR *b)
{
    return (unsigned)(abs((int)a->r - (int)b->r) +
                      abs((int)a->g - (int)b->g) +
                      abs((int)a->b - (int)b->b));
}

/* Score edges touching the candidate, excluding pixels outside the visible image.
   RGB distance is primary; index changes break ties (including duplicate colors). */
static void score_tail(const MAGIMAGE *image, const Layout *geometry,
                       size_t prefix, const uint8_t *tail,
                       unsigned *distance, unsigned *index_changes)
{
    size_t dots_per_byte = 8u / geometry->bpp;
    size_t stride_dots = geometry->stride * dots_per_byte;
    size_t position;
    size_t x;
    size_t y;
    unsigned current;
    unsigned neighbor;

    *distance = 0;
    *index_changes = 0;
    for (position = prefix * dots_per_byte;
         position < geometry->bytes * dots_per_byte; position++) {
        x = position % stride_dots;
        y = position / stride_dots;
        if (x < geometry->offset || x >= geometry->offset + geometry->width) {
            continue;
        }
        current = repair_pixel(image, geometry, prefix, tail, x, y);
        if (x > geometry->offset) {
            neighbor = repair_pixel(image, geometry, prefix, tail, x - 1, y);
            *distance += color_distance(&image->palette[current], &image->palette[neighbor]);
            *index_changes += current != neighbor;
        }
        if (y != 0) {
            neighbor = repair_pixel(image, geometry, prefix, tail, x, y - 1);
            *distance += color_distance(&image->palette[current], &image->palette[neighbor]);
            *index_changes += current != neighbor;
        }
    }
}

/* Try one missing final flag-A byte. The prefix and previous-row flags are
   read-only. At most seven groups (28 bytes) are decoded per candidate. */
static int decode_tail_candidate(const MAGIMAGE *image, const Layout *geometry,
                                 const uint8_t *flag_line, size_t first_group,
                                 size_t group_count, unsigned mask,
                                 const uint8_t *flag_b, size_t flag_b_size,
                                 const uint8_t *literal, size_t literal_size, int padded_size,
                                 uint8_t *tail)
{
    uint8_t codes[7];
    size_t groups_per_row = geometry->stride / 4;
    size_t prefix = first_group * 4;
    size_t flag_read = 0;
    size_t literal_read = 0;
    size_t i;
    size_t group;
    size_t y;
    size_t nibble;
    size_t word_x;
    size_t source;
    size_t dest;
    unsigned code;
    unsigned delta;

    for (i = 0; i < group_count; i++) {
        group = (first_group + i) % groups_per_row;
        y = (first_group + i) / groups_per_row;
        codes[i] = i >= groups_per_row ? codes[i - groups_per_row] : flag_line[group];
        if (mask & (0x80u >> i)) {
            if (flag_read >= flag_b_size) {
                return 0;
            }
            delta = flag_b[flag_read++];
            if (!delta) {
                return 0;
            }
            codes[i] ^= (uint8_t)delta;
        }
        for (nibble = 0; nibble < 2; nibble++) {
            code = nibble ? codes[i] & 15u : codes[i] >> 4;
            word_x = group * 2 + nibble;
            dest = i * 4 + nibble * 2;
            if (!code) {
                if (literal_size - literal_read < 2) {
                    return 0;
                }
                tail[dest] = literal[literal_read++];
                tail[dest + 1] = literal[literal_read++];
            } else {
                if (word_x < dx[code] || y < dy[code]) {
                    return 0;
                }
                source = (y - dy[code]) * geometry->stride + (word_x - dx[code]) * 2;
                if (source < prefix) {
                    tail[dest] = image->pixels[source];
                    tail[dest + 1] = image->pixels[source + 1];
                } else {
                    source -= prefix;
                    if (source >= dest) {
                        return 0;
                    }
                    tail[dest] = tail[source];
                    tail[dest + 1] = tail[source + 1];
                }
            }
        }
    }
    /* The declared flag-B size may include its single alignment byte. */
    return literal_read == literal_size &&
           (flag_read == flag_b_size ||
            (flag_read + 1 == flag_b_size && padded_size));
}

static int repair_flag_a_tail(MAGIMAGE *image, const Layout *geometry,
                              const uint8_t *flag_line, size_t first_group,
                              size_t group_count, const uint8_t *flag_b,
                              size_t flag_b_size, size_t flag_b_prefix,
                              const uint8_t *literal, size_t literal_size)
{
    uint8_t candidate[28];
    uint8_t best[28];
    size_t prefix = first_group * 4;
    unsigned bits;
    unsigned mask;
    unsigned distance;
    unsigned changes;
    unsigned best_distance = 0;
    unsigned best_changes = 0;
    int found = 0;

    if (!group_count || group_count > 7 || flag_b_size <= flag_b_prefix ||
        flag_b_size - flag_b_prefix > group_count + 1 || literal_size > group_count * 4) {
        return 0;
    }
    /* An unused byte may be valid alignment padding. Keep the original
       zero mask if it consumes both streams correctly. */
    if (decode_tail_candidate(image, geometry, flag_line, first_group, group_count,
                              0, flag_b + flag_b_prefix, flag_b_size - flag_b_prefix,
                              literal, literal_size, (flag_b_size & 1u) == 0, candidate)) {
        return 0;
    }

    for (bits = 1; bits < (1u << group_count); bits++) {
        mask = bits << (8 - group_count);
        if (!decode_tail_candidate(image, geometry, flag_line, first_group, group_count,
                                   mask, flag_b + flag_b_prefix, flag_b_size - flag_b_prefix,
                                   literal, literal_size, (flag_b_size & 1u) == 0, candidate)) {
            continue;
        }
        score_tail(image, geometry, prefix, candidate, &distance, &changes);
        if (!found || distance < best_distance ||
            (distance == best_distance && changes < best_changes)) {
            memcpy(best, candidate, group_count * 4);
            best_distance = distance;
            best_changes = changes;
            found = 1;
        }
    }
    if (found) {
        memcpy(image->pixels + prefix, best, group_count * 4);
    }
    return found;
}

/* MAG decoder and format dispatch */

int MAG_CALL mag_load_memory(const void *data, size_t file_size, MAGIMAGE **out_image)
{
    return mag_load_memory_ex(data, file_size, 0, out_image);
}

int MAG_CALL mag_load_memory_ex(const void *data, size_t file_size,
                                unsigned int flags, MAGIMAGE **out_image)
{
    const uint8_t *file_data = (const uint8_t *)data;
    const uint8_t *header_data;
    const uint8_t *text_end;
    MAGHEADER header;
    Layout geometry;
    uint8_t fixed_text[24];
    size_t fixed_text_size;
    size_t scan_size;
    size_t header_offset;
    size_t header_bytes;
    size_t flag_a_offset;
    size_t flag_b_offset;
    size_t flag_b_size;
    size_t pixel_offset;
    size_t pixel_size;
    size_t groups_per_row;
    size_t flag_count;
    size_t flag_a_size;
    size_t flag_b_required = 0;
    size_t flag_a_available;
    size_t flag_b_available;
    size_t pixel_available;
    size_t decoded_bytes = 0;
    int recover = (flags & MAG_LOAD_RECOVER) != 0;
    int damaged = 0;
    size_t flag_b_read = 0;
    size_t pixel_read = 0;
    size_t flag_a_bit = 0;
    size_t y;
    size_t group;
    size_t nibble;
    size_t word_x;
    size_t dst_offset;
    size_t src_offset;
    unsigned code;
    unsigned color;
    uint8_t *flag_line = NULL;
    MAGIMAGE *image = NULL;
    int result;

    if (!out_image) {
        return MAG_ERR_ARGUMENT;
    }
    *out_image = NULL;
    if (!file_data || (flags & ~MAG_LOAD_RECOVER)) {
        return MAG_ERR_ARGUMENT;
    }
    if (file_size > MAG_MAX_FILE_SIZE) {
        return MAG_ERR_LIMIT;
    }
    if (file_size >= 8 &&
        (!memcmp(file_data, "MAKI01A ", 8) || !memcmp(file_data, "MAKI01B ", 8))) {
        return load_maki(file_data, file_size, recover, out_image);
    }
    if (file_size < 8 || memcmp(file_data, "MAKI02  ", 8)) {
        return file_size >= 7 && !memcmp(file_data, "MAKI01", 6) ? MAG_ERR_UNSUPPORTED
                                                                 : MAG_ERR_FORMAT;
    }

    /* Locate the text terminator without reading beyond the comment limit. */
    scan_size = file_size - 8;
    if (scan_size > 24u + MAG_MAX_COMMENT_SIZE + 1u) {
        scan_size = 24u + MAG_MAX_COMMENT_SIZE + 1u;
    }
    text_end = (const uint8_t *)memchr(file_data + 8, 0x1a, scan_size);
    if (!text_end) {
        return file_size - 8 > scan_size ? MAG_ERR_LIMIT : MAG_ERR_CORRUPTED;
    }
    header_offset = (size_t)(text_end - file_data) + 1;
    header_bytes = file_size - header_offset;
    if (header_bytes < 32) {
        return MAG_ERR_CORRUPTED;
    }

    /* Some writers omit part or all of the fixed-length text.
       Copy only bytes before the terminator and fill missing bytes with spaces.
       The signature is already validated, so header_offset is at least 9. */
    fixed_text_size = header_offset - 9;
    if (fixed_text_size > sizeof(fixed_text)) {
        fixed_text_size = sizeof(fixed_text);
    }
    memset(fixed_text, ' ', sizeof(fixed_text));
    memcpy(fixed_text, file_data + 8, fixed_text_size);

    header_data = file_data + header_offset;
    memset(&header, 0, sizeof(header));
    memcpy(header.machine_name, fixed_text, sizeof(header.machine_name));
    memcpy(header.user_name, fixed_text + sizeof(header.machine_name), sizeof(header.user_name));

    if (header_data[0] != 0x00) {
        return MAG_ERR_CORRUPTED;
    }
    header.machine_code = header_data[1];
    header.machine_flags = header_data[2];
    header.screen_mode = header_data[3];
    header.x_start = read_le16(header_data + 4);
    header.y_start = read_le16(header_data + 6);
    header.x_end = read_le16(header_data + 8);
    header.y_end = read_le16(header_data + 10);
    result = layout(&header, &geometry);
    if (result) {
        return result == MAG_ERR_ARGUMENT ? MAG_ERR_CORRUPTED : result;
    }

    /* All three offsets are relative to the start of the binary header. */
    flag_a_offset = read_le32(header_data + 12);
    flag_b_offset = read_le32(header_data + 16);
    flag_b_size = read_le32(header_data + 20);
    pixel_offset = read_le32(header_data + 24);
    pixel_size = read_le32(header_data + 28);

    /* Validate ordering before subtracting offsets. This avoids wraparound. */
    if (flag_a_offset < 32u + geometry.colors * 3u || flag_b_offset < flag_a_offset ||
        pixel_offset < flag_b_offset || pixel_offset > MAG_MAX_FILE_SIZE ||
        flag_b_size > pixel_offset - flag_b_offset ||
        pixel_size > MAG_MAX_FILE_SIZE - pixel_offset ||
        ((flag_a_offset | flag_b_offset | pixel_offset | pixel_size) & 1u)) {
        return MAG_ERR_CORRUPTED;
    }
    /* A complete palette is required even for recovery. */
    if (header_bytes < 32u + geometry.colors * 3u) {
        return MAG_ERR_CORRUPTED;
    }
    if (pixel_offset > header_bytes || pixel_size > header_bytes - pixel_offset) {
        if (!recover) {
            return MAG_ERR_CORRUPTED;
        }
        damaged = 1;
    }

    groups_per_row = geometry.stride / 4;
    flag_count = groups_per_row * geometry.height;
    flag_a_size = align_even((flag_count + 7) / 8);
    if (flag_b_offset - flag_a_offset < flag_a_size) {
        return MAG_ERR_CORRUPTED;
    }

    /* Reject extra regions that this version cannot preserve on re-save. */
    if (flag_a_offset != 32u + geometry.colors * 3u ||
        flag_b_offset - flag_a_offset != flag_a_size ||
        pixel_offset - flag_b_offset != align_even(flag_b_size) ||
        (pixel_offset <= header_bytes && pixel_size < header_bytes - pixel_offset)) {
        return MAG_ERR_UNSUPPORTED;
    }

    flag_a_available = available_bytes(header_bytes, flag_a_offset, flag_a_size);
    flag_b_available = available_bytes(header_bytes, flag_b_offset, flag_b_size);
    pixel_available = available_bytes(header_bytes, pixel_offset, pixel_size);

    /* In strict mode, reject inconsistent compression counts before allocation. */
    if (flag_a_available == flag_a_size) {
        flag_b_required = count_set_bits(header_data + flag_a_offset, flag_count);
        if (flag_b_size != flag_b_required && flag_b_size != align_even(flag_b_required)) {
            damaged = 1;
        }
    } else {
        damaged = 1;
    }
    if (pixel_size > geometry.bytes) {
        damaged = 1;
    }
    if (damaged && !recover) {
        return MAG_ERR_CORRUPTED;
    }

    result = allocate_image(&header, &image);
    if (result) {
        return result;
    }
    /* Retain the common 31-byte form privately; shorter forms are normalized. */
    image->short_text_header = (header_offset == 32);
    if (header_offset > 32) {
        result = mag_set_comment_raw(image, file_data + 32, header_offset - 33);
        if (result) {
            goto fail;
        }
    }

    /* MAG stores GRB; preserve all eight bits of each component. */
    for (color = 0; color < geometry.colors; color++) {
        image->palette[color].g = header_data[32 + color * 3];
        image->palette[color].r = header_data[33 + color * 3];
        image->palette[color].b = header_data[34 + color * 3];
    }

    /* One flag byte per group. The previous row starts out all zero. */
    flag_line = (uint8_t *)calloc(groups_per_row, 1);
    if (!flag_line) {
        result = MAG_ERR_MEMORY;
        goto fail;
    }

    result = MAG_ERR_CORRUPTED;
    for (y = 0; y < geometry.height; y++) {
        for (group = 0; group < groups_per_row; group++, flag_a_bit++) {
            /* Some historical files have a zero final partial flag-A byte.
               Try a bounded repair only with complete declared compression data. */
            if (recover && flag_count % 8 != 0 &&
                flag_a_bit == flag_count - flag_count % 8 &&
                flag_a_available == flag_a_size &&
                flag_b_available == flag_b_size && pixel_available == pixel_size &&
                flag_b_size > flag_b_read &&
                flag_b_read == flag_b_required &&
                header_data[flag_a_offset + flag_a_bit / 8] == 0 &&
                repair_flag_a_tail(image, &geometry, flag_line, flag_a_bit,
                                   flag_count % 8, header_data + flag_b_offset,
                                   flag_b_size, flag_b_read,
                                   header_data + pixel_offset + pixel_read,
                                   pixel_available - pixel_read)) {
                free(flag_line);
                *out_image = image;
                return MAG_WARN_PARTIAL;
            }

            /* Flag A is continuous across scanlines, most significant bit first.
               A set bit supplies the XOR delta from the previous row. */
            if (flag_a_bit / 8 >= flag_a_available) {
                goto fail;
            }
            if (header_data[flag_a_offset + flag_a_bit / 8] & (0x80u >> (flag_a_bit & 7))) {
                if (flag_b_read >= flag_b_available) {
                    goto fail;
                }
                flag_line[group] ^= header_data[flag_b_offset + flag_b_read++];
            }

            /* The high nibble describes the first word; the low describes the next. */
            for (nibble = 0; nibble < 2; nibble++) {
                code = nibble ? (flag_line[group] & 15u) : (flag_line[group] >> 4);
                word_x = group * 2 + nibble;
                dst_offset = y * geometry.stride + word_x * 2;

                if (!code) {
                    /* Code zero consumes a literal 16-bit word. */
                    if (pixel_available - pixel_read < 2) {
                        goto fail;
                    }
                    image->pixels[dst_offset] = header_data[pixel_offset + pixel_read++];
                    image->pixels[dst_offset + 1] = header_data[pixel_offset + pixel_read++];
                } else {
                    /* Reject row wrapping as well as references above the image. */
                    if (word_x < dx[code] || y < dy[code]) {
                        goto fail;
                    }
                    src_offset = (y - dy[code]) * geometry.stride + (word_x - dx[code]) * 2;
                    image->pixels[dst_offset] = image->pixels[src_offset];
                    image->pixels[dst_offset + 1] = image->pixels[src_offset + 1];
                }
                decoded_bytes += 2;
            }
        }
    }

    /* Only the permitted even-byte padding may remain unused. */
    if (flag_b_read != flag_b_required || pixel_size != pixel_read) {
        goto fail;
    }

    free(flag_line);
    *out_image = image;
    return damaged ? MAG_WARN_PARTIAL : MAG_OK;

fail:
    free(flag_line);
    /* A failed word is never written; calloc leaves the remaining raster zero. */
    if (recover && result == MAG_ERR_CORRUPTED && decoded_bytes != 0) {
        *out_image = image;
        return MAG_WARN_PARTIAL;
    }
    mag_free_image(image);
    return result;
}

/* MAG encoder. Counting and writing use the same traversal. */
static int matches_reference(
    const MAGIMAGE *image, const Layout *geometry, size_t word_x, size_t y, unsigned code)
{
    size_t current_offset;
    size_t reference_offset;

    if (!code || word_x < dx[code] || y < dy[code]) {
        return 0;
    }
    current_offset = y * geometry->stride + word_x * 2;
    reference_offset = (y - dy[code]) * geometry->stride + (word_x - dx[code]) * 2;
    return image->pixels[current_offset] == image->pixels[reference_offset] &&
           image->pixels[current_offset + 1] == image->pixels[reference_offset + 1];
}

static int encode_image(const MAGIMAGE *image,
                        int materialize,
                        uint8_t **out_data,
                        size_t *out_size)
{
    Layout geometry;
    size_t groups_per_row;
    size_t flag_count;
    size_t flag_a_size;
    size_t max_flag_b_size;
    size_t header_offset;
    size_t flag_a_offset;
    size_t flag_b_offset;
    size_t temp_pixel_offset;
    size_t max_size;
    size_t flag_a_bit = 0;
    size_t flag_b_written = 0;
    size_t pixel_written = 0;
    size_t y;
    size_t group;
    size_t nibble;
    size_t word_x;
    size_t src_offset;
    size_t j;
    size_t flag_b_size;
    size_t total_size;
    unsigned code;
    unsigned previous_flags;
    unsigned current_flags;
    unsigned delta;
    unsigned candidate;
    uint8_t *file_data = NULL;
    uint8_t *flag_line;
    uint8_t *header_data;
    int result = image_layout(image, &geometry);

    *out_data = NULL;
    *out_size = 0;
    if (result) {
        return result;
    }

    groups_per_row = geometry.stride / 4;
    flag_count = groups_per_row * geometry.height;
    flag_a_size = align_even((flag_count + 7) / 8);
    max_flag_b_size = align_even(flag_count);

    /* Reserve worst-case flag B and literal storage before encoding. */
    if (image->short_text_header) {
        header_offset = 32;
    } else {
        header_offset = 33 + image->comment_size;
    }
    flag_a_offset = 32 + geometry.colors * 3;
    flag_b_offset = flag_a_offset + flag_a_size;
    temp_pixel_offset = flag_b_offset + max_flag_b_size;
    /* All terms are bounded by layout() and the comment limit. */
    max_size = header_offset + temp_pixel_offset + geometry.bytes;
    if (max_size > MAG_MAX_FILE_SIZE) {
        return MAG_ERR_LIMIT;
    }

    /* One flag byte per group. The previous row starts out all zero. */
    flag_line = (uint8_t *)calloc(groups_per_row, 1);
    if (!flag_line) {
        return MAG_ERR_MEMORY;
    }
    if (materialize) {
        file_data = (uint8_t *)calloc(1, max_size);
        if (!file_data) {
            free(flag_line);
            return MAG_ERR_MEMORY;
        }
    }

    /* In counting mode, no output bytes are written. */
    header_data = file_data ? file_data + header_offset : NULL;
    for (y = 0; y < geometry.height; y++) {
        for (group = 0; group < groups_per_row; group++, flag_a_bit++) {
            previous_flags = flag_line[group];
            current_flags = 0;
            for (nibble = 0; nibble < 2; nibble++) {
                word_x = group * 2 + nibble;
                src_offset = y * geometry.stride + word_x * 2;

                /* Reuse the code from the row above when it still matches.
                   Otherwise try the recommended fixed search order. */
                code = nibble ? (previous_flags & 15u) : (previous_flags >> 4);
                if (!matches_reference(image, &geometry, word_x, y, code)) {
                    code = 0;
                    for (j = 0; j < 15; j++) {
                        candidate = order[j];
                        if (matches_reference(image, &geometry, word_x, y, candidate)) {
                            code = candidate;
                            break;
                        }
                    }
                }
                if (!code) {
                    if (header_data) {
                        header_data[temp_pixel_offset + pixel_written] = image->pixels[src_offset];
                        header_data[temp_pixel_offset + pixel_written + 1] =
                            image->pixels[src_offset + 1];
                    }
                    pixel_written += 2;
                }
                current_flags = (current_flags << 4) | code;
            }

            /* Compress the pair of codes using the vertical XOR delta. */
            flag_line[group] = (uint8_t)current_flags;
            delta = current_flags ^ previous_flags;
            if (delta) {
                if (header_data) {
                    header_data[flag_a_offset + flag_a_bit / 8] |=
                        (uint8_t)(0x80u >> (flag_a_bit & 7));
                    header_data[flag_b_offset + flag_b_written] = (uint8_t)delta;
                }
                flag_b_written++;
            }
        }
    }

    free(flag_line);
    flag_b_size = align_even(flag_b_written);
    total_size = header_offset + flag_b_offset + flag_b_size + pixel_written;
    if (header_data) {
        /* Compact the literal region behind the actual padded flag B size. */
        memmove(header_data + flag_b_offset + flag_b_size,
                header_data + temp_pixel_offset,
                pixel_written);

        /* Write the original metadata, then regenerate compression offsets. */
        memcpy(file_data, "MAKI02  ", 8);
        memcpy(file_data + 8, image->header.machine_name, sizeof(image->header.machine_name));
        if (image->short_text_header) {
            memcpy(file_data + 13, image->header.user_name, sizeof(image->header.user_name) - 1);
        } else {
            memcpy(file_data + 13, image->header.user_name, sizeof(image->header.user_name));
            if (image->comment_size) {
                memcpy(file_data + 32, image->comment, image->comment_size);
            }
        }
        file_data[header_offset - 1] = 0x1a;
        header_data[0] = 0x00;
        header_data[1] = image->header.machine_code;
        header_data[2] = image->header.machine_flags;
        header_data[3] = image->header.screen_mode;
        write_le16(header_data + 4, image->header.x_start);
        write_le16(header_data + 6, image->header.y_start);
        write_le16(header_data + 8, image->header.x_end);
        write_le16(header_data + 10, image->header.y_end);
        write_le32(header_data + 12, (uint32_t)flag_a_offset);
        write_le32(header_data + 16, (uint32_t)flag_b_offset);
        write_le32(header_data + 20, (uint32_t)flag_b_size);
        write_le32(header_data + 24, (uint32_t)(flag_b_offset + flag_b_size));
        write_le32(header_data + 28, (uint32_t)pixel_written);

        /* Serialize the palette in file order (GRB). */
        for (j = 0; j < geometry.colors; j++) {
            header_data[32 + j * 3] = image->palette[j].g;
            header_data[33 + j * 3] = image->palette[j].r;
            header_data[34 + j * 3] = image->palette[j].b;
        }
    }

    *out_data = file_data;
    *out_size = total_size;
    return MAG_OK;
}

int MAG_CALL mag_save_memory(const MAGIMAGE *image, void *buffer, size_t buffer_size, size_t *written)
{
    uint8_t *encoded;
    size_t size;
    int result;

    if (!written) {
        return MAG_ERR_ARGUMENT;
    }
    *written = 0;
    if (!buffer && buffer_size) {
        return MAG_ERR_ARGUMENT;
    }

    /* Use a temporary output to leave a too-small caller buffer untouched. */
    result = encode_image(image, buffer != NULL, &encoded, &size);
    if (result) {
        return result;
    }
    *written = size;
    if (buffer && buffer_size < size) {
        free(encoded);
        return MAG_ERR_BUFFER_TOO_SMALL;
    }
    if (buffer) {
        memcpy(buffer, encoded, size);
    }
    free(encoded);
    return MAG_OK;
}

/* File I/O */

typedef FILE *(*FileOpener)(const void *filename, int write);

static FILE *open_file(const void *filename, int write)
{
    return fopen((const char *)filename, write ? "wb" : "rb");
}

#ifdef _WIN32
static FILE *open_file_w(const void *filename, int write)
{
    return _wfopen((const wchar_t *)filename, write ? L"wb" : L"rb");
}
#endif

static int load_file(const void *filename, unsigned int flags, MAGIMAGE **out_image,
                     FileOpener opener)
{
    FILE *file;
    long file_size;
    uint8_t *data;
    size_t bytes_read;
    int result;
    int extra;

    if (!out_image) {
        return MAG_ERR_ARGUMENT;
    }
    *out_image = NULL;
    if (!filename || (flags & ~MAG_LOAD_RECOVER)) {
        return MAG_ERR_ARGUMENT;
    }
    file = opener(filename, 0);
    if (!file) {
        return MAG_ERR_OPEN;
    }
    if (fseek(file, 0, SEEK_END) || (file_size = ftell(file)) < 0 || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return MAG_ERR_READ;
    }
    if ((unsigned long)file_size > MAG_MAX_FILE_SIZE) {
        fclose(file);
        return MAG_ERR_LIMIT;
    }
    data = (uint8_t *)malloc(file_size ? (size_t)file_size : 1);
    if (!data) {
        fclose(file);
        return MAG_ERR_MEMORY;
    }
    bytes_read = fread(data, 1, (size_t)file_size, file);
    result = MAG_OK;
    if (bytes_read != (size_t)file_size || ferror(file)) {
        result = MAG_ERR_READ;
    } else if (!feof(file)) {
        /* Reject a file that grew between the size check and the read. */
        extra = fgetc(file);
        if (extra != EOF || ferror(file)) {
            result = MAG_ERR_READ;
        }
    }
    if (fclose(file) != 0) {
        result = MAG_ERR_READ;
    }
    if (!result) {
        result = mag_load_memory_ex(data, (size_t)file_size, flags, out_image);
    }
    free(data);
    return result;
}

static int save_file(const void *filename, const MAGIMAGE *image, FileOpener opener)
{
    FILE *file;
    uint8_t *encoded;
    size_t size;
    int result;

    if (!filename) {
        return MAG_ERR_ARGUMENT;
    }
    result = encode_image(image, 1, &encoded, &size);
    if (result) {
        return result;
    }

    /* Do not truncate an existing file until encoding has succeeded. */
    file = opener(filename, 1);
    if (!file) {
        free(encoded);
        return MAG_ERR_OPEN;
    }
    result = fwrite(encoded, 1, size, file) == size ? MAG_OK : MAG_ERR_WRITE;
    if (fclose(file) != 0) {
        result = MAG_ERR_WRITE;
    }
    free(encoded);
    return result;
}

int MAG_CALL mag_load(const char *filename, MAGIMAGE **out_image)
{
    return mag_load_ex(filename, 0, out_image);
}

int MAG_CALL mag_load_ex(const char *filename, unsigned int flags, MAGIMAGE **out_image)
{
    return load_file(filename, flags, out_image, open_file);
}

int MAG_CALL mag_save(const char *filename, const MAGIMAGE *image)
{
    return save_file(filename, image, open_file);
}

#ifdef _WIN32
int MAG_CALL mag_load_w(const wchar_t *filename, MAGIMAGE **out_image)
{
    return mag_load_ex_w(filename, 0, out_image);
}

int MAG_CALL mag_load_ex_w(const wchar_t *filename, unsigned int flags, MAGIMAGE **out_image)
{
    return load_file(filename, flags, out_image, open_file_w);
}

int MAG_CALL mag_save_w(const wchar_t *filename, const MAGIMAGE *image)
{
    return save_file(filename, image, open_file_w);
}
#endif

/* Packed DIB: bounded little-endian fields, no platform structures or casts. */
int MAG_CALL mag_to_dib(const MAGIMAGE *image, void *buffer, size_t buffer_size, size_t *written)
{
    Layout geometry;
    size_t dib_stride;
    size_t bits_offset;
    size_t total_size;
    size_t x;
    size_t y;
    size_t color;
    uint8_t *dib_data = (uint8_t *)buffer;
    int result;

    if (!written) {
        return MAG_ERR_ARGUMENT;
    }
    *written = 0;
    if (!buffer && buffer_size) {
        return MAG_ERR_ARGUMENT;
    }
    result = image_layout(image, &geometry);
    if (result) {
        return result;
    }

    /* Packed DIB scanlines are aligned to four bytes. */
    dib_stride = ((geometry.width * geometry.bpp + 31) / 32) * 4;
    bits_offset = 40 + geometry.colors * 4;
    total_size = bits_offset + dib_stride * geometry.height;
    if (total_size > MAG_MAX_FILE_SIZE) {
        return MAG_ERR_LIMIT;
    }
    *written = total_size;
    if (!dib_data) {
        return MAG_OK;
    }
    if (buffer_size < total_size) {
        return MAG_ERR_BUFFER_TOO_SMALL;
    }

    /* Zero the padding and reserved RGBQUAD bytes as well as the header. */
    memset(dib_data, 0, total_size);
    write_le32(dib_data, 40);
    write_le32(dib_data + 4, (uint32_t)geometry.width);
    write_le32(dib_data + 8, (uint32_t)geometry.height);
    write_le16(dib_data + 12, 1);
    write_le16(dib_data + 14, (uint16_t)geometry.bpp);
    write_le32(dib_data + 20, (uint32_t)(dib_stride * geometry.height));
    write_le32(dib_data + 32, geometry.colors);

    /* DIB palette entries are B, G, R, reserved. */
    for (color = 0; color < geometry.colors; color++) {
        dib_data[40 + color * 4] = image->palette[color].b;
        dib_data[41 + color * 4] = image->palette[color].g;
        dib_data[42 + color * 4] = image->palette[color].r;
    }

    /* Crop MAG boundary pixels and write the visible image bottom-up. */
    for (y = 0; y < geometry.height; y++) {
        for (x = 0; x < geometry.width; x++) {
            set_pixel_index(dib_data + bits_offset + (geometry.height - y - 1) * dib_stride,
                            x,
                            geometry.bpp,
                            get_pixel_index(image->pixels + y * geometry.stride,
                                            x + geometry.offset,
                                            geometry.bpp));
        }
    }
    return MAG_OK;
}

int MAG_CALL mag_from_dib(const void *data, size_t dib_size, MAGIMAGE **out_image)
{
    const uint8_t *dib_data = (const uint8_t *)data;
    const uint8_t *row;
    uint32_t width;
    uint32_t height;
    uint32_t raw_height;
    uint32_t palette_used;
    uint32_t declared_size;
    unsigned bpp;
    unsigned colors;
    unsigned index;
    size_t dib_stride;
    size_t bits_offset;
    size_t bits_size;
    size_t x;
    size_t y;
    size_t color;
    size_t mag_stride;
    int top_down;
    int result;
    MAGIMAGE *image = NULL;

    if (!out_image) {
        return MAG_ERR_ARGUMENT;
    }
    *out_image = NULL;
    if (!dib_data) {
        return MAG_ERR_ARGUMENT;
    }
    if (dib_size > MAG_MAX_FILE_SIZE) {
        return MAG_ERR_LIMIT;
    }
    if (dib_size < 4) {
        return MAG_ERR_CORRUPTED;
    }
    if (read_le32(dib_data) != 40) {
        return MAG_ERR_UNSUPPORTED;
    }
    if (dib_size < 40) {
        return MAG_ERR_CORRUPTED;
    }
    width = read_le32(dib_data + 4);
    raw_height = read_le32(dib_data + 8);
    bpp = read_le16(dib_data + 14);
    if (read_le16(dib_data + 12) != 1 || !width || width > 0x7fffffffu || !raw_height ||
        raw_height == 0x80000000u) {
        return MAG_ERR_CORRUPTED;
    }
    if ((bpp != 4 && bpp != 8) || read_le32(dib_data + 16) != 0) {
        return MAG_ERR_UNSUPPORTED;
    }

    /* Interpret the signed DIB height without negating INT32_MIN. */
    top_down = (raw_height & 0x80000000u) != 0;
    height = top_down ? 0u - raw_height : raw_height;
    if (width > MAG_MAX_WIDTH || height > MAG_MAX_HEIGHT || height > MAG_MAX_PIXELS / width) {
        return MAG_ERR_LIMIT;
    }
    colors = 1u << bpp;
    palette_used = read_le32(dib_data + 32);
    if (!palette_used) {
        palette_used = colors;
    }
    if (palette_used > colors) {
        return MAG_ERR_CORRUPTED;
    }
    dib_stride = ((size_t)width * bpp + 31) / 32 * 4;
    bits_offset = 40 + palette_used * 4;
    bits_size = dib_stride * height;
    declared_size = read_le32(dib_data + 20);
    if ((declared_size && declared_size != bits_size) || bits_offset > dib_size ||
        bits_size > dib_size - bits_offset) {
        return MAG_ERR_CORRUPTED;
    }
    result = mag_create(width, height, bpp, &image);
    if (result) {
        return result;
    }
    mag_stride = mag_get_stride(image);
    for (color = 0; color < palette_used; color++) {
        image->palette[color].b = dib_data[40 + color * 4];
        image->palette[color].g = dib_data[41 + color * 4];
        image->palette[color].r = dib_data[42 + color * 4];
    }

    /* Normalize both DIB orientations to top-down MAG pixel storage. */
    for (y = 0; y < height; y++) {
        row = dib_data + bits_offset + (top_down ? y : height - y - 1) * dib_stride;
        for (x = 0; x < width; x++) {
            index = get_pixel_index(row, x, bpp);
            if (index >= palette_used) {
                mag_free_image(image);
                return MAG_ERR_CORRUPTED;
            }
            set_pixel_index(image->pixels + y * mag_stride, x, bpp, index);
        }
    }
    *out_image = image;
    return MAG_OK;
}

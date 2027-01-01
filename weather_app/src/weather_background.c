#include "weather_background.h"

#include <stddef.h>
#include <string.h>

typedef struct weather_horizon
{
    uint32_t zenith;
    uint32_t middle;
    uint32_t horizon;
    uint32_t light;
} weather_horizon_t;

/* The upper left stays in shade for the readout. The colors open up below
 * the observation where translucent forecast panels protect the text. */
static const weather_horizon_t s_skies[WEATHER_SKY_FAMILY_COUNT][2] =
{
    [WEATHER_SKY_FAMILY_CLEAR] =
    {
        {0x104583, 0x1D64AB, 0x91D6FB, 0xFFF0C6},
        {0x070E30, 0x233D80, 0x5365A0, 0xECF7FF},
    },
    [WEATHER_SKY_FAMILY_HOT] =
    {
        {0x6A2C40, 0x99412C, 0xFFC482, 0xFFEC9B},
        {0x25142D, 0x5D3046, 0xBD634C, 0xFFE2BE},
    },
    [WEATHER_SKY_FAMILY_COLD] =
    {
        {0x193F69, 0x215D89, 0xBCF4F7, 0xE0FFFF},
        {0x061834, 0x144269, 0x529FAE, 0xD5F9FF},
    },
    [WEATHER_SKY_FAMILY_PARTLY] =
    {
        {0x1C4074, 0x325C9C, 0x99CEF1, 0xFFF2CA},
        {0x0C1431, 0x263D78, 0x6868A3, 0xE5EFFF},
    },
    [WEATHER_SKY_FAMILY_CLOUD] =
    {
        {0x204273, 0x285986, 0x94CAE2, 0xE0F3FF},
        {0x0E1934, 0x263B63, 0x526185, 0xA6BFED},
    },
    [WEATHER_SKY_FAMILY_RAIN] =
    {
        {0x183554, 0x285A78, 0x76B0BC, 0xB6EAFF},
        {0x08182C, 0x14374F, 0x30647C, 0x97C7EB},
    },
    [WEATHER_SKY_FAMILY_THUNDER] =
    {
        {0x271F4F, 0x46447D, 0x8D82C2, 0xE3DCFF},
        {0x100D27, 0x272349, 0x514885, 0xC5BDFF},
    },
    [WEATHER_SKY_FAMILY_SNOW] =
    {
        {0x284261, 0x365579, 0xBDDFF5, 0xF0FAFF},
        {0x111F3C, 0x274665, 0x6289A8, 0xD2F0FF},
    },
    [WEATHER_SKY_FAMILY_HAZE] =
    {
        {0x503B4C, 0x734C43, 0xE6BD8B, 0xFFE1AC},
        {0x231E30, 0x493645, 0x936D59, 0xFFD7B4},
    },
    [WEATHER_SKY_FAMILY_UNKNOWN] =
    {
        {0x223952, 0x3B5974, 0x7998AD, 0xADCCDF},
        {0x121E32, 0x22364F, 0x455D76, 0x8AAECC},
    },
};

static unsigned _weather_sky_clamp(int value)
{
    return value < 0 ? 0U : value > 256 ? 256U : (unsigned)value;
}

/* Blend red and blue together with one spare byte per channel. */
static uint32_t _weather_sky_mix(uint32_t a, uint32_t b, unsigned amount)
{
    const unsigned inverse = 256U - amount;
    const uint32_t rb = (a & 0xFF00FFU) * inverse + (b & 0xFF00FFU) * amount;
    const uint32_t g = (a & 0x00FF00U) * inverse + (b & 0x00FF00U) * amount;
    return ((rb >> 8) & 0xFF00FFU) | ((g >> 8) & 0x00FF00U);
}

static unsigned _weather_sky_grain(unsigned x, unsigned y)
{
    unsigned v = x * 17389U + y * 52963U;
    v = (v ^ (v >> 7)) * 2654435761U;
    return v >> 24;
}

static unsigned _weather_sky_smooth(unsigned t)
{
    return (t * t * (192U - 2U * t)) >> 10;
}

/* Bilinear interpolation over a repeatable field. Stretching its coordinates
 * along the wind produces thin cirrus or broad banks without an image asset. */
static int _weather_sky_noise(unsigned x, unsigned y)
{
    const unsigned u = _weather_sky_smooth(x & 63U);
    const unsigned v = _weather_sky_smooth(y & 63U);
    x >>= 6;
    y >>= 6;
    const unsigned top = _weather_sky_grain(x, y) * (256U - u) +
                         _weather_sky_grain(x + 1U, y) * u;
    const unsigned bottom = _weather_sky_grain(x, y + 1U) * (256U - u) +
                            _weather_sky_grain(x + 1U, y + 1U) * u;
    return (int)((top * (256U - v) + bottom * v) >> 16);
}

static uint32_t _weather_sky_light(uint32_t color, const weather_sky_selection_t *sky,
                                   const weather_horizon_t *palette, int x, int y)
{
    const int dx = x - 85;
    const int dy = y - 39;
    const int distance = dx * dx + dy * dy;
    const bool night = sky->phase == WEATHER_SKY_PHASE_NIGHT;
    if (sky->motif == WEATHER_SKY_MOTIF_CLEAR || sky->motif == WEATHER_SKY_MOTIF_PARTLY)
    {
        if (night)
        {
            color = _weather_sky_mix(color, 0x89BEFFU, 18000U / (distance + 180));
            if (distance >= 60)
            {
                return color;
            }
            const int cut = (dx - 3) * (dx - 3) + (dy + 2) * (dy + 2);
            const unsigned disk = _weather_sky_clamp((60 - distance) * 22);
            return _weather_sky_mix(color, palette->light,
                                    (disk * _weather_sky_clamp((cut - 35) * 24)) >> 8);
        }
        const unsigned glow = 86000U / (distance + 360);
        color = _weather_sky_mix(color, palette->light, glow);
        if (distance >= 40)
        {
            return color;
        }
        return _weather_sky_mix(color, WEATHER_COLOR_TEXT, _weather_sky_clamp((40 - distance) * 18));
    }
    if (sky->motif == WEATHER_SKY_MOTIF_OVERCAST)
    {
        return color;
    }
    const unsigned glow = sky->family == WEATHER_SKY_FAMILY_HAZE ? 45000U : 21000U;
    return _weather_sky_mix(color, palette->light, glow / (distance + 390));
}

static unsigned _weather_sky_clouds(weather_sky_motif_t motif, unsigned x, unsigned y)
{
    if (motif == WEATHER_SKY_MOTIF_FOG || motif == WEATHER_SKY_MOTIF_HAZE)
    {
        return _weather_sky_noise(x, y * 9U) / 2;
    }
    const bool thin = motif == WEATHER_SKY_MOTIF_CLEAR;
    const unsigned v = thin ? y * 12U + x * 3U : y * 6U + x + motif * 61U;
    const int broad = _weather_sky_noise(2U * x + 15U, v);
    const int fine = _weather_sky_noise(5U * x, 2U * v + broad / 2);
    const int wisps = _weather_sky_noise(11U * x, 4U * v + fine);
    const int density = (broad * 4 + fine * 2 + wisps) / 7;
    return _weather_sky_clamp(thin ? (density - 100) : (density * 3 / 2 - 92));
}

static uint16_t _weather_sky_rgb565(uint32_t color, unsigned grain)
{
    const unsigned r = (color >> 16) * 31U + grain;
    const unsigned g = ((color >> 8) & 255U) * 63U + grain;
    const unsigned b = (color & 255U) * 31U + grain;
    return (uint16_t)(((r / 255U) << 11) | ((g / 255U) << 5) | (b / 255U));
}

static void _weather_sky_mark(uint16_t *pixels, bool compact, int x, int y, unsigned strength)
{
    if ((unsigned)x >= WEATHER_SKY_WIDTH || (unsigned)y >= WEATHER_SKY_HEIGHT)
    {
        return;
    }
    const int index = y * WEATHER_SKY_WIDTH + x;
    if (!compact)
    {
        uint32_t *rgb = (uint32_t *)pixels;
        rgb[index] = _weather_sky_mix(rgb[index], WEATHER_COLOR_TEXT, strength);
        return;
    }
    uint16_t *pixel = &pixels[index];
    const uint32_t color = ((*pixel & 0xF800U) << 8) |
                           ((*pixel & 0x07E0U) << 5) | ((*pixel & 31U) << 3);
    *pixel = _weather_sky_rgb565(_weather_sky_mix(color, WEATHER_COLOR_TEXT, strength), 128);
}

static void _weather_sky_particles(uint16_t *pixels, bool compact, const weather_sky_selection_t *sky)
{
    const weather_sky_motif_t motif = sky->motif;
    const bool stars = (motif == WEATHER_SKY_MOTIF_CLEAR || motif == WEATHER_SKY_MOTIF_PARTLY) &&
                       sky->phase == WEATHER_SKY_PHASE_NIGHT;
    const bool rain = sky->family == WEATHER_SKY_FAMILY_RAIN || sky->family == WEATHER_SKY_FAMILY_THUNDER;
    const bool snow = sky->family == WEATHER_SKY_FAMILY_SNOW;
    if (!stars && !rain && !snow)
    {
        return;
    }
    const bool heavy = motif == WEATHER_SKY_MOTIF_HEAVY_RAIN || motif == WEATHER_SKY_MOTIF_HEAVY_SNOW;
    const bool sparse = stars || motif == WEATHER_SKY_MOTIF_DRIZZLE;
    const unsigned count = heavy ? 24U : (sparse ? 8U : 14U);
    for (unsigned i = 0; i < count; ++i)
    {
        const bool streak = rain ? motif != WEATHER_SKY_MOTIF_HAIL &&
                            (motif != WEATHER_SKY_MOTIF_FREEZING_RAIN || i % 3U) :
                            motif == WEATHER_SKY_MOTIF_SLEET && i % 2U;
        /* Leave the centered refresh hint clear even at the end of a rain streak. */
        const int x = 77 + _weather_sky_grain(i, 41) * 33 / 256;
        const int y = 28 + _weather_sky_grain(i, 23) * (streak ? 17 : 25) / 256;
        const unsigned light = 110U + _weather_sky_grain(i, 19) / 3U;
        if (streak)
        {
            const unsigned length = (heavy ? 7U : 3U) + i % 4U;
            for (unsigned j = 0U; j < length; ++j)
            {
                const unsigned opacity = light * (j + 1U) * 2U / (3U * length);
                const unsigned frac = j % 4U;
                _weather_sky_mark(pixels, compact, x - j / 4U, y + j, opacity * (4U - frac) / 4U);
                _weather_sky_mark(pixels, compact, x - j / 4U - 1U, y + j, opacity * frac / 4U);
            }
        }
        else
        {
            _weather_sky_mark(pixels, compact, x, y, light);
            if (i % 4U == 0U)
            {
                _weather_sky_mark(pixels, compact, x - 1, y, light / 3U);
                _weather_sky_mark(pixels, compact, x + 1, y, light / 3U);
                _weather_sky_mark(pixels, compact, x, y - 1, light / 3U);
                _weather_sky_mark(pixels, compact, x, y + 1, light / 3U);
            }
        }
    }
}

void weather_background_paint(const weather_sky_selection_t *selection,
                              bool overview, uint16_t *pixels, int width, int height, bool swapped)
{
    const bool compact = width == WEATHER_SKY_WIDTH && height == WEATHER_SKY_HEIGHT;
    if (selection == NULL || pixels == NULL ||
            (!compact && weather_background_buffer_size(width, height) == 0) ||
            (unsigned)selection->family >= WEATHER_SKY_FAMILY_COUNT)
    {
        return;
    }
    const bool night = selection->phase == WEATHER_SKY_PHASE_NIGHT;
    const weather_horizon_t *sky = &s_skies[selection->family][night];
    const bool muted = selection->quality == WEATHER_SKY_QUALITY_MUTED;
    const bool fog = selection->motif == WEATHER_SKY_MOTIF_FOG;
    const uint32_t cloud = night ? 0xAEC1E5U : 0xF6FAFFU;
    /* Keep the full-width range legible at maximum pull displacement. */
    const int middle = WEATHER_SKY_HEIGHT * 2 / 3;
    for (int y = 0; y < WEATHER_SKY_HEIGHT; ++y)
    {
        const uint32_t row = y < middle ? _weather_sky_mix(sky->zenith, sky->middle, y * 256 / middle) :
                             _weather_sky_mix(sky->middle, sky->horizon, (y - middle) * 256 / (WEATHER_SKY_HEIGHT - middle));
        const unsigned band = _weather_sky_clamp((y - 25) * 19) * _weather_sky_clamp((58 - y) * 16) >> 8;
        for (int x = 0; x < WEATHER_SKY_WIDTH; ++x)
        {
            uint32_t color = row;
            if (selection->motif != WEATHER_SKY_MOTIF_NONE)
            {
                color = _weather_sky_light(row, selection, sky, x, y);
                const unsigned clouds = _weather_sky_clouds(selection->motif, x, y);
                color = _weather_sky_mix(color, cloud, night ? clouds / 2 : clouds);
                /* Keep the header, the left readout and the full-width range quiet. */
                const unsigned side = _weather_sky_smooth(_weather_sky_clamp((x - 69) * 15) >> 2);
                const unsigned exposure = band * side >> 8;
                color = _weather_sky_mix(row, color, 14U + (exposure * 242U >> 8));
                if (fog)
                {
                    color = _weather_sky_mix(color, 0x365676U, 163);
                }
            }
            if (muted)
            {
                color = _weather_sky_mix(color, 0x344659U, 145);
            }
            if (!overview)
            {
                color = _weather_sky_mix(color, WEATHER_COLOR_SURFACE, 187);
            }
            else if (y < 14)
            {
                /* Shade the fixed header and its two icon actions. */
                color = _weather_sky_mix(WEATHER_COLOR_BACKGROUND, color, y * 256 / 14);
            }
            const int index = y * WEATHER_SKY_WIDTH + x;
            if (compact)
            {
                pixels[index] = _weather_sky_rgb565(color, 80U + _weather_sky_grain(x, y) * 3U / 8U);
            }
            else
            {
                ((uint32_t *)pixels)[index] = color;
            }
        }
    }
    if (overview && !muted)
    {
        _weather_sky_particles(pixels, compact, selection);
    }
    if (!compact)
    {
        weather_background_expand((uint32_t *)pixels, width, height, swapped);
    }
}

/* Fixed blue-noise ranks in panel coordinates. Opposing green and red/blue
 * thresholds temper brightness variation in the dark sky. */
static const uint8_t s_sky_noise[16][16] =
{
    {  63, 185,  48, 250, 193,  90, 122, 202, 143,  78, 190, 157, 201,  81, 179, 141 },
    { 158, 234, 113, 156,   3, 142, 223,  16, 170,  43, 251,  25, 102,  47, 246,  30 },
    {  95,  13,  80, 219,  66, 181,  50, 109, 236,  91, 131,  62, 226, 166, 118, 209 },
    { 178, 127, 194,  35, 112, 242,  82, 206, 151,  10, 216, 176, 138,   8,  74,  38 },
    { 238,  55, 212, 135, 159,  11, 173,  34,  67, 196, 110,  32,  85, 244, 198, 149 },
    {   0, 169,  92,  23, 229,  96, 133, 249, 116, 161,  49, 220, 183, 125,  52, 105 },
    {  77, 123, 254,  68, 203,  51, 192,  79,   1, 232,  88, 146,  65,  17, 228, 187 },
    { 233, 147,  40, 172, 119, 155,  27, 214, 136, 188,  19, 252, 104, 171, 140,  33 },
    { 199,  14, 218,  99,   6, 245,  64, 167,  97,  58, 121, 197,  39, 210,  93,  60 },
    { 165, 111,  56, 189, 211,  89, 126, 235,  36, 224, 162,  76, 154,   5, 243, 132 },
    {  84, 247, 139,  73, 148,  45, 204,   9, 152, 106,  24, 215,  57, 115, 191,  21 },
    {  46, 174,  26, 230,  20, 164, 101, 180,  70, 248, 186, 130, 237, 175,  69, 221 },
    { 200, 124,  98, 184, 120, 253,  53, 217, 137,  44,  86,  12,  94,  28, 108, 145 },
    {   4, 239,  37,  61, 207,   7,  83, 117,  18, 208, 177, 144, 205, 163, 255,  59 },
    {  87, 153, 213, 168, 107, 150, 182, 241, 160, 100,  54, 240,  72,  42, 134, 195 },
    { 227,  22, 129,  75,  29, 231,  41,  71,  31, 225, 114,   2, 128, 222,  15, 103 },
};

/* Round the horizontal RGB888 blend, then reserve headroom for dithering.
 * Scaling 255 to 248/252 keeps the brightest sample in RGB565 range. */
static uint32_t _weather_sky_horizontal(uint32_t a, uint32_t b, unsigned weight)
{
    const unsigned inverse = 32U - weight;
    uint32_t rb = (a & 0xFF00FFU) * inverse + (b & 0xFF00FFU) * weight + 0x100010U;
    uint32_t g = (a & 0x00FF00U) * inverse + (b & 0x00FF00U) * weight + 0x001000U;
    rb = ((rb >> 5) & 0xFF00FFU) * 249U + 0x800080U;
    g = ((g >> 5) & 0x00FF00U) * 253U + 0x008000U;
    return ((rb >> 8) & 0xFF00FFU) | ((g >> 8) & 0x00FF00U);
}

/* Keep the five fractional bits through the vertical blend. The quantization
 * steps are 256 for red/blue and 128 for green in this fixed-point scale. */
static uint16_t _weather_sky_vertical(uint32_t a, uint32_t b, unsigned weight, unsigned noise)
{
    const unsigned inverse = 32U - weight;
    const uint32_t rb = (a & 0xFF00FFU) * inverse + (b & 0xFF00FFU) * weight + noise * 0x10001U;
    const uint32_t g = (a & 0x00FF00U) * inverse + (b & 0x00FF00U) * weight + ((255U - noise) << 7);
    return (uint16_t)(((rb >> 13) & 0xF800U) | ((g >> 10) & 0x07E0U) | ((rb >> 8) & 31U));
}

static unsigned _weather_sky_weight(unsigned position)
{
    /* Round the 16-bit fractional part to the nearest 1/32. */
    return ((position & 0xFFFFU) + 1024U) >> 11;
}

typedef struct weather_sky_layout
{
    size_t source_offset;
    size_t rows_offset;
    unsigned u;
    unsigned v;
    unsigned step;
    int last_row;
} weather_sky_layout_t;

static size_t _weather_sky_layout(int width, int height, weather_sky_layout_t *layout)
{
    /* LVGL stores stride and height in 16 bits. */
    if (width < WEATHER_SKY_WIDTH || width > UINT16_MAX / 2 ||
            height <= 0 || height > UINT16_MAX || width * height <= WEATHER_SKY_PIXELS)
    {
        return 0;
    }
    const uint64_t image = (uint64_t)width * height * sizeof(uint16_t);
    const uint64_t output = (image + 3U) & ~UINT64_C(3);
    /* Bottom-up expansion can reuse the source only when one RGB565 row
     * spans at least one RGB888 source row stored in 32-bit words. */
    const uint64_t source_offset = width < 2 * WEATHER_SKY_WIDTH ? output : 0;
    const uint64_t source_end = source_offset + WEATHER_SKY_PIXELS * sizeof(uint32_t);
    const uint64_t rows_offset = output > source_end ? output : source_end;
    const uint64_t total = rows_offset + 2U * width * sizeof(uint32_t);
    if (total > UINT32_MAX)
    {
        return 0;
    }
    /* Match the centered 103% cover and LVGL's 8-bit scale. */
    const int box_w = width * 103 / 100;
    const int box_h = height * 103 / 100;
    const int scale_x = box_w * 256 / WEATHER_SKY_WIDTH;
    const int scale_y = box_h * 256 / WEATHER_SKY_HEIGHT;
    const int scale = scale_x > scale_y ? scale_x : scale_y;
    const int crop_x = box_w / 2 - width / 2 -
                       (box_w - WEATHER_SKY_WIDTH * scale / 256) / 2;
    const int crop_y = box_h / 2 - height / 2 -
                       (box_h - WEATHER_SKY_HEIGHT * scale / 256) / 2;
    const unsigned step = (1U << 24) / scale;
    const unsigned last_column = ((crop_x + width - 1) * step >> 16) + 1U;
    const unsigned last_row = ((crop_y + height - 1) * step >> 16) + 1U;
    if (crop_x < 0 || crop_y < 0 || last_column >= WEATHER_SKY_WIDTH || last_row >= WEATHER_SKY_HEIGHT)
    {
        return 0;
    }
    layout->source_offset = source_offset;
    layout->rows_offset = rows_offset;
    layout->u = crop_x * step;
    layout->v = crop_y * step;
    layout->step = step;
    layout->last_row = last_row;
    return (size_t)total;
}

size_t weather_background_buffer_size(int width, int height)
{
    weather_sky_layout_t layout;
    return _weather_sky_layout(width, height, &layout);
}

void weather_background_expand(uint32_t *pixels, int width, int height, bool swapped)
{
    weather_sky_layout_t layout;
    if (pixels == NULL || _weather_sky_layout(width, height, &layout) == 0)
    {
        return;
    }
    /* Discard the top crop so expanding from the bottom never overwrites
     * unread source rows. Each source row is filtered horizontally once. */
    const int first = layout.v >> 16;
    int next = layout.last_row;
    uint32_t *texture = (uint32_t *)((uint8_t *)pixels + layout.source_offset);
    memmove(texture, pixels + first * WEATHER_SKY_WIDTH,
            (next - first + 1) * WEATHER_SKY_WIDTH * sizeof(*pixels));
    uint32_t *workspace = (uint32_t *)((uint8_t *)pixels + layout.rows_offset);
    uint32_t *rows[2] = {workspace, workspace + width};
    for (int y = height - 1; y >= 0; --y)
    {
        const unsigned v = layout.v + y * layout.step;
        const int top = v >> 16;
        while (next >= top)
        {
            const uint32_t *source = texture + (next - first) * WEATHER_SKY_WIDTH;
            uint32_t *row = rows[next & 1];
            unsigned u = layout.u;
            for (int x = 0; x < width; ++x, u += layout.step)
            {
                const unsigned left = u >> 16;
                row[x] = _weather_sky_horizontal(source[left], source[left + 1], _weather_sky_weight(u));
            }
            --next;
        }
        const uint32_t *a = rows[top & 1];
        const uint32_t *b = rows[(top + 1) & 1];
        const unsigned weight = _weather_sky_weight(v);
        /* Share a threshold across each aligned pixel pair so LVGL can
         * reuse the RGB565 blend under translucent panels on flat sky. */
        const uint8_t *noise = s_sky_noise[y & 15];
        uint16_t *dest = (uint16_t *)pixels + y * width;
        for (int x = 0; x < width; ++x)
        {
            const uint16_t pixel = _weather_sky_vertical(a[x], b[x], weight, noise[(x >> 1) & 15]);
            dest[x] = swapped ? __builtin_bswap16(pixel) : pixel;
        }
    }
}

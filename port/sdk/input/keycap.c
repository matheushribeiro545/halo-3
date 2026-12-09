#include "keycap.h"

#if defined(__clang__) && __clang_major__ < 20 && defined(__ELF__)
extern const unsigned char port_keycap_pack_data[];
__asm__(
    ".section .rodata.port_keycaps,\"a\",@progbits\n"
    ".p2align 2\n"
    "port_keycap_pack_data:\n"
    ".incbin \"keycaps.bin\"\n"
    ".previous\n");
#define pack port_keycap_pack_data
#else
static const _Alignas(4) unsigned char pack[] = {
#include "keycaps.inc"
};
#endif

static unsigned read_short(const unsigned char *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

PORT_MS_ABI unsigned port_keycap_character(const char *label, enum e_port_keycap_color color)
{
    if (!label || (unsigned)color >= k_keycap_color_count) return 0;
    const unsigned count = read_short(pack);
    const unsigned char *names = pack + 4 + read_short(pack + 2);
    for (unsigned i = 0; i < count; ++i)
        if (__builtin_strcmp(label, (const char *)names + i * 12) == 0)
            return k_keycap_first + color * k_keycap_stride + i;
    return 0;
}

PORT_MS_ABI const void *port_keycap_record(unsigned character, int line_height)
{
    unsigned id = character - k_keycap_first, color = id / k_keycap_stride, key = id % k_keycap_stride;
    const unsigned count = read_short(pack), strikes = read_short(pack + 2);
    if (color >= k_keycap_color_count || key >= count) return 0;
    unsigned strike = 0;
    while (strike + 1 < strikes && 2 * line_height > pack[4 + strike] + pack[5 + strike])
        ++strike;
    unsigned table = (4 + strikes + 12 * count + 3) & ~3u;
    const unsigned char *entry = pack + table + 4 * ((strike * k_keycap_color_count + color) * count + key);
    return pack + (read_short(entry) | read_short(entry + 2) << 16);
}

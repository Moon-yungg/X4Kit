// Built with libvorbis, as it looks into its own structures. Its header check lets a code book without dimensions through,
// and the decoder can divide by that number (codebook.c, vorbis_book_decodevs_add), libvorbis 1.3.7.
#include "vorbis/codec.h"
#include "codec_internal.h"

int x4_vorbis_books_sound(const vorbis_info* info) {
    const codec_setup_info* setup = info ? info->codec_setup : 0;
    if (!setup) return 0;
    for (int i = 0; i < setup->books; ++i)
        if (!setup->book_param[i] || setup->book_param[i]->dim < 1) return 0;
    return 1;
}

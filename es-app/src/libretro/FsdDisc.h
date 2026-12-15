//  SPDX-License-Identifier: MIT
//
//  games247
//  FsdDisc.h
//
//  BBC Micro .fsd disc images (copy-protected originals) for the MAME core. MAME's .fsd
//  loader builds tracks of unreadable sectors from the sector size code in the file and no
//  data, and copy-protected discs such as Arcadians hold nonsense size codes there, so
//  loading them corrupts memory and crashes games247 (on some starts, not all). The disc is
//  handed to MAME as a copy with those tracks unformatted, which reads as unreadable to the
//  protection checks just as before.
//

#ifndef ES_APP_LIBRETRO_FSD_DISC_H
#define ES_APP_LIBRETRO_FSD_DISC_H

#include <cstdint>
#include <string>
#include <vector>

namespace FsdDisc
{
    // Rewrites an .fsd image with every track of unreadable sectors as an unformatted track.
    // Returns the number of tracks changed (0 leaves output empty), or -1 if the image isn't
    // a whole .fsd file.
    int makeSafe(const std::vector<uint8_t>& image, std::vector<uint8_t>& output);

    // For a MAME command line with -flop1 "<file>" where the file is an .fsd disc or a zip
    // holding one, writes a safe copy (see makeSafe) to the app data tmp folder and returns
    // the command line pointing at it. Otherwise returns the command line as it is.
    std::string safeContentArgument(const std::string& argument);
} // namespace FsdDisc

#endif // ES_APP_LIBRETRO_FSD_DISC_H

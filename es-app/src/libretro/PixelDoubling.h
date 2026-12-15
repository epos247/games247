//  SPDX-License-Identifier: MIT
//
//  games247
//  PixelDoubling.h
//
//  Undoes pixel doubling in a core's picture before the CRT filter. MAME draws some machines
//  with every pixel repeated (BBC Micro game screens are 640 wide whatever the mode). The
//  filter takes its scanlines and softness from the size of the picture, so it looks blocky
//  on those. Only exact repeats are dropped.
//

#ifndef ES_APP_LIBRETRO_PIXEL_DOUBLING_H
#define ES_APP_LIBRETRO_PIXEL_DOUBLING_H

#include <cstdint>
#include <vector>

class PixelDoubling
{
public:
    // Looks at a frame (4 bytes per pixel). Returns true if it has repeated pixels to drop, in
    // which case pixels(), width() and height() are the smaller picture.
    bool process(const std::vector<uint8_t>& frame, unsigned int width, unsigned int height);

    const std::vector<uint8_t>& pixels() const { return mPixels; }
    unsigned int width() const { return mWidth; }
    unsigned int height() const { return mHeight; }

private:
    // How many times each pixel is repeated along one axis.
    struct Axis {
        unsigned int used {1};
        unsigned int candidate {1};
        int steadyFrames {0};

        void update(unsigned int found, bool fresh);
    };

    std::vector<uint8_t> mPixels;
    unsigned int mWidth {0};
    unsigned int mHeight {0};
    unsigned int mSourceWidth {0};
    unsigned int mSourceHeight {0};
    // No picture has been drawn yet at this size.
    bool mFresh {true};
    Axis mColumns;
    Axis mRows;
};

#endif // ES_APP_LIBRETRO_PIXEL_DOUBLING_H

//  SPDX-License-Identifier: MIT
//
//  games247
//  PixelDoubling.cpp
//
//  Undoes pixel doubling in a core's picture before the CRT filter (see PixelDoubling.h).
//

#include "libretro/PixelDoubling.h"

#include <cstring>

namespace
{
    // The picture is never made smaller than this, about what a home computer or console
    // showed on a TV. Any smaller and the filter would blur big pixels into each other.
    constexpr unsigned int MIN_WIDTH {256};
    constexpr unsigned int MIN_HEIGHT {200};
    constexpr unsigned int MAX_FACTOR {4};
    // Frames that have to agree before a picture that showed finer detail is made smaller
    // (about ten seconds), so the look doesn't change back and forth.
    constexpr int STEADY_FRAMES {600};

    bool columnsRepeat(const uint32_t* pixels,
                       unsigned int width,
                       unsigned int height,
                       unsigned int factor)
    {
        for (unsigned int y {0}; y < height; ++y) {
            const uint32_t* row {pixels + static_cast<size_t>(y) * width};
            for (unsigned int x {0}; x < width; x += factor) {
                for (unsigned int i {1}; i < factor; ++i) {
                    if (row[x + i] != row[x])
                        return false;
                }
            }
        }
        return true;
    }

    bool rowsRepeat(const uint32_t* pixels,
                    unsigned int width,
                    unsigned int height,
                    unsigned int factor)
    {
        for (unsigned int y {0}; y < height; y += factor) {
            const uint32_t* row {pixels + static_cast<size_t>(y) * width};
            for (unsigned int i {1}; i < factor; ++i) {
                if (std::memcmp(row, row + static_cast<size_t>(i) * width,
                                static_cast<size_t>(width) * 4) != 0)
                    return false;
            }
        }
        return true;
    }
} // namespace

void PixelDoubling::Axis::update(unsigned int found, bool fresh)
{
    if (fresh) {
        used = found;
        candidate = found;
        steadyFrames = 0;
        return;
    }
    // Detail that the current factor would lose shows straight away.
    if (found % used != 0)
        used = found;
    if (found <= used) {
        steadyFrames = 0;
        return;
    }
    if (found != candidate) {
        candidate = found;
        steadyFrames = 0;
    }
    if (++steadyFrames >= STEADY_FRAMES) {
        used = found;
        steadyFrames = 0;
    }
}

bool PixelDoubling::process(const std::vector<uint8_t>& frame,
                            unsigned int width,
                            unsigned int height)
{
    const size_t count {static_cast<size_t>(width) * height};
    if (count == 0 || frame.size() < count * 4)
        return false;
    if (width != mSourceWidth || height != mSourceHeight) {
        mSourceWidth = width;
        mSourceHeight = height;
        mFresh = true;
        mColumns = Axis {};
        mRows = Axis {};
    }

    const uint32_t* source {reinterpret_cast<const uint32_t*>(frame.data())};
    // A picture of one colour says nothing about the pixels.
    bool blank {true};
    for (size_t i {1}; i < count && blank; ++i)
        blank = source[i] == source[0];
    if (!blank) {
        unsigned int columns {1};
        unsigned int rows {1};
        for (unsigned int factor {MAX_FACTOR}; factor > 1 && columns == 1; --factor) {
            if (width % factor == 0 && width / factor >= MIN_WIDTH &&
                columnsRepeat(source, width, height, factor))
                columns = factor;
        }
        for (unsigned int factor {MAX_FACTOR}; factor > 1 && rows == 1; --factor) {
            if (height % factor == 0 && height / factor >= MIN_HEIGHT &&
                rowsRepeat(source, width, height, factor))
                rows = factor;
        }
        mColumns.update(columns, mFresh);
        mRows.update(rows, mFresh);
        mFresh = false;
    }

    if (mColumns.used == 1 && mRows.used == 1)
        return false;

    mWidth = width / mColumns.used;
    mHeight = height / mRows.used;
    mPixels.resize(static_cast<size_t>(mWidth) * mHeight * 4);
    uint32_t* target {reinterpret_cast<uint32_t*>(mPixels.data())};
    for (unsigned int y {0}; y < mHeight; ++y) {
        const uint32_t* row {source + static_cast<size_t>(y) * mRows.used * width};
        for (unsigned int x {0}; x < mWidth; ++x)
            *target++ = row[static_cast<size_t>(x) * mColumns.used];
    }
    return true;
}

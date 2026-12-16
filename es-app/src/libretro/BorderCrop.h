//  SPDX-License-Identifier: MIT
//
//  games247
//  BorderCrop.h
//
//  Crops a home computer's border, but only where the game leaves it empty. The GX4000 and
//  CPC Plus can draw right out to the edges, and a fixed crop would cut that off.
//

#ifndef ES_APP_LIBRETRO_BORDER_CROP_H
#define ES_APP_LIBRETRO_BORDER_CROP_H

#include <cstdint>
#include <vector>

class BorderCrop
{
public:
    // The order of the arrays below.
    enum Edge { TOP, BOTTOM, LEFT, RIGHT };

    // The machine's normal screen within the frame. Never crops further in than this.
    void setScreen(int width, int height, int x, int y);
    bool isActive() const { return mScreenWidth > 0 && mScreenHeight > 0; }

    // Looks at a new frame (4 bytes per pixel).
    void update(const std::vector<uint8_t>& frame, int width, int height);
    // Eases the crop shown towards the one aimed for. Call once for each picture shown.
    void ease();

    // True if the crop is for a frame of this size.
    bool isFor(int width, int height) const
    {
        return isActive() && width > 0 && height > 0 && width == mWidth && height == mHeight;
    }
    // Rows or columns to leave off an edge: aimed for, and shown.
    int target(Edge edge) const { return mTarget[edge]; }
    float shown(Edge edge) const { return mShown[edge]; }

private:
    int mScreenWidth {0};
    int mScreenHeight {0};
    int mScreenX {0};
    int mScreenY {0};
    int mWidth {0};
    int mHeight {0};
    int mTarget[4] {};
    float mShown[4] {};
    // The smallest border seen in each of the last few half seconds, the newest at mPeriod.
    static constexpr int PERIODS {6};
    int mSmallest[4][PERIODS] {};
    int mPeriod {0};
    int mPeriodFrames {0};
};

#endif // ES_APP_LIBRETRO_BORDER_CROP_H

//  SPDX-License-Identifier: MIT
//
//  games247
//  BorderCrop.h
//
//  Crops a home computer's border, but not where the game keeps a picture there. The GX4000
//  and CPC Plus can draw right out to the edges, and a fixed crop would cut that off.
//
//  The crop is meant to stay still, much like the C64 core's: something passing through the
//  border doesn't open it, only a picture that's there about half the time or more. An edge
//  that keeps opening waits longer and longer before it's cropped again.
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
    // With keepSidesCropped, only the top and bottom follow the game.
    void setScreen(int width, int height, int x, int y, bool keepSidesCropped);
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
    bool mKeepSidesCropped {false};
    int mWidth {0};
    int mHeight {0};
    int mTarget[4] {};
    float mShown[4] {};
    // The border found in the last couple of seconds of frames, the next one going to mNext.
    static constexpr int HISTORY {100};
    int mFound[4][HISTORY] {};
    int mNext {0};
    // For how many frames the border has been larger than the crop, and the smallest it was.
    int mSteadyFrames[4] {};
    int mCandidate[4] {};
    // How many times the edge has opened.
    int mOpened[4] {};
};

#endif // ES_APP_LIBRETRO_BORDER_CROP_H

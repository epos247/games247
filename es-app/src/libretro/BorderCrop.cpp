//  SPDX-License-Identifier: MIT
//
//  games247
//  BorderCrop.cpp
//
//  Crops a home computer's border where the game leaves it empty (see BorderCrop.h).
//

#include "libretro/BorderCrop.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace
{
    // Frames an edge has to count as empty before it's cropped again: 2 seconds the first time,
    // for a title screen followed by the game, then 20 seconds, then a minute. It takes about
    // a second of empty frames to start counting.
    constexpr int STEADY_FRAMES[] {100, 1000, 3000};
    constexpr int MIN_BORDER {8};
    // The crop moves in steps of this many pixels, so a picture that scrolls up and down in
    // the border doesn't keep moving it.
    constexpr int STEP {8};
} // namespace

void BorderCrop::setScreen(int width, int height, int x, int y, bool keepSidesCropped)
{
    mScreenWidth = width;
    mScreenHeight = height;
    mScreenX = x;
    mScreenY = y;
    mKeepSidesCropped = keepSidesCropped;
    mWidth = 0;
    mHeight = 0;
}

void BorderCrop::update(const std::vector<uint8_t>& frame, int width, int height)
{
    if (!isActive() || width <= 0 || height <= 0 ||
        frame.size() < static_cast<size_t>(width) * height * 4)
        return;

    const int limits[4] {std::clamp(mScreenY, 0, height / 2),
                         std::clamp(height - mScreenY - mScreenHeight, 0, height / 2),
                         std::clamp(mScreenX, 0, width / 2),
                         std::clamp(width - mScreenX - mScreenWidth, 0, width / 2)};
    // A new size starts with the whole border cropped.
    if (width != mWidth || height != mHeight) {
        mWidth = width;
        mHeight = height;
        for (int edge {0}; edge < 4; ++edge) {
            mTarget[edge] = limits[edge];
            mShown[edge] = static_cast<float>(limits[edge]);
            std::fill(std::begin(mFound[edge]), std::end(mFound[edge]), limits[edge]);
            mSteadyFrames[edge] = 0;
            mOpened[edge] = 0;
        }
        mNext = 0;
    }

    const auto same = [&frame, width](int x1, int x2, int y) {
        const uint8_t* row {&frame[static_cast<size_t>(y) * width * 4]};
        // Not the fourth byte, which isn't part of the colour.
        return std::memcmp(row + x1 * 4, row + x2 * 4, 3) == 0;
    };
    // An empty row is one colour from side to side. Each row is looked at by itself, as games
    // change the border's colour on the way down the screen.
    // With the sides cropped anyway, what's in them doesn't matter.
    const int firstX {mKeepSidesCropped ? limits[LEFT] : 0};
    const int endX {mKeepSidesCropped ? width - limits[RIGHT] : width};
    const auto rowEmpty = [&same, firstX, endX](int y) {
        for (int x {firstX + 1}; x < endX; ++x) {
            if (!same(firstX, x, y))
                return false;
        }
        return true;
    };
    int empty[4] {};
    while (empty[TOP] < height && rowEmpty(empty[TOP]))
        ++empty[TOP];
    // A blank picture (a fade, a loading screen) says nothing about the border.
    if (empty[TOP] >= height)
        return;
    while (empty[BOTTOM] < limits[BOTTOM] && rowEmpty(height - 1 - empty[BOTTOM]))
        ++empty[BOTTOM];
    // An empty column has the colour of the frame's edge in every row.
    const auto columnEmpty = [&same, height](int x, int edgeX) {
        for (int y {0}; y < height; ++y) {
            if (!same(x, edgeX, y))
                return false;
        }
        return true;
    };
    if (mKeepSidesCropped) {
        empty[LEFT] = limits[LEFT];
        empty[RIGHT] = limits[RIGHT];
    }
    while (empty[LEFT] < limits[LEFT] && columnEmpty(empty[LEFT], 0))
        ++empty[LEFT];
    while (empty[RIGHT] < limits[RIGHT] && columnEmpty(width - 1 - empty[RIGHT], width - 1))
        ++empty[RIGHT];

    for (int edge {0}; edge < 4; ++edge) {
        // The whole border, or whole steps of it. A few pixels are only the game's own picture
        // happening to be one colour there.
        int found {limits[edge]};
        if (empty[edge] < limits[edge])
            found = empty[edge] < MIN_BORDER ? 0 : empty[edge] / STEP * STEP;
        mFound[edge][mNext] = found;

        // What the border has been for at least half of the time lately.
        int sorted[HISTORY];
        std::copy(std::begin(mFound[edge]), std::end(mFound[edge]), std::begin(sorted));
        std::nth_element(std::begin(sorted), std::begin(sorted) + HISTORY / 2, std::end(sorted));
        const int usual {sorted[HISTORY / 2]};
        if (usual < mTarget[edge]) {
            // The game keeps a picture there: show it.
            mTarget[edge] = usual;
            mSteadyFrames[edge] = 0;
            ++mOpened[edge];
            continue;
        }
        if (usual <= mTarget[edge]) {
            mSteadyFrames[edge] = 0;
            continue;
        }
        mCandidate[edge] =
            mSteadyFrames[edge] == 0 ? usual : std::min(mCandidate[edge], usual);
        const int waits {static_cast<int>(std::size(STEADY_FRAMES))};
        if (++mSteadyFrames[edge] >= STEADY_FRAMES[std::clamp(mOpened[edge] - 1, 0, waits - 1)]) {
            mTarget[edge] = mCandidate[edge];
            mSteadyFrames[edge] = 0;
        }
    }
    mNext = (mNext + 1) % HISTORY;
}

void BorderCrop::ease()
{
    for (int edge {0}; edge < 4; ++edge) {
        const float target {static_cast<float>(mTarget[edge])};
        mShown[edge] += (target - mShown[edge]) * 0.15f;
        if (std::abs(target - mShown[edge]) < 0.05f)
            mShown[edge] = target;
    }
}

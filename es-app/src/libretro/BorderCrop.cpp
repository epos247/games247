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
    // Half a second. An edge has to stay empty for PERIODS of these before it's cropped again
    // after the game drew there, so the picture doesn't keep zooming in and out.
    constexpr int PERIOD_FRAMES {25};
    constexpr int MIN_BORDER {8};
} // namespace

void BorderCrop::setScreen(int width, int height, int x, int y)
{
    mScreenWidth = width;
    mScreenHeight = height;
    mScreenX = x;
    mScreenY = y;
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
            std::fill(std::begin(mSmallest[edge]), std::end(mSmallest[edge]), limits[edge]);
        }
        mPeriod = 0;
        mPeriodFrames = 0;
    }

    const auto same = [&frame, width](int x1, int x2, int y) {
        const uint8_t* row {&frame[static_cast<size_t>(y) * width * 4]};
        // Not the fourth byte, which isn't part of the colour.
        return std::memcmp(row + x1 * 4, row + x2 * 4, 3) == 0;
    };
    // An empty row is one colour from side to side. Each row is looked at by itself, as games
    // change the border's colour on the way down the screen.
    const auto rowEmpty = [&same, width](int y) {
        for (int x {1}; x < width; ++x) {
            if (!same(0, x, y))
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
    while (empty[LEFT] < limits[LEFT] && columnEmpty(empty[LEFT], 0))
        ++empty[LEFT];
    while (empty[RIGHT] < limits[RIGHT] && columnEmpty(width - 1 - empty[RIGHT], width - 1))
        ++empty[RIGHT];

    const bool periodDone {++mPeriodFrames >= PERIOD_FRAMES};
    for (int edge {0}; edge < 4; ++edge) {
        // A few pixels are only the game's own picture happening to be one colour there.
        const int found {empty[edge] < MIN_BORDER ? 0 : std::min(empty[edge], limits[edge])};
        int& smallest {mSmallest[edge][mPeriod]};
        smallest = std::min(smallest, found);
        // The game draws into the cropped part: show it straight away.
        mTarget[edge] = std::min(mTarget[edge], found);
        if (periodDone) {
            mTarget[edge] = std::max(mTarget[edge], *std::min_element(std::begin(mSmallest[edge]),
                                                                      std::end(mSmallest[edge])));
        }
    }
    if (periodDone) {
        mPeriodFrames = 0;
        mPeriod = (mPeriod + 1) % PERIODS;
        for (int edge {0}; edge < 4; ++edge)
            mSmallest[edge][mPeriod] = limits[edge];
    }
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

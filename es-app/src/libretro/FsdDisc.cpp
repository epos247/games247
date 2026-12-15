//  SPDX-License-Identifier: MIT
//
//  games247
//  FsdDisc.cpp
//
//  BBC Micro .fsd disc images for the MAME core (see FsdDisc.h).
//

#include "libretro/FsdDisc.h"

#include "Log.h"
#include "libretro/CoreManager.h"
#include "utils/FileSystemUtil.h"
#include "utils/StringUtil.h"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace FsdDisc
{
    int makeSafe(const std::vector<uint8_t>& image, std::vector<uint8_t>& output)
    {
        // "FSD", 5 bytes of date and creator, a zero-terminated title, the last track number,
        // then per track: track number, sector count and (with sectors) a readable flag and
        // the sectors. Readable sectors have 4 ID bytes, a size code, an error code and data;
        // unreadable ones only the 4 ID bytes.
        output.clear();
        const size_t size {image.size()};
        if (size < 9 || image[0] != 'F' || image[1] != 'S' || image[2] != 'D')
            return -1;
        size_t pos {8};
        while (pos < size && image[pos] != 0)
            ++pos;
        ++pos;
        if (pos >= size)
            return -1;
        const int tracks {image[pos] + 1};
        ++pos;

        std::vector<uint8_t> result(image.begin(), image.begin() + static_cast<long>(pos));
        int changed {0};
        for (int track {0}; track < tracks; ++track) {
            if (pos + 2 > size)
                return -1;
            const uint8_t number {image[pos]};
            const uint8_t sectors {image[pos + 1]};
            const size_t start {pos};
            pos += 2;
            if (sectors == 0) {
                result.insert(result.end(), image.begin() + static_cast<long>(start),
                              image.begin() + static_cast<long>(pos));
                continue;
            }
            if (pos >= size)
                return -1;
            const bool readable {image[pos] == 0xff};
            ++pos;
            for (int sector {0}; sector < sectors; ++sector) {
                pos += 4;
                if (readable) {
                    if (pos + 2 > size || image[pos] > 7)
                        return -1;
                    pos += 2 + (static_cast<size_t>(128) << image[pos]);
                }
                if (pos > size)
                    return -1;
            }
            if (readable) {
                result.insert(result.end(), image.begin() + static_cast<long>(start),
                              image.begin() + static_cast<long>(pos));
            }
            else {
                result.push_back(number);
                result.push_back(0);
                ++changed;
            }
        }
        if (changed > 0)
            output = std::move(result);
        return changed;
    }

    std::string safeContentArgument(const std::string& argument)
    {
        const std::string flag {"-flop1 \""};
        const size_t flagPos {argument.find(flag)};
        if (flagPos == std::string::npos)
            return argument;
        const size_t pathStart {flagPos + flag.size()};
        const size_t pathEnd {argument.find('"', pathStart)};
        if (pathEnd == std::string::npos)
            return argument;
        const std::string path {argument.substr(pathStart, pathEnd - pathStart)};
        const std::string extension {
            Utils::String::toLower(Utils::FileSystem::getExtension(path))};
        if (extension != ".fsd" && extension != ".zip")
            return argument;

        const std::string directory {Utils::FileSystem::getAppDataDirectory() + "/tmp/fsd_disc"};
        Utils::FileSystem::removeDirectory(directory, true);
        Utils::FileSystem::createDirectory(directory);
        std::string fsdPath {path};
        if (extension == ".zip") {
            const std::string unpacked {directory + "/unpacked"};
            if (CoreManager::extractArchive(path, unpacked) != 0)
                return argument;
            // MAME opens the first file of the zip, so take the first .fsd in name order
            // only when the zip holds nothing else.
            std::vector<std::string> files;
            for (const std::string& file : Utils::FileSystem::getDirContent(unpacked, true)) {
                if (Utils::FileSystem::isRegularFile(file))
                    files.emplace_back(file);
            }
            if (files.size() != 1 ||
                Utils::String::toLower(Utils::FileSystem::getExtension(files.front())) !=
                    ".fsd")
                return argument;
            fsdPath = files.front();
        }

        std::ifstream input {fsdPath, std::ios::binary};
        if (!input)
            return argument;
        const std::vector<uint8_t> image {std::istreambuf_iterator<char>(input),
                                          std::istreambuf_iterator<char>()};
        std::vector<uint8_t> safe;
        const int changed {makeSafe(image, safe)};
        if (changed <= 0)
            return argument;

        const std::string safePath {directory + "/" + Utils::FileSystem::getStem(fsdPath) +
                                    ".fsd"};
        std::ofstream output {safePath, std::ios::binary};
        output.write(reinterpret_cast<const char*>(safe.data()),
                     static_cast<std::streamsize>(safe.size()));
        output.close();
        if (!output)
            return argument;
        LOG(LogInfo) << "FsdDisc: " << changed
                     << " unreadable track(s) of the disc are given to MAME as unformatted, "
                        "since MAME can crash loading them: "
                     << safePath;
        return argument.substr(0, pathStart) + Utils::FileSystem::getPreferredPath(safePath) +
               argument.substr(pathEnd);
    }
} // namespace FsdDisc

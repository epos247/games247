//  SPDX-License-Identifier: MIT
//
//  ES-DE Frontend
//  MameNames.cpp
//
//  Provides expanded game names based on short MAME name arguments. Also contains
//  functions to check whether a passed argument is a MAME BIOS or a MAME device.
//  The data sources are stored as the files mamebioses.xml, mamedevices.xml and mamenames.xml.
//

#include "MameNames.h"

#include "Log.h"
#include "resources/ResourceManager.h"
#include "utils/FileSystemUtil.h"

#include <pugixml.hpp>
#include <string.h>

MameNames& MameNames::getInstance()
{
    static MameNames instance;
    return instance;
}

MameNames::MameNames()
{
    std::string xmlpath {ResourceManager::getInstance().getResourcePath(":/MAME/mamenames.xml")};

    if (!Utils::FileSystem::exists(xmlpath))
        return;

    pugi::xml_document doc;

#if defined(_WIN64)
    LOG(LogInfo) << "Parsing MAME names file \"" << Utils::String::replace(xmlpath, "/", "\\")
                 << "\"...";
    pugi::xml_parse_result result {
        doc.load_file(Utils::String::stringToWideString(xmlpath).c_str())};
#else
    LOG(LogInfo) << "Parsing MAME names file \"" << xmlpath << "\"...";
    pugi::xml_parse_result result {doc.load_file(xmlpath.c_str())};
#endif

    if (!result) {
        LOG(LogError) << "Error parsing MAME names file \"" << xmlpath
                      << "\": " << result.description();
        return;
    }

    {
        // This adds support for a root tag to make the MAME resource files fully XML-compliant.
        // Backward compatibility is maintained for the legacy XML format as some users may have
        // customized MAME resource files that are missing the root tags.
        const pugi::xml_node& root {doc.child("mamenames")};
        if (root != nullptr) {
            for (pugi::xml_node gameNode {root.child("game")}; gameNode;
                 gameNode = gameNode.next_sibling("game")) {
                mNamePairs[gameNode.child("mamename").text().get()] =
                    gameNode.child("realname").text().get();
                // games247: the parent set of a clone.
                if (gameNode.child("cloneof"))
                    mParents[gameNode.child("mamename").text().get()] =
                        gameNode.child("cloneof").text().get();
            }
        }
        else {
            for (pugi::xml_node gameNode {doc.child("game")}; gameNode;
                 gameNode = gameNode.next_sibling("game")) {
                mNamePairs[gameNode.child("mamename").text().get()] =
                    gameNode.child("realname").text().get();
                // games247: the parent set of a clone.
                if (gameNode.child("cloneof"))
                    mParents[gameNode.child("mamename").text().get()] =
                        gameNode.child("cloneof").text().get();
            }
        }
    }

    // Read BIOS file.
    xmlpath = ResourceManager::getInstance().getResourcePath(":/MAME/mamebioses.xml");

    if (!Utils::FileSystem::exists(xmlpath))
        return;

#if defined(_WIN64)
    LOG(LogInfo) << "Parsing MAME BIOSes file \"" << Utils::String::replace(xmlpath, "/", "\\")
                 << "\"...";
    result = doc.load_file(Utils::String::stringToWideString(xmlpath).c_str());
#else
    LOG(LogInfo) << "Parsing MAME BIOSes file \"" << xmlpath << "\"...";
    result = doc.load_file(xmlpath.c_str());
#endif

    if (!result) {
        LOG(LogError) << "Error parsing MAME BIOSes file \"" << xmlpath
                      << "\": " << result.description();
        return;
    }

    {
        const pugi::xml_node& root {doc.child("mamebioses")};
        if (root != nullptr) {
            for (pugi::xml_node biosNode {root.child("bios")}; biosNode;
                 biosNode = biosNode.next_sibling("bios")) {
                std::string bios = biosNode.text().get();
                mMameBioses.emplace_back(bios);
            }
        }
        else {
            for (pugi::xml_node biosNode {doc.child("bios")}; biosNode;
                 biosNode = biosNode.next_sibling("bios")) {
                std::string bios = biosNode.text().get();
                mMameBioses.emplace_back(bios);
            }
        }
    }

    // Read device file.
    xmlpath = ResourceManager::getInstance().getResourcePath(":/MAME/mamedevices.xml");

    if (!Utils::FileSystem::exists(xmlpath))
        return;

#if defined(_WIN64)
    LOG(LogInfo) << "Parsing MAME devices file \"" << Utils::String::replace(xmlpath, "/", "\\")
                 << "\"...";
    result = doc.load_file(Utils::String::stringToWideString(xmlpath).c_str());
#else
    LOG(LogInfo) << "Parsing MAME devices file \"" << xmlpath << "\"...";
    result = doc.load_file(xmlpath.c_str());
#endif

    if (!result) {
        LOG(LogError) << "Error parsing MAME devices file \"" << xmlpath
                      << "\": " << result.description();
        return;
    }

    {
        const pugi::xml_node& root {doc.child("mamedevices")};
        if (root != nullptr) {
            for (pugi::xml_node deviceNode {root.child("device")}; deviceNode;
                 deviceNode = deviceNode.next_sibling("device")) {
                std::string device {deviceNode.text().get()};
                mMameDevices.emplace_back(device);
            }
        }
        else {
            for (pugi::xml_node deviceNode {doc.child("device")}; deviceNode;
                 deviceNode = deviceNode.next_sibling("device")) {
                std::string device {deviceNode.text().get()};
                mMameDevices.emplace_back(device);
            }
        }
    }
}

std::string MameNames::getSoftwareName(const std::string& system, const std::string& setName)
{
    if (!mSoftwareNamesLoaded) {
        mSoftwareNamesLoaded = true;
        const std::string xmlpath {
            ResourceManager::getInstance().getResourcePath(":/MAME/mamesoftware.xml")};
        if (Utils::FileSystem::exists(xmlpath)) {
            pugi::xml_document doc;
#if defined(_WIN64)
            const pugi::xml_parse_result result {
                doc.load_file(Utils::String::stringToWideString(xmlpath).c_str())};
#else
            const pugi::xml_parse_result result {doc.load_file(xmlpath.c_str())};
#endif
            if (!result) {
                LOG(LogError) << "Error parsing MAME software names file \"" << xmlpath
                              << "\": " << result.description();
            }
            else {
                for (const pugi::xml_node& systemNode :
                     doc.child("mamesoftware").children("system")) {
                    auto& names = mSoftwareNames[systemNode.attribute("name").as_string()];
                    for (const pugi::xml_node& gameNode : systemNode.children("game"))
                        names[gameNode.attribute("name").as_string()] = gameNode.text().get();
                }
            }
        }
    }
    const auto systemIt = mSoftwareNames.find(system);
    if (systemIt == mSoftwareNames.cend())
        return "";
    const auto nameIt = systemIt->second.find(Utils::String::toLower(setName));
    return nameIt == systemIt->second.cend() ? "" : nameIt->second;
}

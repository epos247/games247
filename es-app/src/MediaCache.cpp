//  SPDX-License-Identifier: MIT
//
//  games247
//  MediaCache.cpp
//
//  Scraped media shared between computers through the FTP storage.
//

#include "MediaCache.h"

#include "FileData.h"
#include "FtpStorage.h"
#include "Log.h"
#include "Settings.h"
#include "SystemData.h"
#include "utils/FileSystemUtil.h"
#include "utils/LocalizationUtil.h"
#include "utils/PlatformUtil.h"
#include "utils/StringUtil.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

namespace
{
    using Clock = std::chrono::steady_clock;

    constexpr char MEDIA_FOLDER[] {"scraped_media"};
    // Another computer may add media, so a system's listing is fetched again after a while.
    constexpr std::chrono::minutes LISTING_AGE {30};
    // After a failure, don't make every game wait for a server that isn't answering.
    constexpr std::chrono::minutes PAUSE_AFTER_FAILURE {5};
    constexpr int MAX_UPLOAD_FAILURES {3};

    struct MediaType {
        const char* folder;
        const char* setting;
    };
    // The order they're downloaded in: pictures, then the video and the manual.
    constexpr MediaType MEDIA_TYPES[] {
        {"miximages", "MiximageGenerate"},       {"screenshots", "ScrapeScreenshots"},
        {"covers", "ScrapeCovers"},              {"marquees", "ScrapeMarquees"},
        {"3dboxes", "Scrape3DBoxes"},            {"titlescreens", "ScrapeTitleScreens"},
        {"backcovers", "ScrapeBackCovers"},      {"physicalmedia", "ScrapePhysicalMedia"},
        {"fanart", "ScrapeFanArt"},              {"videos", "ScrapeVideos"},
        {"manuals", "ScrapeManuals"}};

    // Media is known by its path in the media folder without the file extension, such as
    // c64/covers/Uridium, as the extension depends on where it was scraped from.
    struct RemoteFile {
        std::string path;
        long long size {-1};
    };
    struct Listing {
        std::map<std::string, RemoteFile> files;
        Clock::time_point time;
    };

    struct Download {
        std::string mediaFolder;
        std::string system;
        std::string key;
        std::shared_ptr<MediaCache::Fetch> fetch;
    };
    struct Browse {
        std::string gamePath;
        std::string mediaFolder;
        std::string system;
        std::vector<std::string> keys;
    };
    struct Upload {
        std::string mediaFolder;
        std::string path;
        bool replace {false};
    };

    // Guards everything below.
    std::mutex mutex;
    std::condition_variable changed;
    FtpStorage::Account account;
    std::map<std::string, Listing> listings;
    Clock::time_point retryAt {};

    std::deque<Download> fetches;
    std::unique_ptr<Browse> browsing;
    std::set<std::string> arrived;
    std::set<std::string> forgotten;
    std::vector<std::string> types;

    // For uploading or downloading everything.
    std::string allMediaFolder;
    std::deque<std::string> downloadSystems;
    std::deque<Download> downloads;
    bool downloadingAll {false};
    int downloadCount {0};
    int downloadFailures {0};

    std::deque<Upload> uploads;
    std::deque<std::string> uploadSystems;
    bool uploadingAll {false};
    int uploadCount {0};
    int uploadFailures {0};

    std::vector<std::string> messages;

    // Held while fetching a listing, so the workers don't both fetch the same one. The main
    // thread never waits for it.
    std::mutex listingMutex;

    std::atomic<bool> stopping {false};
    bool resumed {false};
    std::thread downloadThread;
    std::thread uploadThread;

    bool sameAccount(const FtpStorage::Account& a, const FtpStorage::Account& b)
    {
        return a.host == b.host && a.username == b.username && a.password == b.password &&
               a.path == b.path && a.allowSelfSigned == b.allowSelfSigned;
    }

    std::string pendingPath()
    {
        return Utils::FileSystem::getAppDataDirectory() + "/media_uploads.txt";
    }

    std::string withoutExtension(const std::string& path)
    {
        const std::string extension {Utils::FileSystem::getExtension(path)};
        return extension.size() > 1 && extension.size() < path.size() ?
                   path.substr(0, path.size() - extension.size()) :
                   path;
    }

    std::string systemOf(const std::string& path) { return path.substr(0, path.find('/')); }

    std::string typeOf(const std::string& path)
    {
        const size_t first {path.find('/')};
        if (first == std::string::npos)
            return "";
        const size_t second {path.find('/', first + 1)};
        return second == std::string::npos ? "" : path.substr(first + 1, second - first - 1);
    }

    std::vector<std::string> extensionsOf(const std::string& type)
    {
        if (type == "videos")
            return FileData::sVideoExtensions;
        if (type == "manuals")
            return {".pdf"};
        return FileData::sImageExtensions;
    }

    // Whether a path such as c64/covers/Uridium.png is media of a known type. Paths come from
    // the server too, so nothing that could lead out of the media folder gets through.
    bool isMediaPath(const std::string& path)
    {
        if (path.find_first_of("\\:\r\n") != std::string::npos)
            return false;
        for (const std::string& part : Utils::String::delimitedStringToVector(path, "/")) {
            if (part == "." || part == "..")
                return false;
        }
        const std::string type {typeOf(path)};
        if (std::none_of(std::begin(MEDIA_TYPES), std::end(MEDIA_TYPES),
                         [&type](const MediaType& known) { return type == known.folder; }))
            return false;
        const std::vector<std::string> extensions {extensionsOf(type)};
        return std::find(extensions.cbegin(), extensions.cend(),
                         Utils::String::toLower(Utils::FileSystem::getExtension(path))) !=
               extensions.cend();
    }

    bool existsLocally(const std::string& mediaFolder, const std::string& key)
    {
        for (const std::string& extension : extensionsOf(typeOf(key))) {
            if (Utils::FileSystem::exists(mediaFolder + key + extension))
                return true;
        }
        return false;
    }

    std::string remoteURL(const FtpStorage::Account& server, const std::string& path)
    {
        std::vector<std::string> parts {MEDIA_FOLDER};
        for (const std::string& part : Utils::String::delimitedStringToVector(path, "/"))
            parts.emplace_back(part);
        return FtpStorage::buildURL(server, parts, false);
    }

    // The game's media path for a type, without the file extension.
    std::string keyFor(FileData* game, const std::string& type)
    {
        std::string subFolders;
        const std::string& startPath {game->getSystem()->getSystemEnvData()->mStartPath};
        if (startPath != "")
            subFolders = Utils::String::replace(Utils::FileSystem::getParent(game->getPath()),
                                                startPath, "");
        return game->getSystem()->getName() + "/" + type + subFolders + "/" +
               game->getDisplayName();
    }

    // Call with the mutex held.
    void savePending()
    {
        if (uploads.empty()) {
            if (Utils::FileSystem::exists(pendingPath()))
                Utils::FileSystem::removeFile(pendingPath());
            return;
        }
#if defined(_WIN64)
        std::ofstream file {Utils::String::stringToWideString(pendingPath()).c_str(),
                            std::ios::binary | std::ios::trunc};
#else
        std::ofstream file {pendingPath(), std::ios::binary | std::ios::trunc};
#endif
        for (const Upload& upload : uploads)
            file << (upload.replace ? "replace " : "add ") << upload.path << "\n";
    }

    void pauseServer(const std::string& what, const std::string& error)
    {
        LOG(LogWarning) << "MediaCache: couldn't " << what << ": " << error;
        std::lock_guard<std::mutex> lock {mutex};
        retryAt = Clock::now() + PAUSE_AFTER_FAILURE;
    }

    // Makes sure there's a recent listing of the system's media. Returns false if the server
    // can't be reached.
    bool ensureListing(const FtpStorage::Account& server, const std::string& system)
    {
        std::lock_guard<std::mutex> listingLock {listingMutex};
        {
            std::lock_guard<std::mutex> lock {mutex};
            const auto it = listings.find(system);
            if (it != listings.cend() && Clock::now() - it->second.time < LISTING_AGE)
                return true;
            if (Clock::now() < retryAt)
                return false;
        }

        std::vector<FtpStorage::TreeEntry> entries;
        bool exists {false};
        std::string error;
        if (!FtpStorage::listTree(server,
                                  FtpStorage::buildURL(server, {MEDIA_FOLDER, system}, true),
                                  entries, exists, error, &stopping)) {
            if (!stopping)
                pauseServer("list the " + system + " media on the server", error);
            return false;
        }

        Listing listing;
        listing.time = Clock::now();
        for (const FtpStorage::TreeEntry& entry : entries) {
            const std::string path {system + "/" + entry.path};
            if (!entry.isFolder && entry.size != 0 && isMediaPath(path))
                listing.files[withoutExtension(path)] = RemoteFile {path, entry.size};
        }
        LOG(LogInfo) << "MediaCache: " << listing.files.size() << " " << system
                     << " media file(s) on the server";
        std::lock_guard<std::mutex> lock {mutex};
        // The account may have been changed in the meantime.
        if (sameAccount(server, account))
            listings[system] = std::move(listing);
        return true;
    }

    bool findRemote(const std::string& system, const std::string& key, RemoteFile& file)
    {
        std::lock_guard<std::mutex> lock {mutex};
        const auto listing = listings.find(system);
        if (listing == listings.cend())
            return false;
        const auto it = listing->second.files.find(key);
        if (it == listing->second.files.cend())
            return false;
        file = it->second;
        return true;
    }

    enum class Result { SAVED, NOTHING, FAILED };

    // Downloads one file, unless this computer already has media of that type for the game.
    Result downloadFile(FtpStorage::Connection& connection,
                        const FtpStorage::Account& server,
                        const Download& download)
    {
        const auto cancelled = [&download] {
            return stopping || (download.fetch != nullptr && download.fetch->cancel);
        };
        if (cancelled() || !ensureListing(server, download.system))
            return Result::FAILED;
        RemoteFile remote;
        if (!findRemote(download.system, download.key, remote) ||
            existsLocally(download.mediaFolder, download.key))
            return Result::NOTHING;
        {
            std::lock_guard<std::mutex> lock {mutex};
            if (Clock::now() < retryAt)
                return Result::FAILED;
        }

        const std::string target {
            download.mediaFolder + download.key +
            Utils::String::toLower(Utils::FileSystem::getExtension(remote.path))};
        const std::string partPath {target + ".part"};
        std::string error;
        if (!FtpStorage::download(
                server, remoteURL(server, remote.path), partPath,
                [&cancelled](long long, long long) { return !cancelled(); }, error,
                &connection)) {
            if (!cancelled())
                pauseServer("download " + remote.path, error);
            return Result::FAILED;
        }
        const long long size {FtpStorage::localFileSize(partPath)};
        if (size <= 0 || (remote.size > 0 && size != remote.size)) {
            LOG(LogWarning) << "MediaCache: " << remote.path << " is " << size
                            << " bytes but should be " << remote.size;
            Utils::FileSystem::removeFile(partPath);
            return Result::FAILED;
        }
        // The scraper may have saved it while it was downloading.
        if (existsLocally(download.mediaFolder, download.key)) {
            Utils::FileSystem::removeFile(partPath);
            return Result::NOTHING;
        }
        // renameFile() returns true if it failed.
        if (Utils::FileSystem::renameFile(partPath, target, true)) {
            Utils::FileSystem::removeFile(partPath);
            return Result::FAILED;
        }
        LOG(LogDebug) << "MediaCache: downloaded " << remote.path;
        return Result::SAVED;
    }

    void browseGame(FtpStorage::Connection& connection,
                    const FtpStorage::Account& server,
                    const Browse& game)
    {
        bool saved {false};
        const auto showIt = [&] {
            if (!saved)
                return;
            std::lock_guard<std::mutex> lock {mutex};
            arrived.insert(game.gamePath);
            saved = false;
        };
        for (const std::string& key : game.keys) {
            {
                // The scraper goes first, and the player may have moved on to another game.
                std::lock_guard<std::mutex> lock {mutex};
                if (stopping || browsing != nullptr || !fetches.empty())
                    break;
            }
            const std::string type {typeOf(key)};
            // Show the pictures while the video is downloading.
            if (type == "videos" || type == "manuals")
                showIt();
            const Result result {
                downloadFile(connection, server, Download {game.mediaFolder, game.system, key,
                                                           nullptr})};
            if (result == Result::FAILED)
                break;
            saved = saved || result == Result::SAVED;
        }
        showIt();
    }

    void downloadLoop()
    {
        FtpStorage::Connection connection;
        std::unique_lock<std::mutex> lock {mutex};
        while (true) {
            changed.wait(lock, [] {
                return stopping || !fetches.empty() || browsing != nullptr || downloadingAll;
            });
            if (stopping)
                return;
            const FtpStorage::Account server {account};

            if (!fetches.empty()) {
                const Download download {fetches.front()};
                fetches.pop_front();
                lock.unlock();
                download.fetch->state = downloadFile(connection, server, download) ==
                                                Result::SAVED ?
                                            MediaCache::FetchState::SAVED :
                                            MediaCache::FetchState::NOT_AVAILABLE;
                lock.lock();
            }
            else if (browsing != nullptr) {
                const Browse game {std::move(*browsing)};
                browsing.reset();
                lock.unlock();
                browseGame(connection, server, game);
                lock.lock();
            }
            else if (!downloads.empty()) {
                const Download download {downloads.front()};
                downloads.pop_front();
                lock.unlock();
                const Result result {downloadFile(connection, server, download)};
                lock.lock();
                if (result == Result::SAVED)
                    ++downloadCount;
                else if (result == Result::FAILED)
                    ++downloadFailures;
            }
            else if (!downloadSystems.empty()) {
                const std::string system {downloadSystems.front()};
                downloadSystems.pop_front();
                const std::string mediaFolder {allMediaFolder};
                const std::vector<std::string> wanted {types};
                lock.unlock();
                const bool listed {ensureListing(server, system)};
                lock.lock();
                if (!listed) {
                    ++downloadFailures;
                    continue;
                }
                std::vector<std::string> keys;
                for (const auto& file : listings[system].files)
                    keys.emplace_back(file.first);
                for (const std::string& key : keys) {
                    if (std::find(wanted.cbegin(), wanted.cend(), typeOf(key)) != wanted.cend())
                        downloads.emplace_back(Download {mediaFolder, system, key, nullptr});
                }
            }
            else {
                downloadingAll = false;
                std::string message {Utils::String::format(
                    _("FTP STORAGE: %i MEDIA FILES DOWNLOADED"), downloadCount)};
                if (downloadFailures > 0)
                    message.append(_(", SOME COULDN'T BE DOWNLOADED"));
                messages.emplace_back(message);
            }
        }
    }

    // Returns false with an error if the upload should be tried again later.
    bool uploadFile(FtpStorage::Connection& connection,
                    const FtpStorage::Account& server,
                    const Upload& upload,
                    bool& uploaded,
                    std::string& error)
    {
        uploaded = false;
        const std::string system {systemOf(upload.path)};
        const std::string key {withoutExtension(upload.path)};
        const std::string localPath {upload.mediaFolder + upload.path};
        const long long size {FtpStorage::localFileSize(localPath)};
        // Deleted since.
        if (size <= 0)
            return true;
        if (!ensureListing(server, system)) {
            error = "the server can't be reached";
            return false;
        }
        RemoteFile old;
        const bool replaces {findRemote(system, key, old)};
        if (replaces && !upload.replace)
            return true;

        if (!FtpStorage::upload(
                server, localPath, remoteURL(server, upload.path + ".part"), error,
                [](long long, long long) { return !stopping; },
                Utils::FileSystem::getFileName(upload.path), &connection))
            return false;
        uploaded = true;
        LOG(LogDebug) << "MediaCache: uploaded " << upload.path;
        // The same picture in another format, such as an older .jpg next to the new .png.
        if (replaces && old.path != upload.path) {
            std::string removeError;
            if (!FtpStorage::removeFile(server, remoteURL(server, old.path), removeError))
                LOG(LogWarning) << "MediaCache: couldn't remove " << old.path
                                << " from the server: " << removeError;
        }
        std::lock_guard<std::mutex> lock {mutex};
        const auto listing = listings.find(system);
        if (listing != listings.cend())
            listing->second.files[key] = RemoteFile {upload.path, size};
        return true;
    }

    void uploadLoop()
    {
        Utils::Platform::setBackgroundThread();
        FtpStorage::Connection connection;
        int sinceSaved {0};
        std::unique_lock<std::mutex> lock {mutex};
        while (true) {
            changed.wait(lock, [] {
                return stopping || !uploadSystems.empty() ||
                       (!uploads.empty() && uploadFailures < MAX_UPLOAD_FAILURES) ||
                       uploadingAll;
            });
            if (stopping)
                return;

            // Uploading everything: look through the system's folder.
            if (!uploadSystems.empty()) {
                const std::string system {uploadSystems.front()};
                uploadSystems.pop_front();
                const std::string mediaFolder {allMediaFolder};
                lock.unlock();
                std::vector<std::string> paths;
                if (Utils::FileSystem::isDirectory(mediaFolder + system)) {
                    for (const FtpStorage::TreeEntry& entry :
                         FtpStorage::localTree(mediaFolder + system)) {
                        const std::string path {system + "/" + entry.path};
                        if (!entry.isFolder && isMediaPath(path))
                            paths.emplace_back(path);
                    }
                }
                lock.lock();
                for (const std::string& path : paths)
                    uploads.emplace_back(Upload {mediaFolder, path, false});
                savePending();
                continue;
            }

            if (uploads.empty() || uploadFailures >= MAX_UPLOAD_FAILURES) {
                // Everything's uploaded, or the server doesn't take it.
                uploadingAll = false;
                std::string message {Utils::String::format(
                    _("FTP STORAGE: %i MEDIA FILES UPLOADED"), uploadCount)};
                if (!uploads.empty())
                    message.append(_(", THE REST COULDN'T BE UPLOADED"));
                messages.emplace_back(message);
                continue;
            }

            const Upload upload {uploads.front()};
            const FtpStorage::Account server {account};
            lock.unlock();
            bool uploaded {false};
            std::string error;
            const bool finished {uploadFile(connection, server, upload, uploaded, error)};
            lock.lock();
            // Files are only added at the end, so the first one is still this one.
            if (finished) {
                uploads.pop_front();
                uploadFailures = 0;
                if (uploaded)
                    ++uploadCount;
                if (uploads.empty() || ++sinceSaved >= 25) {
                    savePending();
                    sinceSaved = 0;
                }
                continue;
            }
            if (stopping)
                return;
            ++uploadFailures;
            LOG(LogWarning) << "MediaCache: couldn't upload " << upload.path << ": " << error;
            if (uploadFailures >= MAX_UPLOAD_FAILURES) {
                LOG(LogError) << "MediaCache: giving up on uploads until more media is scraped "
                                 "or games247 is restarted";
                if (!uploadingAll)
                    messages.emplace_back(
                        _("COULDN'T UPLOAD THE SCRAPED MEDIA TO THE FTP STORAGE"));
            }
            else {
                // Another file may do better if there's something wrong with this one.
                uploads.pop_front();
                uploads.emplace_back(upload);
                changed.wait_for(lock, std::chrono::seconds(30 * uploadFailures),
                                 [] { return stopping.load(); });
            }
        }
    }

    // Takes over the account from the settings and starts the workers. Call with the mutex
    // held, from the main thread (as the settings are only safe to read there).
    void prepare()
    {
        const FtpStorage::Account current {FtpStorage::accountFromSettings()};
        if (!sameAccount(current, account)) {
            account = current;
            listings.clear();
            retryAt = {};
            uploadFailures = 0;
        }
        types.clear();
        for (const MediaType& type : MEDIA_TYPES) {
            if (Settings::getInstance()->getBool(type.setting))
                types.emplace_back(type.folder);
        }
        if (stopping)
            return;
        if (!downloadThread.joinable())
            downloadThread = std::thread {downloadLoop};
        if (!uploadThread.joinable())
            uploadThread = std::thread {uploadLoop};
    }

    std::deque<std::string> loadedSystems()
    {
        std::deque<std::string> names;
        for (SystemData* system : SystemData::sSystemVector) {
            if (!system->isCollection())
                names.emplace_back(system->getName());
        }
        return names;
    }
} // namespace

namespace MediaCache
{
    bool isEnabled()
    {
        return FtpStorage::isEnabled() && Settings::getInstance()->getBool("FTPScrapedMedia");
    }

    std::shared_ptr<Fetch> fetch(FileData* game, const std::string& type)
    {
        if (!isEnabled())
            return nullptr;
        FileData* source {game->getSourceFileData()};
        std::lock_guard<std::mutex> lock {mutex};
        prepare();
        if (stopping || forgotten.count(source->getPath()) != 0)
            return nullptr;
        auto request = std::make_shared<Fetch>();
        fetches.emplace_back(Download {FileData::getMediaDirectory(),
                                       source->getSystem()->getName(), keyFor(source, type),
                                       request});
        changed.notify_all();
        return request;
    }

    void browse(FileData* game)
    {
        if (!isEnabled())
            return;
        FileData* source {game->getSourceFileData()};
        std::lock_guard<std::mutex> lock {mutex};
        prepare();
        if (stopping || forgotten.count(source->getPath()) != 0)
            return;
        // The worker checks which files are missing.
        auto next = std::make_unique<Browse>();
        next->gamePath = source->getPath();
        next->mediaFolder = FileData::getMediaDirectory();
        next->system = source->getSystem()->getName();
        for (const std::string& type : types)
            next->keys.emplace_back(keyFor(source, type));
        browsing = std::move(next);
        changed.notify_all();
    }

    bool takeArrived(FileData* game)
    {
        std::lock_guard<std::mutex> lock {mutex};
        if (arrived.empty())
            return false;
        const bool found {arrived.count(game->getSourceFileData()->getPath()) != 0};
        // The others are shown when they're highlighted.
        arrived.clear();
        return found;
    }

    void queueUpload(const std::string& localPath, bool replace)
    {
        if (!isEnabled())
            return;
        const std::string mediaFolder {FileData::getMediaDirectory()};
        if (localPath.compare(0, mediaFolder.size(), mediaFolder) != 0)
            return;
        std::string path {localPath.substr(mediaFolder.size())};
        path.erase(0, path.find_first_not_of('/'));
        if (!isMediaPath(path) || !Utils::FileSystem::exists(localPath))
            return;
        std::lock_guard<std::mutex> lock {mutex};
        prepare();
        uploadFailures = 0;
        uploads.emplace_back(Upload {mediaFolder, path, replace});
#if defined(_WIN64)
        std::ofstream file {Utils::String::stringToWideString(pendingPath()).c_str(),
                            std::ios::binary | std::ios::app};
#else
        std::ofstream file {pendingPath(), std::ios::binary | std::ios::app};
#endif
        file << (replace ? "replace " : "add ") << path << "\n";
        changed.notify_all();
    }

    void forget(FileData* game)
    {
        std::lock_guard<std::mutex> lock {mutex};
        const std::string path {game->getSourceFileData()->getPath()};
        forgotten.insert(path);
        if (browsing != nullptr && browsing->gamePath == path)
            browsing.reset();
    }

    void uploadAll()
    {
        std::lock_guard<std::mutex> lock {mutex};
        prepare();
        if (uploadingAll)
            return;
        allMediaFolder = FileData::getMediaDirectory();
        uploadSystems = loadedSystems();
        uploadCount = 0;
        uploadFailures = 0;
        retryAt = {};
        uploadingAll = true;
        changed.notify_all();
    }

    void downloadAll()
    {
        std::lock_guard<std::mutex> lock {mutex};
        prepare();
        if (downloadingAll)
            return;
        allMediaFolder = FileData::getMediaDirectory();
        downloadSystems = loadedSystems();
        // See what other computers have added.
        listings.clear();
        downloadCount = 0;
        downloadFailures = 0;
        retryAt = {};
        downloadingAll = true;
        changed.notify_all();
    }

    std::string takeMessage()
    {
        std::lock_guard<std::mutex> lock {mutex};
        if (messages.empty())
            return "";
        const std::string message {messages.front()};
        messages.erase(messages.cbegin());
        return message;
    }

    void resumeUploads()
    {
        if (resumed || !isEnabled())
            return;
        resumed = true;
#if defined(_WIN64)
        std::ifstream file {Utils::String::stringToWideString(pendingPath()).c_str(),
                            std::ios::binary};
#else
        std::ifstream file {pendingPath(), std::ios::binary};
#endif
        std::deque<Upload> left;
        const std::string mediaFolder {FileData::getMediaDirectory()};
        std::string line;
        while (std::getline(file, line)) {
            const size_t space {line.find(' ')};
            if (space == std::string::npos || !isMediaPath(line.substr(space + 1)))
                continue;
            left.emplace_back(
                Upload {mediaFolder, line.substr(space + 1), line.substr(0, space) == "replace"});
        }
        file.close();
        if (left.empty())
            return;
        LOG(LogInfo) << "MediaCache: " << left.size() << " upload(s) left from last time";
        std::lock_guard<std::mutex> lock {mutex};
        // Anything queued already is in the file too.
        if (!uploads.empty())
            return;
        uploads = std::move(left);
        prepare();
        changed.notify_all();
    }

    void shutdown()
    {
        {
            std::lock_guard<std::mutex> lock {mutex};
            stopping = true;
            changed.notify_all();
        }
        const bool started {downloadThread.joinable() || uploadThread.joinable()};
        if (downloadThread.joinable())
            downloadThread.join();
        if (uploadThread.joinable())
            uploadThread.join();
        if (started) {
            std::lock_guard<std::mutex> lock {mutex};
            for (const Download& download : fetches)
                download.fetch->state = FetchState::NOT_AVAILABLE;
            savePending();
        }
    }
} // namespace MediaCache

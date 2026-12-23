//  SPDX-License-Identifier: MIT
//
//  games247
//  MediaCache.h
//
//  Scraped media (covers, videos, manuals and so on) shared between computers through the
//  FTP storage. The server's scraped_media folder is laid out like the local media folder:
//  scraped_media/<system>/<media type>/<game>.<extension>.
//
//  - Media saved by the scraper is uploaded in the background (queueUpload). What hasn't been
//    uploaded when games247 quits is kept in media_uploads.txt and uploaded next time.
//  - The scraper asks for each file here before it goes to the website (fetch).
//  - When a game is highlighted, media that's missing on this computer is downloaded
//    (browse).
//
//  Everything here is called from the main thread. The transfers run on two worker threads.
//

#ifndef GAMES247_MEDIA_CACHE_H
#define GAMES247_MEDIA_CACHE_H

#include <atomic>
#include <memory>
#include <string>
#include <vector>

class FileData;

namespace MediaCache
{
    // True when FTP storage and sharing scraped media are both switched on.
    bool isEnabled();

    enum class FetchState {
        WAITING,
        SAVED, // Downloaded and in place.
        NOT_AVAILABLE // Not on the server, or it couldn't be downloaded.
    };

    struct Fetch {
        std::atomic<FetchState> state {FetchState::WAITING};
        // Set when nobody needs the file any more.
        std::atomic<bool> cancel {false};
    };

    // Gets one media file of a game from the server, for the scraper. type is the media
    // folder's name, such as "covers". Returns nullptr if there's no point in asking.
    std::shared_ptr<Fetch> fetch(FileData* game, const std::string& type);

    // Downloads what the highlighted game is missing. Replaces an earlier call's game.
    void browse(FileData* game);
    // True once, when browse() has saved new media for this game.
    bool takeArrived(FileData* game);

    // Uploads a file from the media folder in the background. Without replace, it's skipped
    // when the server already has that media for the game.
    void queueUpload(const std::string& localPath, bool replace);

    // The game's media was deleted on this computer: don't download it again until games247
    // is restarted, and have the scraper go to the website.
    void forget(FileData* game);

    // Uploads all media the server doesn't have, or downloads all media this computer
    // doesn't have for the systems that are loaded. takeMessage() tells when it's done.
    void uploadAll();
    void downloadAll();

    // Something to show the player, or an empty string.
    std::string takeMessage();

    // Carries on with uploads left over from last time. Only does something the first time.
    void resumeUploads();

    // Stops the transfers and saves the uploads that are left. Called when games247 quits.
    void shutdown();
} // namespace MediaCache

#endif // GAMES247_MEDIA_CACHE_H

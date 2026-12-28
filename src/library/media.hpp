// Images and sounds from online services: iiDB (iidb.iisu.network) and the LaunchBox Games
// Database, for logos and whatever iiDB is missing. Stored in one folder per game
// (Game::media_dir). A separate program does the work, catui_media (media.cpp), so CATui never
// waits for the network or links against curl.
#pragma once
#include <string>

namespace catui {

// Exit codes of catui_media.
enum class Fetched {
    Done = 0,  // iidb.json or launchbox.json was written, whether or not the game was found.
    Failed = 1,  // Only this game failed. Retried on the next start.
    Refused = 2,  // The iiDB key was rejected. Stop until it changes.
    Offline = 3,
};

// Commands:
//
// catui_media iidb <console> <game> <name> <folder> [id]
//   Finds the game by the CRC32 of the file and its name, and downloads its media. With an id, uses
//   that game instead (0 to detect it again). The old files are kept, but listed in left.json. The
//   API key is passed in an environment variable, since command lines are visible to other
//   processes.
//
// catui_media launchbox <platforms> <game> <name> <folder>
//   Finds the game by name in the given platforms (separated by |) and downloads its logo and
//   images.
//
// catui_media gallery <folder>
//   Writes the full iiDB gallery of the game to iidb.json and downloads thumbnails
//   (thumbs/<id>.png). Needs the key.
//
// catui_media get <folder> <id>
//   Downloads an item of the gallery as <slot>-id<id>.
//
// catui_media find <name> <folder>
//   Searches iiDB and writes the results to found.json. Needs the key.
//
// catui_media box <folder> <id>
//   Downloads the box art of a search result as <id>.png.
//
// catui_media file <url> <out>
//   Downloads a file, for systems without the curl program (download_command in library/store).
//   Refused means the server answered with an error.
inline constexpr const char* kMediaFile = "file";
//
// catui_media picture <url> <out>
//   Downloads an image of iiDB or LaunchBox, and refuses any other address. WebP is converted, so
//   out has the extension of picture_extension.
inline constexpr const char* kMediaPicture = "picture";
//
// catui_media headers <url> <out>
//   Same, but only the headers, without following redirects.
inline constexpr const char* kMediaHeaders = "headers";
//
// catui_media app <title> <folder> [id]
//   Finds an Android app by its English name and downloads its banner, logo and icon, scaled down.
//   Writes iidb.json like for a game, so gallery and get work too. Same id as above. Needs the key.
inline constexpr const char* kMediaApp = "app";
// Version of iidb.json for an app ("app_version"), see kMediaVersion.
inline constexpr int kMediaAppVersion = 1;
inline constexpr const char* kMediaGet = "get", *kMediaGallery = "gallery", *kMediaFind = "find", *kMediaBox = "box";
inline constexpr const char* kMediaFoundFile = "found.json";
inline constexpr const char* kMediaLeft = "left.json";
// Value of "by" in iidb.json when the player selected the game.
inline constexpr const char* kByPlayer = "player";
inline constexpr const char* kMediaProgram = "catui_media";
inline constexpr const char* kMediaKeyVariable = "CATUI_IIDB_KEY";
// Version of iidb.json. Games with an older version are searched again, without downloading
// existing files.
// 2: thumb.png, used in the settings
// 3: standalone emulators, Switch title IDs and partial name matches. Only for games that were not
//    found
// 4: prefers the release for our console (remakes share the name)
// 5: image URLs, for Discord
// 6: up to 4 banners, backgrounds and screenshots
inline constexpr int kMediaVersion = 6, kMediaFound = 6;
inline constexpr const char* kMediaThumbs = "thumbs";
inline constexpr const char* kMediaThumb = "thumb.png";
// Version of launchbox.json, see kMediaVersion.
// 2: images, not only the logo
// 3: ignores accents and symbols when searching. Only for games that were not found
// 4: more backgrounds and screenshots, banner, for every game
inline constexpr int kLaunchBoxVersion = 4, kLaunchBoxFound = 4;
inline constexpr const char* kLaunchBoxLogo = "launchbox_logo";
// Images matching the iiDB slots: box, square, background, screenshot and banner. Extra ones are
// numbered (launchbox_hero-2.png).
inline constexpr const char* kLaunchBoxArt[] = {"launchbox_boxart", "launchbox_icon", "launchbox_hero", "launchbox_screenshot", "launchbox_banner"};

inline std::string picture_extension(const std::string& url) {
    const std::string path = url.substr(0, url.find('?'));
    for (const char* moves : {".gif", ".GIF"})
        if (path.ends_with(moves)) return ".gif";
    for (const char* photo : {".jpg", ".jpeg", ".JPG", ".JPEG"})
        if (path.ends_with(photo)) return ".jpg";
    return ".png";
}

}  // namespace catui

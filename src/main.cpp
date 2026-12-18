#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>   // on iPhone, SDL starts the app and then calls this main()
#include <iostream>
#include <string>
#include "Library.hpp"
#include "NowPlaying.hpp"
#include "Platform.hpp"
#include "Playback.hpp"
#include "Player.hpp"
#include "Session.hpp"
#include "Stats.hpp"
#include "UI.hpp"

int main(int argc, char* argv[]) {
    // Desktop test build: `crimmusic ~/Music` uses that folder instead.
    if (argc > 1) platform::setMusicFolder(argv[1]);

    Player player;
    if (!player.init()) return 1;

    UI ui;
    if (!ui.init()) return 1;

    Library library;
    library.scan(platform::musicFolder());
    std::cout << "Found " << library.size() << " songs in " << platform::musicFolder() << "\n";

    NowPlaying nowPlaying;

    // Everything the app remembers is kept in its private folder (not in
    // Documents, so it doesn't show up in the Files app).
    char* pref = SDL_GetPrefPath("tgs0180", "crimmusic");
    const std::filesystem::path data = pref ? std::filesystem::path(pref) : std::filesystem::path(".");
    SDL_free(pref);

    Stats stats;
#ifdef SDL_PLATFORM_IOS
    stats.open(data / "stats", "iPhone", "iphone");
#else
    stats.open(data / "stats", "Phone app (PC test)", "phonetest");
#endif

    // Playlists, sound, transitions, sleep timer... (see Session.hpp)
    Session session;
    AppOptions defaults;
    defaults.grid = false;   // a phone starts with the list
    session.open(data, defaults);
    session.resume(player, library, false);  // the song from last time, paused
    ui.setStats(stats);
    bool wasInBackground = false;

    while (ui.processEvents()) {
        nowPlaying.poll(player, library);

        // Goes to the next song, blends them, counts your listening time, saves...
        session.tick(player, library, stats);

        int imported = platform::takeImportedCount();
        if (imported > 0 || ui.takeRescanRequest()) {
            library.rescan();
            if (imported > 0) ui.showToast(imported == 1 ? "Added 1 song" : "Added " + std::to_string(imported) + " songs");
        }

        // iOS may close the app any time while it's in the background, so save everything now.
        if (ui.inBackground() && !wasInBackground) {
            stats.save();
            session.save(player, library);
        }
        wasInBackground = ui.inBackground();

        if (ui.inBackground()) {
            // Hidden (screen locked / other app): don't draw, just keep the music going.
            SDL_Delay(100);
            continue;
        }
        ui.draw(player, library, session);
    }
    stats.save();
    session.save(player, library);
    return 0;
}

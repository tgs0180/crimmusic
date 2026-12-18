#include <iostream>
#include <filesystem>
#include "Player.hpp"
#include "Soundcloud.hpp"
#include "UI.hpp"
#include "Library.hpp"
#include "Settings.hpp"
#include "Mpris.hpp"
#include "Discord.hpp"
#include "Stats.hpp"
#include "Session.hpp"
#include <cstdlib>

namespace fs = std::filesystem;

int main(int argc, char* argv[]){
    Settings settings; settings.load();
    fs::path root = "";
    if (argc > 1) root = argv[1];
    else root = settings.musicFolder;

    SoundCloud soundcloud;
    Library library;
    Player player;
    if (!player.init()) return 1;
    player.setVolume(settings.volume);

    const char* home = std::getenv("HOME");
    const fs::path data = fs::path(home ? home : ".") / ".local" / "share" / "crimmusic";
    Session session;
    session.open(data, AppOptions{});
    if (!root.empty() && library.scan(root)){
        std::cout << "Found " << library.size() << " songs" << "\n";
        // Continue where you left off, or just start with the first song.
        if (!session.resume(player, library, true)) player.play(library.currentSong());
    }
    soundcloud.setDownloadFolder(root);
    Discord discord;
    Mpris mpris;
    if (!mpris.init(player, library)) std::cerr << "MPRIS not available, media keys wont work\n";

    UI ui;
    if (!ui.init()) return 1;

    // Listening stats. The iPhone app's stats land in the same folder when
    // you sync (crimserver saves them there), so the stats window adds them up.
    Stats stats;
    stats.open(data / "stats", "PC", "pc");

    while (ui.processEvents()) {
        mpris.poll();
        discord.poll(player, library);

        // Goes to the next song, blends them, counts your listening time, saves...
        session.tick(player, library, stats);

        fs::path newFolder;
        if (ui.takeChosenFolder(newFolder)) {
            if(library.scan(newFolder)) {
                player.play(library.currentSong());
                settings.musicFolder = newFolder;
                soundcloud.setDownloadFolder(newFolder);
            }
        }

        if (soundcloud.takeFinishedDownloads()) {
            library.rescan();
        }
        ui.draw(player, library, soundcloud, stats, session);
    }
    settings.volume = player.volume();
    settings.save();
    stats.save();
    session.save(player, library);
    return 0;
}


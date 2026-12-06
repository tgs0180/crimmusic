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
#include "Recommend.hpp"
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
    if (!root.empty() && library.scan(root)){
        std::cout << "Found " << library.size() << " songs" << "\n";
        if (!player.play(library.currentSong())) return 1;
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
    const char* home = std::getenv("HOME");
    stats.open(fs::path(home ? home : ".") / ".local" / "share" / "crimmusic" / "stats", "PC", "pc");

    while (ui.processEvents()) {
        mpris.poll();
        discord.poll(player, library);

        // Count listening time for the current song (not for previews from "For you").
        if (library.empty() || Recommender::isPreview(player.file())) stats.update(false, {}, 0.0f, nullptr);
        else stats.update(player.isPlaying(), library.currentSong(), player.length(), &library.song(library.currentIndex()));

        if (player.isFinished()) {
            stats.songEnded();
            if (library.repeatMode() == RepeatMode::One) player.play(library.currentSong());
            else if (library.repeatMode() == RepeatMode::Off) {
                if (library.atEnd()) player.stop();
                else {library.next(); player.play(library.currentSong());}
            }
            else if (library.repeatMode() == RepeatMode::All) {
                library.next(); player.play(library.currentSong());
            }
        }
        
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
        ui.draw(player, library, soundcloud, stats);
    }
    settings.volume = player.volume();
    settings.save();
    stats.save();
    return 0;
}


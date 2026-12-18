# crimmusic for iPhone

The iPhone version of [crimmusic](../README.md): a music player for your own MP3s, with synced lyrics, in the crimson theme.

## What it does
- **Library** with covers, search, Play and Shuffle buttons, and a mini player at the bottom.
- **Now playing** screen: big cover, time bar you can drag, shuffle/repeat, and scrolling synced lyrics. Swipe down or tap the arrow to close it.
- **Adding songs:**
  - Tap **+** and pick MP3s from Files, iCloud Drive or Downloads. They get copied into the app.
  - Or open the **Files** app and copy MP3s into *On My iPhone > crimmusic*. The app picks them up when you switch back to it.
- **Lyrics** are downloaded from [lrclib.net](https://lrclib.net) and saved as a `.lrc` file next to the song. You can also copy `.lrc` files from the desktop version into the same folder.
- **Lock screen and Control Center:** title, artist, cover, play/pause, next/previous and the time bar. It keeps playing in the background, and pauses when headphones are unplugged.

- **SoundCloud / YouTube search:** type in the search box, then tap *SoundCloud* or *YouTube* under the results. Tap a song to download it as MP3. This needs **crimserver** running on your PC (see below), because an iPhone app can't run yt-dlp itself.

Left out compared to desktop: Discord status, and making/editing lyrics.

New in 2.0: equalizer, bass boost and effects, crossfade, playlists, queue, sleep timer,
awards, Wrapped, ListenBrainz and backup. Most of that code is shared with
desktop crimmusic, in the `shared/` folder.

## How the code is organised
| File | What it does |
|---|---|
| `ios/src/main.cpp` | The main loop: input, lock-screen commands, next song, drawing |
| `ios/src/UI.cpp` | All the screens, drawn by hand with ImGui's draw list (touch-friendly) |
| `shared/src/Player.cpp` | Plays audio with miniaudio |
| `shared/src/Library.cpp` | Finds the MP3s and reads their tags (TagLib) |
| `shared/src/Lyrics.cpp` | Finds and parses synced lyrics |
| `ios/src/Online.cpp` | SoundCloud/YouTube search and downloads, through crimserver |
| `server/crimserver.py` | Runs on the PC: does the searching and downloading with yt-dlp + ffmpeg |
| `shared/src/CoverCache.cpp` | Loads covers in the background |
| `ios/include/Playback.hpp` | Next / previous / play-pause, shared by the UI and the lock screen |
| `ios/include/Platform.hpp` | Things that differ per platform (folders, file picker, HTTP, safe area) |
| `ios/src/platform/ios/*.mm` | iPhone versions, in Objective-C++ |
| `ios/src/platform/desktop/*.cpp` | Linux versions, so you can test the UI on the PC |
| `ios/Info.plist.in` | iOS settings: background audio, Files app access, dark mode, portrait |
| `.github/workflows/ios.yml` | Builds the `.ipa` on a Mac in the cloud |

## Testing on Linux
Run these commands in the main folder of the repo, not in `ios/`.

The same code builds as a desktop program in a phone-sized window. The mouse acts as your finger, and the lock screen part does nothing.

```sh
cmake -S . -B build-phone -G Ninja
cmake --build build-phone
./build-phone/crimmusic ~/Music      # or leave out the folder to use a test folder
```
The first configure downloads SDL3, Dear ImGui and TagLib, so it takes a minute.

## Getting it on the iPhone
1. Push to `main` on GitHub. The **Build iOS app** workflow builds `crimmusic.ipa` on a macOS runner.
2. On the iPhone, download `crimmusic.ipa` from the repo's **Releases > Latest iPhone build** page.
3. Open it with **SideStore** to install. Like other sideloaded apps, it needs refreshing every 7 days.

Why a Mac in the cloud: iOS apps can only be built with Apple's Xcode, which only runs on macOS.

## crimserver (SoundCloud / YouTube on the phone)
iOS doesn't let apps start other programs, so the phone can't run yt-dlp. Instead it asks a tiny server on your PC to do it.

1. On the PC (needs `yt-dlp` and `ffmpeg`): `python3 server/crimserver.py` (port 8765, or give another port as argument).
2. Let the phone reach that port through the PC's firewall.
3. In the app, search, tap *SoundCloud* or *YouTube*, and fill in **Server** with the PC's address, like `192.168.1.20:8765`. It's remembered.

The phone and PC must be on the same network (or connected with a VPN like Tailscale). Anyone on your network can use the server while it runs.

# crimmusic

A music player for your own MP3s, with synced lyrics, in a crimson theme. There are two apps in this repo that share most of their code: one for Linux and one for the iPhone.

| Folder | What's in it |
|---|---|
| `shared/` | Code both apps use: playing, library, playlists, sound, stats, awards |
| `desktop/` | The Linux app: its window, media keys, Discord, downloads, lyrics maker |
| `ios/` | The iPhone app: its touch screens, lock screen, syncing. See [ios/README.md](ios/README.md) |
| `server/` | crimserver: runs on the PC, downloads songs for the iPhone and syncs with it |
| `tools/lyrics/` | Python scripts that make timed lyrics |

## Building

**Linux app** (needs [xmake](https://xmake.io)):
```sh
xmake
xmake run
```

**iPhone app:** GitHub builds it on a Mac after a push to `main`. You can also test it on Linux in a phone-sized window, see [ios/README.md](ios/README.md).

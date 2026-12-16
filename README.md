# bolide-music

A music player for the BolideOS watch (AsteroidOS based). The watch has little
storage, so the library is a folder with a hard size limit, and songs are
converted to small MP3s on the computer before they are copied over.

> **Status: in development.** Host-tested; see "Verified / not verified".

## Using it

- The app lists the songs in `~/Music` on the watch (and one level of folders).
  Tap a song to play it. The bar at the bottom shows the current song; tap its
  title to open the player, or the round button to pause.
- The speaker button in the top-right opens "Play on": the watch speaker or a
  paired Bluetooth speaker. Pairing is done in Settings. If Bluetooth is off,
  turn it on in the quick panel.
- Music keeps playing when the screen turns off, and when the shell closes the
  app window five seconds later. Open the app again and it shows the song that
  is playing.
- Playback keeps the audio system and the Bluetooth link alive through a
  powerd audio lease. About a minute after you pause, the lease is released so
  the audio system and the radio can power down again, and the playback
  service quits half a minute after that. The song and position are kept for
  as long as the service lives; after it quits, tap the song again.
- With the app closed, a play/pause tile for the current song appears on the
  first page of the quick panel. When nothing is loaded the same tile opens
  Songs. Airplane mode in the quick panel turns every radio off, including
  Bluetooth.
- Volume is remembered per output.

## Putting songs on the watch

On the computer (needs `adb` and `ffmpeg`):

```
tools/bolide-music-push push ~/Music/some-album      # files or folders
tools/bolide-music-push list
tools/bolide-music-push remove "Some Song.mp3"
tools/bolide-music-push clear
```

Songs are converted to 96 kbit/s stereo MP3 (about 0.7 MB per minute, so
1 GiB holds about 24 hours). `BOLIDE_MUSIC_KBPS` changes the bitrate;
`BOLIDE_ADB_SERIAL` selects the watch. The upload stops before the library
passes its limit (1 GiB by default, `BOLIDE_MUSIC_QUOTA_MB`). Songs that are
already on the watch and over the limit are shown with a notice but never
deleted automatically.

## Architecture

The shell closes the topmost app window five seconds after the display turns
off to save power. A player that lived in the app window would stop with it,
so playback lives in its own headless process:

```
bolide-music.so (QML app, started by invoker)      bolide-music-service
  MusicClient  ---- session D-Bus org.bolideos.Music ---->  MusicService
  MusicLibrary (reads ~/Music)                              MusicPlayer
                                                            AudioSession / AudioOutput
                                                            QtMediaBackend (QMediaPlayer)
```

- The service is a systemd user unit (`bolide-music.service`, no `[Install]`
  section) that D-Bus activation starts on the first call. It is not started
  at boot and quits 30 s after the player has been idle.
- While a song plays, the powerd audio lease (renewed by the service) also
  holds a kernel wake lock in powerd, so the system does not suspend during
  playback with the screen off. This costs power only while music plays.
- The app has no timers. It asks the service for a snapshot when it opens,
  receives the service's `Changed` signal, and polls once a second only while
  the player view is open and a song is playing (for the progress bar).

## Layout

- `src/musiclibrary.*` scans the folder and tracks usage against the limit.
- `src/musicclient.*`, `src/musictransport.*` are the app side: the QML-facing
  state and the D-Bus (or, in tests, in-process) transport.
- `src/musicservice.*` is the D-Bus object; `src/musicplayer.*` the player
  state machine; `src/playbackbackend.h` the decoder interface and
  `src/qtmediabackend.*` its QMediaPlayer implementation;
  `src/service_main.cpp` the service executable.
- `src/audiosession.*` takes the powerd audio lease, waits for PulseAudio and
  asks `AudioOutput` to prepare the chosen output.
- `src/audiooutput.*` lists paired speakers, connects A2DP over BlueZ, selects
  the PulseAudio sink and reports when it disappears.
- `src/powerdaudiolease.*` is the lease client (renews at half the TTL).
- `data/` holds the systemd user unit and the D-Bus activation file.
- `tools/bolide-music-push` is the computer-side uploader.

## Tests

`tests/run.sh` builds and runs the Qt tests on the computer: library scan and
limit, lease renewal with a fake transport, output selection against a fake
`pactl`, the player and service on a fake decoder, and the real QML driven
through the real client and service. It never touches a device.

`qtmediabackend.cpp` and `service_main.cpp` need QtMultimedia, which the
computer does not have, so they are compiled only by the image build.

## Verified / not verified

Host tests (`tests/run.sh all`) plus live checks on the Beluga watch (the
build was pushed to the running watch, not flashed).

Verified on the watch:

- D-Bus activation of the service, and Bluetooth A2DP playback to a paired
  speaker, heard by the user.
- The quick-panel now-playing tile: with the app closed it appears on the first
  page, pauses and resumes playback, and goes away again when the service
  exits.
- The airplane tile shuts every radio down and survives a powerd restart.
  Turning Wi-Fi or Bluetooth on by hand still works inside airplane mode.

Not yet verified on the watch: playback on the watch speaker (audibility),
airplane mode stopping a connected Bluetooth speaker, renewal of the audio
lease past five minutes, the library list, next/previous and the volume
buttons.

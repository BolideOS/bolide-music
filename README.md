# bolide-music

A music player for the BolideOS watch (AsteroidOS based). The watch has little
storage, so the library is a folder with a hard size limit. Songs get there
over Wi-Fi from a browser, or by cable after being converted to small MP3s on
the computer.

> **Status: in development.** Host-tested; see "Verified / not verified".

## Using it

- The app lists the songs in `~/Music` on the watch (and one level of folders).
  Tap a song to play it. The bar at the bottom shows the current song; tap its
  title to open the player, or the round button to pause.
- The watch remembers where you stopped in **each song**, so several
  audiobooks can be picked up where you left off. A thin bar under a song's
  title shows how far you got. Tapping the song continues from there; next,
  previous and the end of a song start the next one from the beginning. The
  place is saved when you pause, change song, seek, close the player, and every
  30 seconds while playing. Less than 5 seconds in, or within 5 seconds of the
  end, is not kept; a song replaced by a different file starts over. Only the
  200 most recent places are remembered.
- **Hold a song** in the list (about a second) to delete it from the watch. A
  page shows the song, its size and where you stopped and asks Keep or Delete.
  Deleting the song that is playing stops the music. Delete cannot be undone.
- The speaker button in the top-right opens "Play on": the watch speaker or a
  Bluetooth speaker that is connected right now. Connect it first in Settings,
  Bluetooth; a speaker that is paired but off or out of range is not listed.
  If Bluetooth is off, turn it on in the quick panel.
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
- Choosing another output while a song plays keeps the audio stack running and
  carries on from the same position: stopping PulseAudio would drop a
  connected Bluetooth speaker. Only a failed connection, a long pause or
  leaving the player idle lets the audio go.
- If the Bluetooth speaker disconnects, switches off, goes out of range or
  Bluetooth is turned off (airplane mode included) while it is the selected
  output, the player falls back to the watch speaker on its own: the selection
  changes to "Watch speaker" and stays there, the audio stack stays up, and a
  song that was playing carries on from the same place at the speaker's own
  volume. The player shows "Speaker disconnected. Playing on the watch." A
  paused song stays paused. Pick the Bluetooth speaker again once it is back.
  This covers a speaker that drops while the audio is up; a speaker that is
  off when you press play still ends in "Could not connect".

## Putting songs on the watch

### Over Wi-Fi (no cable)

In Songs tap the **+** button (or "Add songs" when the library is empty). The
watch turns Wi-Fi on, joins a network it already knows, and shows an address
and a six-digit PIN. On a computer or phone on the **same Wi-Fi**, open that
address in a browser, enter the PIN, then drag in mp3, flac, ogg or wav files
or delete songs. New songs show up in the list as soon as they are saved.

- The watch only joins networks that are already saved in Settings → Wi-Fi. It
  does not host its own hotspot yet.
- The PIN is new for every run. Five wrong PINs lock the page for a while.
  Nothing is reachable without the PIN, and the page is plain HTTP on the
  local network, so use a network you trust.
- Airplane mode wins: with airplane on, the page does not start and the screen
  says so. Wi-Fi is turned off again afterwards unless it was already on.
- Uploads stop at the library limit (1 GiB) and whenever they would leave less
  than 1 GiB free on the watch for the system, sensor data and logs; a
  rejected file is reported in the browser, never half-saved. Songs
  are written to a temporary file and renamed when complete.
- To save battery the page stops by itself after 5 minutes without a request,
  or after 30 minutes at most, and holds a short powerd wake lease only while
  it runs. Tap **Stop** (or leave it) and the radio goes down again.

### With a cable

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
passes its limit (1 GiB by default, `BOLIDE_MUSIC_QUOTA_MB`) and before it
would leave less than the reserve free on the watch (1 GiB by default,
`BOLIDE_MUSIC_RESERVE_MB`). Songs that are already on the watch and over the
limit are shown with a notice but never deleted automatically.

### Space

Music never takes the space the system needs. The limit is the smaller of the
1 GiB library cap and what is left after keeping 1 GiB free for the system,
sensor data and logs, so on a fuller watch the limit shrinks. The service,
the upload page and the cable tool all use the same rule.

The watch plays mp3, flac, ogg and wav. It cannot decode Opus, AAC or webm, so
convert those first (the cable tool does this for you).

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
- The upload page also lives in the service (`UploadSession`), so it survives
  the app window closing and the service does not quit while it runs. The
  session asks `WifiNetwork` to turn Wi-Fi on through MCE (the radio-state
  interface that airplane mode uses), waits for an address on `wlan0`, then
  starts `UploadServer` on port 8080 (or a free port). Nothing listens or
  holds a wake lock when it is off.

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
- `src/powerdaudiolease.*` is the lease client (renews at half the TTL). It
  takes the lease kind ("Audio" or "Wake").
- `src/uploadserver.*` is the small HTTP server (PIN, quota, atomic writes) and
  `src/uploadpage.h` the page it serves; `src/uploadsession.*` runs it for a
  limited time over a `UploadNetwork` (`src/wifinetwork.*` on the watch,
  `tests/fakenetwork.h` in tests).
- `data/` holds the systemd user unit and the D-Bus activation file.
- `tools/bolide-music-push` is the computer-side uploader.

## Tests

`tests/run.sh` builds and runs the Qt tests on the computer: library scan and
limit, lease renewal with a fake transport, output selection against a fake
`pactl`, the player and service on a fake decoder, the upload server over real
loopback sockets (PIN, lockout, quota, dropped connections, timeouts) with a
fake radio, and the real QML driven through the real client and service. It
never touches a device.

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
  With a speaker connected and a song playing, turning airplane on took
  Bluetooth down within 3 s and disconnected the speaker (checked from the
  service state, not by ear); the player then stopped. Since the speaker
  fallback, playback moves to the watch speaker instead.
- Per-file resume, checked over D-Bus: a position is saved on pause and seek,
  survives a service restart, resumes after a cold and a warm start, and is
  cleared at the natural end of a song. A parked song still shows its length.
  Deleting a song and the free-space reserve behave as described above. The
  user saw the progress bars under left-off songs in the library list.
- The Now Playing card in the Glances list shows the loaded song and
  Playing/Paused, and a tap on it opens Songs (checked with injected touches).
  The launcher plugin `006-glances.qml` is installed as a file next to the
  shell binary, so a hand-pushed shell build must push it too.

Not yet verified on the watch: the speaker fallback with a real Bluetooth
speaker (it passes against the fake audio stack, and the watch runs the new
build, but the Edifier was off during the check), the Wi-Fi upload page (the
watch has not yet been seen to join a network), playback on the watch speaker
(audibility), renewal of the audio lease past five minutes, resuming a
left-off song and the hold-to-delete page as the user sees them, next/previous
and the volume buttons.

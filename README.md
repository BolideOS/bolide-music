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
- Playback keeps the audio system and the Bluetooth link alive through a
  powerd audio lease. About a minute after you pause, the app releases the
  lease so the audio system and the radio can power down again.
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

## Layout

- `src/musiclibrary.*` scans the folder and tracks usage against the limit.
- `src/audiosession.*` takes the powerd audio lease, waits for PulseAudio and
  asks `AudioOutput` to prepare the chosen output.
- `src/audiooutput.*` lists paired speakers, connects A2DP over BlueZ, selects
  the PulseAudio sink and reports when it disappears.
- `src/powerdaudiolease.*` is the lease client (renews at half the TTL).
- `tools/bolide-music-push` is the computer-side uploader.

## Tests

`tests/run.sh` builds and runs the Qt tests on the computer (library scan and
limit, lease renewal with a fake transport, output selection against a fake
`pactl`, and session state changes). It never touches a device.

## Verified / not verified

See the end of this file for the latest result; nothing is listed as working
on the watch until it was heard on the watch.

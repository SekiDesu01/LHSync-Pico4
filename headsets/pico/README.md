# Pico 4 headset part

Status: installed on a Pico 4 (system 5.13.7). The daemon sends the factory calibration and all four cameras at 60
frames per second, half of them short, to a test client on the PC. With one 1.0 base station in view, unplugging it removed every
spot in two of the four cameras and most in the other two, so the cameras see its light. With LHSync 2.0.1 on Windows
(SteamVR through Virtual Desktop, two 1.0 base stations, one tracker), and this folder's `headset.json` and zip in
`%LOCALAPPDATA%\LHSync\modules\pico`, it acquired an alignment about 30 seconds after connecting. How accurate the
alignment is has not been checked. It was later tried the same way with the Pico controllers off and on, and worked
both ways; with each, about two minutes with the headset set down logged no dropped camera frames.

## Build and install

```
python tools/build_headsets.py --only pico
adb push build/headsets/out/LHSync-pico.zip /data/local/tmp/
adb shell su -c "magisk --install-module /data/local/tmp/LHSync-pico.zip"
adb reboot
```

The installer marks `pvrcam_tap` for removal (both wrap `pvrtrackingservice`). If tracking stops working after the
restart, remove the module: `adb shell su -c "touch /data/adb/modules/lhsync/remove"`, then `adb reboot`.

## Check on the headset

With a PC running LHSync on the same network:

- `adb logcat -s LHSync`: the daemon's messages.
- `I picotap: largest raw sample N, shift 1`: the samples are 10-bit, so N is at most 1023. The shift can be changed with
  `persist.lhsync.pico_shift`; 0 turns ordinary reflections into bright spots.

## With and without the Pico controllers

The cameras alternate between a short and a long exposure only while the controllers are in use. The tap follows what
the cameras do:

- **Alternating:** the spots are the dots in the short frames. Long frames have no spot list.
- **Every frame long** (for one second): the station lights are picked out of every second long frame by shape: white,
  small, round, with darker surroundings. This takes milliseconds, so it runs on its own low-priority thread. A search
  on the camera threads made the tracking service drop frames (`camera is missing ... dropFrames` in `adb logcat`).

The rig document sets `"blob_px_max": 1600` for these larger spots.

## Calibration

The headset part reads the factory calibration (`/mnt/vendor/persist/pvr/mav0/cam0..cam3/sensor.yaml`) and sends it
as an [`lhsync_rig`](../../docs/headset-part.md#lhsync_rig) document. Pico's omni lens model is fitted with
`fisheye62` (under 0.14 px on the headset tested). `/data/adb/lhsync/pico_rig.json`, when present, is sent instead.

The document sets `"dots": "dim"`: a 1.0 base station was a faint dot in the short frames of the headset tested.

The ids 0, 3, 4, 5 of `AlgorithmManager::onFrameAvailable` are `cam0`, `cam1`, `cam2`, `cam3`: checked by matching
features between live images against the factory extrinsics.

## Open

- **Lamps.** Without the controllers, a small round lamp passes the shape filter. It is left to the PC to reject it.
  The filter was tried in one room.
- **Long frames with the controllers on** are not searched. They may show a station more often than the short ones, but
  searching them was only tried on the camera threads.
- **Controller LEDs.** In the short frames the Pico controllers' LED rings are the most prominent moving spots. How
  LHSync copes with them is not tested.
- **Station dots** in the short frames are faint and intermittent, and have not been told apart from the station's
  reflections.
- The head origin is read from the headset's `config_head.txt`, with inferred axes. A tracker shifts when the wearer turns around.
- SELinux enforcing: the headset tested is permissive.

Host tests, from `headsets/pico/tests`:

```
gcc -I ../../common -I ../device frame_test.c -o frame_test && ./frame_test
gcc -D_USE_MATH_DEFINES -I ../device calib_test.c -o calib_test -lm && ./calib_test
```

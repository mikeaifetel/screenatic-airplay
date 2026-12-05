# Screenatic AirPlay core

The AirPlay receiver core of [Screenatic](https://www.screenatic.com), a screen-mirroring receiver for
Google TV and Fire TV. It is built on [UxPlay](https://github.com/FDH2/UxPlay) and is licensed under
**GPL-3.0** (see `LICENSE`), except the interfaces an app uses to talk to it, which are MIT:
`receiver-api/`, `vega/ipc/` and `protocol/` (see the `LICENSE` file or SPDX header in each).

The Screenatic app uses this core as a separate component: on Android it runs in its own process,
on Vega OS in its own service component. The app talks to it only through the interfaces in
`receiver-api/` (Android) and the two sockets described in `protocol/vega.md` (Vega).

> Status (2026-12): on Vega OS the core runs in its own process; on Android the app still loads
> it in-process (next step).

## Contents

| Path | What it is |
|---|---|
| `protocol-airplay/` | Android library: UxPlay (git submodule, v1.73.7) with our patches (`patches/`), the JNI bridge, H.264/H.265 decoding to a Surface, audio (AAC-ELD, ALAC) through Oboe, mDNS advertising |
| `receiver-api/` | Android library (MIT): the engine interface the app programs against (`ReceiverEngine`, sessions, playback commands) |
| `vega/native/` | Vega OS (Fire TV): the core as the app's headless service. `src/service.ts` is the service's entry (control link, visibility); `RemoteMssePlayer.cpp` sends the picture and sound to the app over the media socket. Still includes the DLNA renderer |
| `vega/ipc/` | Vega OS TurboModule (MIT) for the control link, loaded in both processes |
| `protocol/` | (MIT) `vega.md`: the control link and media socket between the app and the core |
| `scripts/` | Cross-compiling the native dependencies (OpenSSL, libplist; on Vega also FFmpeg's AAC decoder and libFLAC) |

## Build

These modules are built by the app's build, which includes them from a checkout of this repository
(`settings.gradle.kts` / `package.json` point at the paths above). Native dependencies first:

```bash
git submodule update --init
scripts/build-deps.sh            # Android: OpenSSL + libplist for armeabi-v7a / arm64-v8a
scripts/build-deps-vega.sh       # Vega: after one build of vega/native (it uses the SDK's toolchain)
```

Tool versions are listed in the app repository's README ("Build environment").

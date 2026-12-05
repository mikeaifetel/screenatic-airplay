# Screenatic AirPlay core

The AirPlay receiver core of [Screenatic](https://www.screenatic.com), a screen-mirroring receiver for
Google TV and Fire TV. It is built on [UxPlay](https://github.com/FDH2/UxPlay) and is licensed under
**GPL-3.0** (see `LICENSE`), except `receiver-api/`, which is MIT (see `receiver-api/LICENSE`).

The Screenatic app uses this core as a separate component: on Android it runs in its own process,
on Vega OS in its own service component. The app talks to it only through the interfaces in
`receiver-api/` (Android) and the media socket protocol (Vega).

> Status: being split out of [mikeaifetel/screenatic](https://github.com/mikeaifetel/screenatic)
> (2026-12). This first import is the code as it was there; the process split follows.

## Contents

| Path | What it is |
|---|---|
| `protocol-airplay/` | Android library: UxPlay (git submodule, v1.73.7) with our patches (`patches/`), the JNI bridge, H.264/H.265 decoding to a Surface, audio (AAC-ELD, ALAC) through Oboe, mDNS advertising |
| `receiver-api/` | Android library (MIT): the engine interface the app programs against (`ReceiverEngine`, sessions, playback commands) |
| `vega/native/` | Vega OS (Fire TV) TurboModule with the same core |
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

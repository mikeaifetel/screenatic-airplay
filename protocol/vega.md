<!-- SPDX-License-Identifier: MIT -->
# Screenatic on Vega OS: app ↔ AirPlay core protocol

On Vega OS (Fire TV) the AirPlay core (this repository, GPL-3.0) runs as the app's headless
**service component**, in its own process group, so it never shares a process with the app's UI.
The two talk only over the two sockets below. This document and `vega/ipc/` are MIT-licensed so a
closed app can implement its side.

| | Core (service process) | App (UI process) |
|---|---|---|
| Code | `vega/native` (`src/service.ts`, `RemoteMssePlayer.cpp`) | the app's own player and a `ProbeNative` stand-in |
| Control link | `@screenatic-core`, server (`vega/ipc`) | client (`vega/ipc`) |
| Media socket | `@screenatic-media`, server | client, feeding the MSSE player |

Both are abstract Unix sockets: the two components share the network namespace, but each has a
private `/tmp`. They share the app's `/data` (the core keeps its AirPlay device id in
`/data/airplay_device_id`; the app may read it before the first status arrives).

## Framing (both sockets)

All integers little-endian.

| Field | Size | Meaning |
|---|---|---|
| len | u32 | payload length (at most 8 MiB) |
| type | u8 | see below |
| sentNs | u64 | sender's `CLOCK_MONOTONIC` (the same clock in both processes), for latency stats |
| payload | len | |

## Control link (`@screenatic-core`)

Text lines. One client at a time; a new connection replaces the old one.

- type 2, app → core: a request. The core answers with a type-2 frame: `pong …` for `ping …`,
  otherwise `queued <line>` (the request is acted on by the core's JS within ~100 ms).
- type 4, core → app: a notification.

Requests:

| Line | Meaning |
|---|---|
| `start <0\|1> <device name>` | start the receiver (mDNS, AirPlay, DLNA); 1 = debug (diagnostics server on :7000). An empty name means the default, `Screenatic TV` + the last 4 hex digits of the device id; any other name is used as it is (dots become spaces). Ignored if already running, except that it ends a `stop` |
| `rename` | the app has a new name: the core says goodbye (mDNS, SSDP) and ends its process about 1.5 s later; the app relaunches the service and sends `start` with the new name |
| `ready` | the app's player is connected to the media socket |
| `appstate active\|background` | the app's AppState |
| `setPlayback <csv>` | playback state for the sender: `duration,position,rate,ready,buffering,ended,failed,source,closed` (seconds; flags 0/1; source `airplay` or `dlna`) |
| `report <section> <json>` | the app's player state, shown in the core's status under `js` |
| `disconnect` | drop the AirPlay senders (cast time is up) |
| `stop` | hide the receiver and drop the senders until the next `start` (the app closes, or it is too old for the remote rules) |

Notifications:

| Line | Meaning |
|---|---|
| `event <json array>` | receiver events as they come: URL-mode `play`/`cmd`/`volume`, mirror `size`/`mirror`/`disconnected`, music `music`/`track`/`cover`/`progress`, DLNA (`"source":"dlna"`) |
| `status <json>` | the core's status (device name, id, IP, ports, …), once a second while the app is connected |

**Visibility.** The core advertises AirPlay (and DLNA) only while the app is connected, `ready`,
`appstate active`, and not `stop`ped. When the app's connection drops (closed, killed, standby)
the core also drops the AirPlay senders: there is nothing to show them on, and a phone reconnecting
later sends a fresh keyframe, so the core keeps no frames for a late app.

## Media socket (`@screenatic-media`)

The core's player calls (the `MssePlayer` interface, `vega/native/kepler/turbo-modules/MssePlayer.h`),
one frame each, in order. One client at a time.

Core → app:

| Type | Name | Payload | Player call |
|---|---|---|---|
| 0x10 | VIDEO | i64 ptsUs, then one H.264 access unit (Annex-B; SPS/PPS inline before IDRs) | `push(data, size, ptsUs)` |
| 0x11 | AUDIO | u32 samples per channel, then one FLAC frame (44.1 kHz, stereo, 16 bit, 480-sample blocks) | `pushAudio(frame, size, samples)` |
| 0x12 | NEW_STREAM | empty | `newStream()` |
| 0x13 | AUDIO_ONLY | u8 0/1 | `setAudioOnly(on)` |
| 0x14 | COMMAND | UTF-8 query | `command(query)` (the core's own, e.g. debug; see below) |

On connect the core sends NEW_STREAM and AUDIO_ONLY with the current mode.

App → core:

| Type | Name | Payload |
|---|---|---|
| 0x20 | STATUS | UTF-8 JSON: the app player's status, shown in the core's status under `msse.app` |

Player commands from the app itself (`attach`, and `suspend=1`/`suspend=0` around URL playback
and in the background) stay in the app, on its JS thread. Routed through the core they arrived
~1 s late and on the wrong thread (resuming re-attaches the surface, which must happen on the JS
thread), and URL playback stalled.

## Measured (Fire TV Stick 4K Select, 2026-12-04)

Core sent → app player: p50 0.30 ms, p95 1.3 ms. Service process: ~20 MB PSS, 1–2% CPU.

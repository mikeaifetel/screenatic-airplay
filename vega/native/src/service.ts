// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AirPlay core as a headless service component (Vega OS). The app registers these as its
// service's entry points (service.js):
//   HeadlessEntryPointRegistry.registerHeadlessEntryPoint('<pkg>.service::onStartService', () => onStartService)
//
// The app (UI process) connects to CONTROL_ADDR (ScreenaticIpc) and sends request lines:
//   start <debug 0|1> <device name>   start the receiver (mDNS, AirPlay, DLNA); an empty name
//                                     means the default, "Screenatic TV" + 4 hex digits
//   rename                            say goodbye and end this process: the app relaunches the
//                                     service and starts it again with its new name
//   ready                             the app's player is connected to the media socket
//   appstate active|background        the app's AppState
//   setPlayback <csv>                 ProbeNative.setPlayback (URL mode / DLNA progress)
//   report <section> <json>           ProbeNative.report (not "app": visibility is decided here)
//   disconnect                        drop the AirPlay senders (cast time is up)
//   stop                              hide the receiver and drop the senders until the next
//                                     start (the app closes, or is too old for the rules); the
//                                     core keeps running, so the app can come back to it
// and gets notifications:
//   event <json array>                ProbeNative.pollEvents(), as they come
//   status <json>                     ProbeNative.status(), once a second
// The pictures and sound go to the app over the media socket (RemoteMssePlayer.cpp).
//
// Visibility: phones see the receiver only while the app is connected, ready and in front. App in
// the background: hidden (the app suspends its player itself). App gone (killed, standby):
// hidden and AirPlay senders dropped, since there is nothing to show them on.
//
// No react-native imports here: the headless runtime has no UI modules.
import {ScreenaticIpc as Ipc} from '@amazon-devices/screenatic-ipc';
import ProbeNative from './turbo-modules/ProbeNative';

export const CONTROL_ADDR = '@screenatic-core';

let loop: ReturnType<typeof setInterval> | null = null;
let started = false;
let stopped = false;
let uiReady = false;
let uiActive = true;
let visible: boolean | null = null;
let wasConnected = false;
let lastStatus = 0;

function applyVisibility() {
  if (!started) return;
  const connected = Ipc.clientConnected();
  if (wasConnected && !connected) {
    uiReady = false;
    uiActive = true;
    ProbeNative.msseAttach('cmd:disconnect');
  }
  wasConnected = connected;
  const v = connected && uiReady && uiActive && !stopped;
  if (v === visible) return;
  visible = v;
  ProbeNative.report('app', JSON.stringify({state: v ? 'active' : 'background', at: Date.now()}));
}

function handle(line: string) {
  const sp = line.indexOf(' ');
  const cmd = sp < 0 ? line : line.slice(0, sp);
  const arg = sp < 0 ? '' : line.slice(sp + 1);
  try {
    if (cmd === 'start') {
      stopped = false;
      if (!started) {
        const sp2 = arg.indexOf(' ');
        const debug = (sp2 < 0 ? arg : arg.slice(0, sp2)) === '1';
        const name = sp2 < 0 ? '' : arg.slice(sp2 + 1);
        started = true;
        // Hidden until the app is ready (startReceiver begins advertising right away).
        ProbeNative.report('app', JSON.stringify({state: 'background', at: Date.now()}));
        visible = false;
        console.log(`AirPlay core: ${ProbeNative.startReceiver(name, debug)}`);
      }
    } else if (cmd === 'rename') {
      ProbeNative.restart();
    } else if (cmd === 'ready') {
      uiReady = true;
    } else if (cmd === 'appstate') {
      uiActive = arg === 'active';
    } else if (cmd === 'setPlayback') {
      ProbeNative.setPlayback(arg);
    } else if (cmd === 'report') {
      const sp2 = arg.indexOf(' ');
      if (sp2 > 0 && arg.slice(0, sp2) !== 'app') ProbeNative.report(arg.slice(0, sp2), arg.slice(sp2 + 1));
    } else if (cmd === 'disconnect') {
      ProbeNative.msseAttach('cmd:disconnect');
    } else if (cmd === 'stop') {
      // Not ProbeNative.stop(): that ends the receiver for good, but the app sends this when it
      // closes (in-process it stopped the receiver with itself) and comes back with "start".
      stopped = true;
      ProbeNative.msseAttach('cmd:disconnect');
    }
  } catch (e) {
    console.log(`AirPlay core: ${cmd} failed: ${String(e)}`);
  }
}

export async function onStartService(): Promise<void> {
  console.log(`AirPlay core: control ${Ipc.serverStart('unix', CONTROL_ADDR)}`);
  if (loop) return;
  loop = setInterval(() => {
    (JSON.parse(Ipc.pollControl()) as string[]).forEach(handle);
    if (!started) return;
    const ev = ProbeNative.pollEvents();
    if (ev !== '[]') Ipc.notify(`event ${ev}`);
    applyVisibility();
    const now = Date.now();
    if (now - lastStatus >= 1000 && Ipc.clientConnected()) {
      lastStatus = now;
      Ipc.notify(`status ${ProbeNative.status()}`);
    }
  }, 100);
}

export async function onStopService(): Promise<void> {
  if (loop) clearInterval(loop);
  loop = null;
  try {
    ProbeNative.stop();
  } catch {
    // ignore
  }
}

// SPDX-License-Identifier: MIT
import type {KeplerTurboModule} from '@amazon-devices/keplerscript-turbomodule-api';
import {TurboModuleRegistry} from '@amazon-devices/keplerscript-turbomodule-api';

/**
 * Control link between the Screenatic app (UI process) and the AirPlay core (headless service
 * process) on Vega OS. Loaded in both processes. Lines of UTF-8 text in frames of
 *   u32 len (LE) | u8 type | u64 sentMonoNs (LE) | payload
 * type 2 = request (client -> server; the server answers "ping ..." itself, queues the rest for
 * pollControl() and replies "queued <line>"), 4 = notification (server -> client, for the
 * client's pollControl()). The media itself goes over the core's media socket.
 * See protocol/vega.md in the screenatic-airplay repository.
 */
export interface ScreenaticIpc extends KeplerTurboModule {
  /** Server (core): listens on kind "unix" (path, or "@name" for the abstract namespace) or
   *  "tcp" ("127.0.0.1:port"). The newest client replaces the previous one. "ok ..." or an error. */
  serverStart: (kind: string, addr: string) => string;
  /** Server: sends a line to the connected client (its pollControl()). false without a client. */
  notify: (line: string) => boolean;
  /** Server: whether a client is connected. */
  clientConnected: () => boolean;
  /** Client (app): connects; "ok ..." or an error ("error ..."). */
  connect: (kind: string, addr: string) => string;
  /** Client: whether the connection is up. */
  connected: () => boolean;
  /** Client: sends a request and waits for the server's reply. {"reply","rttUs"} or {"error"}. */
  rpc: (line: string, timeoutMs: number) => string;
  /** Both: lines received since the last call (server: requests; client: notifications), as a
   *  JSON array of strings. */
  pollControl: () => string;
  /** Reads a small text file ("" if missing). Both components share the app's /data. */
  readFile: (path: string) => string;
}

export default TurboModuleRegistry.getEnforcing<ScreenaticIpc>('ScreenaticIpc');

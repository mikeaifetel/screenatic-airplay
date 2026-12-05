// SPDX-License-Identifier: MIT
package com.screenatic.core.receiver;

import android.os.Bundle;

/** From the engine's process to the app: state changes and playback commands, in order. */
oneway interface IReceiverCoreCallback {
    void onState(in Bundle state);
    void onPlaybackCommand(in Bundle command);
}

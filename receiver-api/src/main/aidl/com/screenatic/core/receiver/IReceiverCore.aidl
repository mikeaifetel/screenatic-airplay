// SPDX-License-Identifier: MIT
package com.screenatic.core.receiver;

import android.os.Bundle;
import android.view.Surface;
import com.screenatic.core.receiver.IReceiverCoreCallback;

/**
 * A ReceiverEngine running in another process (the AirPlay core in ":airplay"), seen from the app.
 * Bundles: RemoteBundles.kt. Calls are synchronous so setVideoSurface(null) returns only once the
 * engine has let go of the old Surface.
 */
interface IReceiverCore {
    void setCallback(IReceiverCoreCallback callback);
    void start(String deviceName, String deviceId);
    void stop();
    void disconnectClient();
    void setVideoSurface(in Surface surface);
    void reportPlayback(in Bundle status);
}

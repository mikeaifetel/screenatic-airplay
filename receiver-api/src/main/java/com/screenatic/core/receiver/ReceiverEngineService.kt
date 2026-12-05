// SPDX-License-Identifier: MIT
package com.screenatic.core.receiver

import android.app.Service
import android.content.Intent
import android.os.Bundle
import android.os.IBinder
import android.util.Log
import android.view.Surface
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch

/**
 * Runs a [ReceiverEngine] in this service's process and serves it over [IReceiverCore] to
 * [RemoteReceiverEngine] in the app's process. Declare the subclass with its own android:process.
 *
 * When the app unbinds (closed, or its process died) the engine stops: it stops advertising, so
 * senders don't find a receiver with nothing to show them on.
 */
abstract class ReceiverEngineService : Service() {

    protected abstract fun createEngine(): ReceiverEngine

    private lateinit var engine: ReceiverEngine
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    @Volatile private var callback: IReceiverCoreCallback? = null
    /** Binder calls arrive on several threads; the engines expect one caller at a time. */
    private val lock = Any()

    override fun onCreate() {
        super.onCreate()
        engine = createEngine()
        scope.launch {
            engine.state.collect { s -> deliver { it.onState(RemoteBundles.state(s)) } }
        }
        scope.launch {
            engine.playbackCommands.collect { c -> deliver { it.onPlaybackCommand(RemoteBundles.command(c)) } }
        }
    }

    private inline fun deliver(call: (IReceiverCoreCallback) -> Unit) {
        val cb = callback ?: return
        runCatching { call(cb) }.onFailure { Log.w(TAG, "callback failed: $it") }
    }

    private val binder = object : IReceiverCore.Stub() {
        override fun setCallback(cb: IReceiverCoreCallback?) {
            callback = cb
            // The current state, which the collector above may have sent before there was a callback.
            cb?.let { runCatching { it.onState(RemoteBundles.state(engine.state.value)) } }
        }

        override fun start(deviceName: String, deviceId: String) =
            synchronized(lock) { engine.start(ReceiverConfig(deviceName = deviceName, deviceId = deviceId)) }

        override fun stop() = synchronized(lock) { engine.stop() }

        override fun disconnectClient() = synchronized(lock) { engine.disconnectClient() }

        override fun setVideoSurface(surface: Surface?) = synchronized(lock) { engine.setVideoSurface(surface) }

        override fun reportPlayback(status: Bundle) = engine.reportPlayback(RemoteBundles.status(status))
    }

    override fun onBind(intent: Intent): IBinder = binder

    override fun onUnbind(intent: Intent): Boolean {
        callback = null
        synchronized(lock) { engine.stop() }
        return false
    }

    override fun onDestroy() {
        synchronized(lock) { engine.stop() }
        scope.cancel()
        super.onDestroy()
    }

    private companion object {
        const val TAG = "ReceiverEngineService"
    }
}

// SPDX-License-Identifier: MIT
package com.screenatic.core.receiver

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.os.Bundle
import android.os.IBinder
import android.util.Log
import android.view.Surface
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow

/**
 * A [ReceiverEngine] that runs in another process: binds [service] (a [ReceiverEngineService])
 * and talks to it over [IReceiverCore]. Used by the app for the AirPlay core (GPL-3.0), which must
 * not share a process with it.
 *
 * The engine's process keeps the app's priority (BIND_IMPORTANT). If it dies, the system restarts
 * it while the binding lasts; the state reads Stopped meanwhile, and on reconnect the callback,
 * Surface and start() are sent again.
 */
class RemoteReceiverEngine(
    context: Context,
    override val protocol: Protocol,
    private val service: ComponentName,
) : ReceiverEngine {

    private val app = context.applicationContext

    private val _state = MutableStateFlow<EngineState>(EngineState.Stopped)
    override val state: StateFlow<EngineState> = _state.asStateFlow()

    private val commands = MutableSharedFlow<PlaybackCommand>(extraBufferCapacity = 16)
    override val playbackCommands: Flow<PlaybackCommand> = commands.asSharedFlow()

    @Volatile private var core: IReceiverCore? = null
    /** Non-null between start() and stop(). */
    @Volatile private var config: ReceiverConfig? = null
    @Volatile private var surface: Surface? = null
    private var bound = false

    private val callback = object : IReceiverCoreCallback.Stub() {
        override fun onState(state: Bundle) {
            _state.value = sameArtwork(RemoteBundles.state(state), _state.value)
        }

        override fun onPlaybackCommand(command: Bundle) {
            RemoteBundles.command(command)?.let { commands.tryEmit(it) }
        }
    }

    private val connection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName, binder: IBinder) {
            val c = IReceiverCore.Stub.asInterface(binder)
            core = c
            remote("connect") {
                c.setCallback(callback)
                surface?.let { c.setVideoSurface(it) }
                config?.let { c.start(it.deviceName, it.deviceId) }
            }
        }

        override fun onServiceDisconnected(name: ComponentName) {
            Log.w(TAG, "$protocol engine process gone; the system restarts it")
            core = null
            _state.value = EngineState.Stopped
        }

        override fun onBindingDied(name: ComponentName) {
            synchronized(this@RemoteReceiverEngine) {
                if (bound) runCatching { app.unbindService(this) }
                bound = false
                if (config != null) bind()
            }
        }
    }

    @Synchronized
    override fun start(config: ReceiverConfig) {
        this.config = config
        if (!bound) bind() else core?.let { c -> remote("start") { c.start(config.deviceName, config.deviceId) } }
    }

    private fun bind() {
        bound = app.bindService(
            Intent().setComponent(service), connection,
            Context.BIND_AUTO_CREATE or Context.BIND_IMPORTANT,
        )
        if (!bound) _state.value = EngineState.Error("cannot bind ${service.className}")
    }

    @Synchronized
    override fun stop() {
        config = null
        core?.let { c -> remote("stop") { c.stop() } }
        if (bound) runCatching { app.unbindService(connection) }
        bound = false
        core = null
        _state.value = EngineState.Stopped
    }

    override fun disconnectClient() {
        core?.let { c -> remote("disconnect") { c.disconnectClient() } }
    }

    override fun setVideoSurface(surface: Surface?) {
        this.surface = surface
        core?.let { c -> remote("surface") { c.setVideoSurface(surface) } }
    }

    override fun reportPlayback(status: PlaybackStatus) {
        core?.let { c -> remote("playback") { c.reportPlayback(RemoteBundles.status(status)) } }
    }

    private inline fun remote(what: String, call: () -> Unit) {
        runCatching(call).onFailure { Log.w(TAG, "$protocol $what failed: $it") }
    }

    private companion object {
        const val TAG = "RemoteReceiverEngine"

        /** Keep the previous artwork array when the bytes are the same: NowPlaying compares it by
         *  reference, and every state update arrives with a fresh copy. */
        fun sameArtwork(next: EngineState, prev: EngineState): EngineState {
            val n = (next as? EngineState.Connected)?.nowPlaying ?: return next
            val p = (prev as? EngineState.Connected)?.nowPlaying ?: return next
            val a = n.artwork ?: return next
            return if (p.artwork != null && a.contentEquals(p.artwork)) {
                (next as EngineState.Connected).copy(nowPlaying = n.copy(artwork = p.artwork))
            } else next
        }
    }
}

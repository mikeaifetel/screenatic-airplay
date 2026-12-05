// SPDX-License-Identifier: MIT
package com.screenatic.core.receiver

import android.os.Bundle

/**
 * [EngineState], [PlaybackStatus] and [PlaybackCommand] as Bundles, for [IReceiverCore] /
 * [IReceiverCoreCallback]. Times stay in elapsedRealtime, which is the same clock in every process.
 */
internal object RemoteBundles {

    fun state(s: EngineState): Bundle = Bundle().apply {
        when (s) {
            EngineState.Stopped -> putString("t", "stopped")
            EngineState.Advertising -> putString("t", "advertising")
            is EngineState.Error -> {
                putString("t", "error")
                putString("message", s.message)
            }
            is EngineState.Connected -> {
                putString("t", "connected")
                putString("clientName", s.clientName)
                putString("kind", s.kind.name)
                putString("mediaUrl", s.mediaUrl)
                putLong("startPositionMs", s.startPositionMs)
                putInt("videoWidth", s.videoWidth)
                putInt("videoHeight", s.videoHeight)
                s.nowPlaying?.let { putBundle("nowPlaying", nowPlaying(it)) }
                putString("mediaType", s.mediaType.name)
                putFloat("playerVolume", s.playerVolume)
            }
        }
    }

    fun state(b: Bundle): EngineState = when (b.getString("t")) {
        "advertising" -> EngineState.Advertising
        "error" -> EngineState.Error(b.getString("message").orEmpty())
        "connected" -> EngineState.Connected(
            clientName = b.getString("clientName").orEmpty(),
            kind = SessionKind.valueOf(b.getString("kind") ?: SessionKind.MIRROR.name),
            mediaUrl = b.getString("mediaUrl"),
            startPositionMs = b.getLong("startPositionMs"),
            videoWidth = b.getInt("videoWidth"),
            videoHeight = b.getInt("videoHeight"),
            nowPlaying = b.getBundle("nowPlaying")?.let { nowPlaying(it) },
            mediaType = MediaType.valueOf(b.getString("mediaType") ?: MediaType.VIDEO.name),
            playerVolume = b.getFloat("playerVolume", 1f),
        )
        else -> EngineState.Stopped
    }

    private fun nowPlaying(n: NowPlaying): Bundle = Bundle().apply {
        putString("title", n.title)
        putString("artist", n.artist)
        putString("album", n.album)
        putByteArray("artwork", n.artwork)
        putString("artworkUrl", n.artworkUrl)
        putLong("positionMs", n.positionMs)
        putLong("durationMs", n.durationMs)
        putLong("progressAtMs", n.progressAtMs)
        putBoolean("playing", n.playing)
    }

    private fun nowPlaying(b: Bundle) = NowPlaying(
        title = b.getString("title").orEmpty(),
        artist = b.getString("artist").orEmpty(),
        album = b.getString("album").orEmpty(),
        artwork = b.getByteArray("artwork"),
        artworkUrl = b.getString("artworkUrl"),
        positionMs = b.getLong("positionMs"),
        durationMs = b.getLong("durationMs"),
        progressAtMs = b.getLong("progressAtMs"),
        playing = b.getBoolean("playing", true),
    )

    fun status(s: PlaybackStatus): Bundle = Bundle().apply {
        putLong("durationMs", s.durationMs)
        putLong("positionMs", s.positionMs)
        putBoolean("playing", s.playing)
        putBoolean("ready", s.ready)
        putBoolean("buffering", s.buffering)
        putBoolean("ended", s.ended)
        putBoolean("failed", s.failed)
    }

    fun status(b: Bundle) = PlaybackStatus(
        durationMs = b.getLong("durationMs"),
        positionMs = b.getLong("positionMs"),
        playing = b.getBoolean("playing"),
        ready = b.getBoolean("ready"),
        buffering = b.getBoolean("buffering"),
        ended = b.getBoolean("ended"),
        failed = b.getBoolean("failed"),
    )

    fun command(c: PlaybackCommand): Bundle = Bundle().apply {
        when (c) {
            is PlaybackCommand.Seek -> {
                putString("t", "seek")
                putLong("positionMs", c.positionMs)
            }
            is PlaybackCommand.SetPlaying -> {
                putString("t", "playing")
                putBoolean("playing", c.playing)
            }
        }
    }

    fun command(b: Bundle): PlaybackCommand? = when (b.getString("t")) {
        "seek" -> PlaybackCommand.Seek(b.getLong("positionMs"))
        "playing" -> PlaybackCommand.SetPlaying(b.getBoolean("playing"))
        else -> null
    }
}

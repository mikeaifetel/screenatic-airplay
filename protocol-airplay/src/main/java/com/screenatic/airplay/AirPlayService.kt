package com.screenatic.airplay

import com.screenatic.core.receiver.ReceiverEngine
import com.screenatic.core.receiver.ReceiverEngineService

/**
 * The AirPlay core in its own process (":airplay", see AndroidManifest.xml): the app reaches it
 * only through receiver-api's RemoteReceiverEngine (Binder IPC), so UxPlay (GPL-3.0) never shares
 * a process with the app. Video is still decoded here, onto the app's Surface; audio plays here.
 */
class AirPlayService : ReceiverEngineService() {
    override fun createEngine(): ReceiverEngine = AirPlayEngine(this)
}

package com.screenatic.airplay

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.os.Handler
import android.os.Looper
import android.util.Log

/**
 * Publishes `_airplay._tcp` and `_raop._tcp` over mDNS.
 *
 * First pass uses the platform NsdManager. Known issue: TXT records via NsdManager
 * are unreliable on some older Android TV / Fire OS builds. If iPhones don't see
 * the TV, swap this for an embedded responder (e.g. mDNSResponder or jmDNS).
 */
internal class AirPlayAdvertiser(context: Context) {

    private val nsd = context.getSystemService(Context.NSD_SERVICE) as NsdManager
    private val listeners = mutableListOf<NsdManager.RegistrationListener>()
    private val handler = Handler(Looper.getMainLooper())

    fun register(
        deviceName: String,
        deviceId: String,
        airplayPort: Int,
        raopPort: Int,
        airplayTxt: Map<String, String>,
        raopTxt: Map<String, String>,
    ) {
        publish(deviceName, "_airplay._tcp", airplayPort, airplayTxt)
        // RAOP instance name is "<deviceid without colons>@<name>"
        publish("${deviceId.replace(":", "")}@$deviceName", "_raop._tcp", raopPort, raopTxt)
    }

    @Synchronized
    fun unregister() {
        listeners.forEach { runCatching { nsd.unregisterService(it) } }
        listeners.clear()
    }

    /**
     * A name the system refuses (e.g. the user named the receiver after the TV itself, which the
     * TV already uses for its own services) is retried as "name (2)", "name (3)", as DNS-SD does.
     * Android 14's NsdService logs such a conflict without calling either callback, so a
     * registration that hasn't completed after [RETRY_MS] counts as failed too.
     */
    private fun publish(name: String, type: String, port: Int, txt: Map<String, String>, attempt: Int = 1) {
        val info = NsdServiceInfo().apply {
            serviceName = if (attempt == 1) name else "$name ($attempt)"
            serviceType = type
            setPort(port)
            txt.forEach { (k, v) ->
                runCatching { setAttribute(k, v) }.onFailure { Log.w(TAG, "TXT $k rejected: ${it.message}") }
            }
        }
        val listener = object : NsdManager.RegistrationListener {
            @Volatile var done = false
            override fun onServiceRegistered(info: NsdServiceInfo) {
                done = true
                Log.i(TAG, "registered ${info.serviceName} $type")
            }
            override fun onRegistrationFailed(info: NsdServiceInfo, code: Int) {
                done = true
                Log.e(TAG, "register ${info.serviceName} $type failed: $code")
                retry(this)
            }
            fun retry(self: NsdManager.RegistrationListener) = synchronized(this@AirPlayAdvertiser) {
                if (attempt < MAX_ATTEMPTS && listeners.remove(self)) publish(name, type, port, txt, attempt + 1)
            }
            override fun onServiceUnregistered(info: NsdServiceInfo) = Unit
            override fun onUnregistrationFailed(info: NsdServiceInfo, code: Int) = Unit
        }
        synchronized(this) { listeners += listener }
        nsd.registerService(info, NsdManager.PROTOCOL_DNS_SD, listener)
        handler.postDelayed({
            if (!listener.done && synchronized(this) { listener in listeners }) {
                Log.w(TAG, "register ${info.serviceName} $type: no answer, trying another name")
                runCatching { nsd.unregisterService(listener) }
                listener.retry(listener)
            }
        }, RETRY_MS)
    }

    private companion object {
        const val TAG = "AirPlayAdvertiser"
        const val MAX_ATTEMPTS = 3
        const val RETRY_MS = 3_000L
    }
}

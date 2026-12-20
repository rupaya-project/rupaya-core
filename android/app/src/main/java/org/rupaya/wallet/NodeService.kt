package org.rupaya.wallet

import android.Manifest
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.net.Inet4Address

/**
 * Keeps the node (and the miner, under its pause rules) running with the screen off or the app
 * swiped away: a foreground service with an ongoing notification (height, peers, mining) and a
 * Stop button. The node and the AppModel live in this process; the service only keeps the process
 * up and drives AppModel.serviceTick. A partial wake lock is held only while the miner runs.
 * Type specialUse, not dataSync: Android 15 limits dataSync to 6 hours a day, and a node is not a
 * sync job; F-Droid has no store review for the subtype.
 */
class NodeService : Service() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private var wake: PowerManager.WakeLock? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val m = MainActivity.shared
        if (m == null && intent?.action != ACTION_STOP) {
            // START_STICKY brought us back after the low-memory killer took the process: the
            // wallet is locked and the node gone. Say so instead of dying silently; the
            // passphrase is never kept anywhere, so only the user can start it again.
            stopped(this)
            stopSelf()
            return START_NOT_STICKY
        }
        if (intent?.action == ACTION_STOP || m == null) {
            scope.launch {
                m?.stopAll()
                release()
                stopForeground(STOP_FOREGROUND_REMOVE)
                stopSelf()
            }
            return START_NOT_STICKY
        }
        channels(this)
        val n = status(m)
        if (Build.VERSION.SDK_INT >= 34) startForeground(ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE)
        else startForeground(ID, n)
        if (!running) {
            running = true
            scope.launch {
                while (true) {
                    runCatching { m.serviceTick() }
                    holdWakeLock(mineLine(m.mining, m.mineWanted).wakeLock)
                    getSystemService(NotificationManager::class.java).notify(ID, status(m))
                    delay(15_000)
                }
            }
        }
        // Killed for memory: Android restarts the service, which then tells the user (above).
        return START_STICKY
    }

    private var running = false

    private fun holdWakeLock(on: Boolean) {
        if (on && wake == null) {
            wake = getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "rupaya:miner").also {
                it.setReferenceCounted(false)
                it.acquire()
            }
        } else if (!on) release()
    }

    private fun release() {
        wake?.let { if (it.isHeld) it.release() }
        wake = null
    }

    override fun onDestroy() {
        release()
        scope.cancel()
        super.onDestroy()
    }

    private fun status(m: AppModel): Notification {
        val i = m.info
        val peers = resources.getQuantityString(R.plurals.connected_nodes, i?.peers ?: 0, i?.peers ?: 0)
        val mining = when (mineLine(m.mining, m.mineWanted)) {
            MineLine.MINING -> getString(R.string.status_mining)
            MineLine.PAUSED -> getString(R.string.status_mining_paused)
            MineLine.NONE -> null
        }
        val reach = getString(if (m.reach?.reachable == true) R.string.reach_yes else R.string.reach_no)
        val stop = PendingIntent.getService(this, 1, Intent(this, NodeService::class.java).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE)
        return builder(this, CH_NODE)
            .setContentTitle(if (i == null) getString(R.string.status_starting) else getString(R.string.status_height, i.height))
            .setContentText(listOfNotNull(peers, mining).joinToString(" · "))
            .setStyle(Notification.BigTextStyle().bigText(listOfNotNull(peers, mining, reach).joinToString("\n")))
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .addAction(Notification.Action.Builder(null, getString(R.string.status_stop), stop).build())
            .build()
    }

    companion object {
        const val ID = 1
        const val ACTION_STOP = "org.rupaya.wallet.STOP"
        const val CH_NODE = "node"
        const val CH_STOPPED = "stopped"
        private val CHANNELS = mapOf(
            CH_NODE to R.string.channel_node,
            CH_STOPPED to R.string.channel_stopped,
            Note.RECEIVED_SEEN.name to R.string.channel_received,
            Note.RECEIVED_CONFIRMED.name to R.string.channel_received_confirmed,
            Note.SENT_CONFIRMED.name to R.string.channel_sent,
            Note.BLOCK_FOUND.name to R.string.channel_block,
        )

        fun start(ctx: Context) {
            val i = Intent(ctx, NodeService::class.java)
            if (Build.VERSION.SDK_INT >= 26) ctx.startForegroundService(i) else ctx.startService(i)
        }

        fun channels(ctx: Context) {
            val nm = ctx.getSystemService(NotificationManager::class.java)
            CHANNELS.forEach { (id, label) ->
                val importance = if (id == CH_NODE) NotificationManager.IMPORTANCE_LOW else NotificationManager.IMPORTANCE_DEFAULT
                nm.createNotificationChannel(NotificationChannel(id, ctx.getString(label), importance))
            }
        }

        private fun builder(ctx: Context, channel: String): Notification.Builder {
            val open = PendingIntent.getActivity(ctx, 0, Intent(ctx, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
                PendingIntent.FLAG_IMMUTABLE)
            return Notification.Builder(ctx, channel).setSmallIcon(R.drawable.ic_launcher_fg).setContentIntent(open)
        }

        fun stopped(ctx: Context) {
            if (Build.VERSION.SDK_INT >= 33 &&
                ctx.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) return
            channels(ctx)
            ctx.getSystemService(NotificationManager::class.java).notify(ID + 2, builder(ctx, CH_STOPPED)
                .setContentTitle(ctx.getString(R.string.stopped_title)).setContentText(ctx.getString(R.string.stopped_body))
                .setStyle(Notification.BigTextStyle().bigText(ctx.getString(R.string.stopped_body))).setAutoCancel(true).build())
        }

        /** Per-txid notes, one block-found notification updated in place, summaries for bursts. */
        fun post(ctx: Context, posts: List<Post>) {
            if (Build.VERSION.SDK_INT >= 33 &&
                ctx.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) return
            channels(ctx)
            val nm = ctx.getSystemService(NotificationManager::class.java)
            val r = ctx.resources
            for (post in posts) {
                val (tag, note, title, text) = when (post) {
                    is Post.Blocks -> Quad("blocks", Note.BLOCK_FOUND, ctx.getString(R.string.note_block, post.latest.height ?: 0),
                        if (post.sinceOpened > 1) r.getQuantityString(R.plurals.note_blocks_since, post.sinceOpened, post.sinceOpened)
                        else ctx.getString(R.string.note_block_body, Amount.format(post.latest.amount) + " RUPX"))
                    is Post.Summary -> Quad("summary:${post.note.name}", post.note, ctx.getString(when (post.note) {
                        Note.RECEIVED_SEEN -> R.string.note_received
                        Note.RECEIVED_CONFIRMED -> R.string.note_received_confirmed
                        else -> R.string.note_sent
                    }), r.getQuantityString(when (post.note) {
                        Note.RECEIVED_SEEN -> R.plurals.note_many_arriving
                        Note.RECEIVED_CONFIRMED -> R.plurals.note_many_received
                        else -> R.plurals.note_many_sent
                    }, post.count, post.count))
                    is Post.One -> {
                        val amount = Amount.format(post.payment.amount) + " RUPX"
                        val (t, x) = when (post.note) {
                            Note.RECEIVED_SEEN -> ctx.getString(R.string.note_received) to ctx.getString(R.string.note_received_body, amount)
                            Note.RECEIVED_CONFIRMED -> ctx.getString(R.string.note_received_confirmed) to ctx.getString(R.string.note_received_confirmed_body, amount)
                            Note.SENT_CONFIRMED -> ctx.getString(R.string.note_sent) to ctx.getString(R.string.note_sent_body, amount)
                            Note.BLOCK_FOUND -> ctx.getString(R.string.note_block, post.payment.height ?: 0) to ctx.getString(R.string.note_block_body, amount)
                        }
                        Quad("${post.note.name}:${post.payment.txid}", post.note, t, x)
                    }
                }
                // Same tag and id: the block notification is replaced in place, not stacked.
                nm.notify(tag, ID + 1, builder(ctx, note.name).setContentTitle(title).setContentText(text)
                    .setOnlyAlertOnce(post is Post.Blocks).setAutoCancel(true).build())
            }
        }

        /**
         * Wi-Fi, not metered, charging, the setting on, and the Wi-Fi gateway (IPv4), which the node
         * cannot read itself: SELinux hides /proc/net/route from apps.
         */
        fun conditions(ctx: Context, net: Network, allowed: Boolean): Pair<Boolean, String?> {
            val cm = ctx.getSystemService(ConnectivityManager::class.java) ?: return false to null
            val active = cm.activeNetwork
            val caps = active?.let { cm.getNetworkCapabilities(it) }
            val wifi = caps?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true
            val unmetered = caps?.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED) == true
            val plugged = MainActivity.power(ctx)?.plugged == true
            val want = shouldListen(net, wifi, unmetered, plugged, allowed)
            val gw = if (!want) null else active?.let { cm.getLinkProperties(it) }?.routes
                ?.firstOrNull { it.isDefaultRoute && it.gateway is Inet4Address }?.gateway?.hostAddress
            return want to gw
        }
    }
}

private data class Quad(val tag: String, val note: Note, val title: String, val text: String)

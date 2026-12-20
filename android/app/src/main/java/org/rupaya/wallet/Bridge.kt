package org.rupaya.wallet

/** The seam between the screens and the C core, so screen logic can be tested on a fake. */
interface Bridge {
    fun call(args: List<String>, passphrase: String? = null): String
    fun startNode(args: List<String>): Boolean
    /** Whether the node thread still runs (it ends after the `stop` call). */
    fun nodeRunning(): Boolean = false
    fun qr(text: String): QrMatrix?
    fun mineStart(rpc: String, key: String, threads: Int): Boolean
    fun mineStop()
    fun mineStatus(): LongArray
}

class QrMatrix(val width: Int, private val modules: ByteArray) {
    fun dark(x: Int, y: Int): Boolean = modules[y * width + x].toInt() != 0
}

object NativeBridge : Bridge {
    override fun call(args: List<String>, passphrase: String?): String = Rupx.call(args.toTypedArray(), passphrase)
    override fun startNode(args: List<String>): Boolean = Rupx.startNode(args.toTypedArray()) == 0
    override fun nodeRunning() = Rupx.nodeRunning()
    override fun mineStart(rpc: String, key: String, threads: Int) = Rupx.mineStart(rpc, key, threads) == 0
    override fun mineStop() = Rupx.mineStop()
    override fun mineStatus(): LongArray = Rupx.mineStatus()
    override fun qr(text: String): QrMatrix? = Rupx.qr(text)?.let { b ->
        val w = b[0].toInt() and 0xff
        QrMatrix(w, b.copyOfRange(1, 1 + w * w))
    }
}

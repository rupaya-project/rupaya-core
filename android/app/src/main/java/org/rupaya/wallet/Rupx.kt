package org.rupaya.wallet

/** The native core (librupx.so): rupx-cli's commands and JSON, and the node on a thread. */
object Rupx {
    init { System.loadLibrary("rupx") }

    /** One rupx-cli command line, without the program name. Returns its JSON lines. */
    @JvmStatic external fun call(args: Array<String>, passphrase: String?): String

    /** Start rupxd with these arguments on a background thread. 0 when started. */
    @JvmStatic external fun startNode(args: Array<String>): Int

    @JvmStatic external fun nodeRunning(): Boolean

    /** Mine to `key` (hex mining key) through the node at `rpc`, on `threads` threads. 0 when started. */
    @JvmStatic external fun mineStart(rpc: String, key: String, threads: Int): Int

    /** Stop mining and wait until it has. */
    @JvmStatic external fun mineStop()

    /** {mining 0/1, hashes since start, threads, blocks accepted, problem: 0 none, 1 no node, 2 no template, 3 no memory}. */
    @JvmStatic external fun mineStatus(): LongArray

    /** QR modules: byte 0 is the width w, then w*w bytes, 1 = dark. Null if it does not fit. */
    @JvmStatic external fun qr(text: String): ByteArray?
}

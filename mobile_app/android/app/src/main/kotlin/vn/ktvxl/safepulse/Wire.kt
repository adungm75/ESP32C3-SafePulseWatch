package vn.ktvxl.safepulse

import java.nio.ByteBuffer
import java.nio.ByteOrder

object Wire {
    fun ack(b: ByteArray, code: Int) = byteArrayOf(1) + b.copyOfRange(2, 10) + code.toByte()

    fun packets(name: String, value: String): List<Pair<Int, ByteArray>> {
        val b = ByteBuffer.allocate(6).order(ByteOrder.LITTLE_ENDIAN).put(1)
        return when (name) {
            "sync" ->
                listOf(7 to b.put(3).putInt((System.currentTimeMillis() / 1000).toInt()).array())
            "defaults",
            "measure" -> listOf(7 to byteArrayOf(1, if (name == "measure") 1 else 2))
            "config" -> {
                val (a, p, t) = value.split(",").map { it.toInt() }
                require(a in 180..700 && p in 10..3600 && t in 5..120)
                listOf(6 to b.putShort(a.toShort()).putShort(p.toShort()).put(t.toByte()).array())
            }
            "wifi",
            "bot" -> {
                val chunks = value.toByteArray().toList().chunked(16)
                require(chunks.size in 1..8)
                val tx = System.nanoTime().toByte()
                chunks.mapIndexed { i, c ->
                    (if (name == "wifi") 9 else 8) to
                        (byteArrayOf(1, tx, i.toByte(), chunks.size.toByte()) + c.toByteArray())
                }
            }
            else -> error("command")
        }
    }
}

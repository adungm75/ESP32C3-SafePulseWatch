import vn.ktvxl.safepulse.Wire

fun main() {
    val input =
        "0101080706050403020100000000ffffff".chunked(2).map { it.toInt(16).toByte() }.toByteArray()
    check(Wire.ack(input, 1).joinToString("") { "%02x".format(it) } == "01080706050403020101")
    check(Wire.packets("wifi", "x".repeat(32)).map { it.second.size } == listOf(20, 20))
    check(runCatching { Wire.packets("config", "179,30,15") }.isFailure)
    check(
        Wire.packets("config", "270,30,15")
            .single()
            .second
            .contentEquals(byteArrayOf(1, 14, 1, 30, 0, 15))
    )
    println("PASS ACK vector, fragmentation, config bounds, little endian")
}

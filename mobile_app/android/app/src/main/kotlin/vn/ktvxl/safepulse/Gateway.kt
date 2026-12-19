package vn.ktvxl.safepulse

import android.app.*
import android.bluetooth.*
import android.content.*
import android.location.LocationManager
import android.os.*
import java.util.UUID
import java.util.concurrent.Executors

class Gateway : Service() {
    companion object {
        var instance: Gateway? = null
        @Volatile var status = "Đã tắt"
    }

    private val db by lazy { Database(this) }
    private val h = Handler(Looper.getMainLooper())
    private val jobs = Executors.newSingleThreadScheduledExecutor()
    private var g: BluetoothGatt? = null
    private var device: BluetoothDevice? = null
    private var failures = 0
    private var next = 0L
    private var running = false

    private fun uuid(n: Int) = UUID.fromString("7bf0100" + n + "-2f93-4123-9811-006000000001")

    private fun note(text: String) =
        Notification.Builder(this, "pulse")
            .setSmallIcon(android.R.drawable.ic_dialog_alert)
            .setContentTitle("SafePulse")
            .setContentText(text)
            .build()

    override fun onBind(intent: Intent?) = null

    override fun onCreate() {
        super.onCreate()
        getSystemService(NotificationManager::class.java)
            .createNotificationChannel(NotificationChannel("pulse", "SafePulse SOS", 4))
        startForeground(100, note("Gateway đang chạy"))
        running = true
        instance = this
        jobs.scheduleWithFixedDelay(
            { runCatching { deliver() } },
            1,
            2,
            java.util.concurrent.TimeUnit.SECONDS,
        )
    }

    private fun deliver() {
        if (SystemClock.elapsedRealtime() < next) return
        val row = db.query("SELECT * FROM sos WHERE state=2 LIMIT 1").firstOrNull() ?: return
        val loc =
            runCatching {
                    val lm = getSystemService(LocationManager::class.java)
                    val l =
                        lm.getProviders(true)
                            .mapNotNull { lm.getLastKnownLocation(it) }
                            .maxByOrNull { it.time }
                    if (l != null && System.currentTimeMillis() - l.time in 0..120000)
                        " GPS phone " +
                            l.latitude +
                            "," +
                            l.longitude +
                            " ±" +
                            l.accuracy +
                            "m @" +
                            l.time
                    else ""
                }
                .getOrDefault("")
        if (runCatching { Vault(this).send(row.getValue("body") + loc) }.getOrDefault(false)) {
            db.writableDatabase.execSQL(
                "UPDATE sos SET state=3 WHERE id=?",
                arrayOf(row.getValue("id")),
            )
            failures = 0
        } else {
            failures = minOf(7, failures + 1)
            next = SystemClock.elapsedRealtime() + (1000L shl failures)
        }
    }

    override fun onStartCommand(i: Intent?, flags: Int, startId: Int): Int {
        val prefs = getSharedPreferences("ble", 0)
        val addr =
            i?.getStringExtra("address")
                ?: prefs.getString("address", null)
                ?: return START_NOT_STICKY
        prefs.edit().putString("address", addr).apply()
        device = getSystemService(BluetoothManager::class.java).adapter.getRemoteDevice(addr)
        connect()
        return START_STICKY
    }

    private fun connect() {
        if (!running) return
        writes.clear()
        writing = false
        g?.close()
        status = "Đang kết nối"
        g = device?.connectGatt(this, false, callback, BluetoothDevice.TRANSPORT_LE)
    }

    private fun chr(n: Int) = g?.getService(uuid(0))?.getCharacteristic(uuid(n))

    private fun subscribe(n: Int) {
        val c = chr(n) ?: return
        g?.setCharacteristicNotification(c, true)
        val d = c.getDescriptor(UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")) ?: return
        d.value =
            if (n == 1) BluetoothGattDescriptor.ENABLE_INDICATION_VALUE
            else BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
        g?.writeDescriptor(d)
    }

    private val writes = ArrayDeque<Pair<Int, ByteArray>>()
    private var writing = false

    fun command(name: String, value: String) {
        check(g?.device?.bondState == BluetoothDevice.BOND_BONDED && writes.isEmpty() && !writing)
        writes.addAll(Wire.packets(name, value))
        pump()
    }

    private fun pump() {
        if (writing || writes.isEmpty()) return
        val (n, p) = writes.removeFirst()
        val c = chr(n)
        if (c != null) {
            c.value = p
            writing = g?.writeCharacteristic(c) == true
        }
        if (!writing) {
            writes.clear()
            status = "BLE bận, thử lại"
        }
    }

    private fun ack(b: ByteArray, code: Int) {
        writes.addFirst(2 to Wire.ack(b, code))
        pump()
    }

    private fun receive(c: BluetoothGattCharacteristic, b: ByteArray) {
        if (b.firstOrNull()?.toInt() != 1) return
        when (c.uuid) {
            uuid(1) ->
                if (b.size == 17 && b[1].toInt() in 1..3) {
                    val fresh = db.event(b)
                    if (fresh)
                        getSystemService(NotificationManager::class.java)
                            .notify(Database.hex(b).hashCode(), note("SOS #" + Database.hex(b)))
                    ack(b, 1)
                }
            uuid(3) ->
                if (b.size == 10) {
                    val frame = byteArrayOf(1, 0) + b.copyOfRange(1, 9)
                    val id = Database.hex(frame)
                    val state = b[9].toInt()
                    if (state in 1..3)
                        db.writableDatabase.execSQL(
                            "UPDATE sos SET state=? WHERE id=? AND state=0",
                            arrayOf(state, id),
                        )
                    if (
                        state == 2 &&
                            db.query("SELECT state FROM sos WHERE id='" + id + "'")
                                .firstOrNull()
                                ?.get("state") == "3"
                    )
                        ack(frame, 2)
                }
            uuid(5) ->
                if (b.size == 9) {
                    fun v(i: Int) = (b[i].toInt() and 255).takeUnless { it == 255 }
                    db.writableDatabase.execSQL(
                        "INSERT OR REPLACE INTO samples VALUES(?,?,?,?,?,?)",
                        arrayOf(
                            System.currentTimeMillis() / 10000 * 10,
                            v(1),
                            v(2),
                            v(3),
                            v(4),
                            Database.uint(b, 5),
                        ),
                    )
                }
        }
    }

    private val callback =
        object : BluetoothGattCallback() {
            override fun onCharacteristicWrite(
                a: BluetoothGatt,
                c: BluetoothGattCharacteristic,
                s: Int,
            ) {
                h.post {
                    if (a !== g) return@post
                    writing = false
                    if (s != 0) {
                        writes.clear()
                        status = "Ghi BLE lỗi " + s
                    } else {
                        if (writes.isEmpty() && c.uuid != uuid(2)) status = "Đã ghi BLE"
                        pump()
                    }
                }
            }

            override fun onConnectionStateChange(a: BluetoothGatt, s: Int, n: Int) {
                h.post {
                    if (a !== g) return@post
                    if (n == 2) {
                        status = "Đang ghép nối"
                        a.discoverServices()
                    } else if (n == 0) {
                        writes.clear()
                        writing = false
                        status = "Mất kết nối"
                        a.close()
                        h.postDelayed({ if (a === g) connect() }, 5000)
                    }
                }
            }

            override fun onServicesDiscovered(a: BluetoothGatt, s: Int) {
                h.post { if (a === g && s == 0) subscribe(1) }
            }

            override fun onDescriptorWrite(a: BluetoothGatt, d: BluetoothGattDescriptor, s: Int) {
                h.post {
                    if (g !== a) return@post
                    if (s != 0) {
                        a.disconnect()
                        return@post
                    }
                    when (d.characteristic.uuid) {
                        uuid(1) -> subscribe(3)
                        uuid(3) -> subscribe(5)
                        else -> status = "Đã đăng ký BLE"
                    }
                }
            }

            override fun onCharacteristicChanged(a: BluetoothGatt, c: BluetoothGattCharacteristic) {
                val b = c.value.clone()
                h.post {
                    if (a === g) runCatching { receive(c, b) }.onFailure { status = "Lỗi lưu BLE" }
                }
            }
        }

    override fun onDestroy() {
        running = false
        instance = null
        h.removeCallbacksAndMessages(null)
        g?.close()
        g = null
        jobs.shutdownNow()
        status = "Đã tắt"
        super.onDestroy()
    }
}

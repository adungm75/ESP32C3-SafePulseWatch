package vn.ktvxl.safepulse

import android.bluetooth.*
import android.bluetooth.le.*
import android.content.Intent
import android.os.*
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

class MainActivity : FlutterActivity() {
    private val db by lazy { Database(this) }
    private val devices = mutableSetOf<String>()
    private val scanner by lazy {
        getSystemService(BluetoothManager::class.java).adapter.bluetoothLeScanner
    }
    private val scan =
        object : ScanCallback() {
            override fun onScanResult(type: Int, r: ScanResult) {
                if (r.scanRecord?.deviceName == "SafePulse") devices.add(r.device.address)
            }
        }

    override fun configureFlutterEngine(engine: FlutterEngine) {
        super.configureFlutterEngine(engine)
        MethodChannel(engine.dartExecutor.binaryMessenger, "pulse").setMethodCallHandler { c, r ->
            try {
                when (c.method) {
                    "permissions" -> {
                        val p = mutableListOf("BLUETOOTH_SCAN", "BLUETOOTH_CONNECT")
                        if (Build.VERSION.SDK_INT >= 33) p.add("POST_NOTIFICATIONS")
                        requestPermissions(p.map { "android.permission." + it }.toTypedArray(), 1)
                    }
                    "gps" ->
                        requestPermissions(
                            arrayOf(
                                "android.permission.ACCESS_COARSE_LOCATION",
                                "android.permission.ACCESS_FINE_LOCATION",
                            ),
                            2,
                        )
                    "scan" -> {
                        devices.clear()
                        scanner.startScan(scan)
                        Handler(Looper.getMainLooper())
                            .postDelayed({ runCatching { scanner.stopScan(scan) } }, 10000)
                    }
                    "start" ->
                        startForegroundService(
                            Intent(this, Gateway::class.java)
                                .putExtra("address", c.arguments as String)
                        )
                    "stop" -> stopService(Intent(this, Gateway::class.java))
                    "config",
                    "bot",
                    "wifi",
                    "sync",
                    "measure",
                    "defaults" ->
                        checkNotNull(Gateway.instance)
                            .command(c.method, c.arguments as? String? ?: "")
                    "save" -> Vault(this).save(c.arguments as String)
                    "clear" -> {
                        db.writableDatabase.execSQL("DELETE FROM samples")
                        db.writableDatabase.execSQL("DELETE FROM sos WHERE state IN(1,3)")
                    }
                    "read" -> {
                        r.success(
                            mapOf(
                                "status" to Gateway.status,
                                "devices" to devices.toList(),
                                "events" to
                                    db.query("SELECT * FROM sos ORDER BY rowid DESC LIMIT 100"),
                                "samples" to
                                    db.query("SELECT * FROM samples ORDER BY t DESC LIMIT 120"),
                            )
                        )
                        return@setMethodCallHandler
                    }
                    else -> {
                        r.notImplemented()
                        return@setMethodCallHandler
                    }
                }
                r.success(null)
            } catch (e: Exception) {
                r.error("pulse", e.javaClass.simpleName, null)
            }
        }
    }
}

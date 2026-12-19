package vn.ktvxl.safepulse

import android.content.*
import android.database.sqlite.*
import android.security.keystore.*
import android.util.Base64
import java.net.URL
import java.security.KeyStore
import javax.crypto.*
import javax.crypto.spec.GCMParameterSpec
import javax.net.ssl.HttpsURLConnection
import org.json.JSONObject

class Database(ctx: Context) : SQLiteOpenHelper(ctx, "pulse.db", null, 2) {
    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL(
            "CREATE TABLE sos(id TEXT PRIMARY KEY, kind INTEGER, utc INTEGER, body TEXT, state INTEGER DEFAULT 0)"
        )
        onUpgrade(db, 1, 2)
    }

    override fun onUpgrade(db: SQLiteDatabase, old: Int, new: Int) {
        if (old < 2)
            db.execSQL(
                "CREATE TABLE samples(t INTEGER PRIMARY KEY, wear INTEGER, battery INTEGER, hr INTEGER, oxygen INTEGER, steps INTEGER)"
            )
    }

    fun event(b: ByteArray): Boolean {
        val db = writableDatabase
        db.beginTransaction()
        try {
            val id = hex(b)
            val utc = uint(b, 10)
            val row =
                ContentValues().apply {
                    put("id", id)
                    put("kind", b[1].toInt())
                    put("utc", utc)
                    put(
                        "body",
                        "SafePulse SOS " +
                            when (b[1].toInt()) {
                                1 -> "FALL"
                                2 -> "MANUAL"
                                else -> "TEST"
                            } +
                            " #" +
                            id +
                            " UTC(s)=" +
                            utc +
                            listOf(" pin=", " HR=", " SpO2=")
                                .mapIndexed { i, label ->
                                    val x = b[14 + i].toInt() and 255
                                    if (x == 255) "" else label + x
                                }
                                .joinToString(""),
                    )
                }
            val fresh =
                db.insertWithOnConflict("sos", null, row, SQLiteDatabase.CONFLICT_IGNORE) != -1L
            check(
                db.rawQuery("SELECT id FROM sos WHERE id=?", arrayOf(id)).use { it.moveToFirst() }
            )
            db.setTransactionSuccessful()
            return fresh
        } finally {
            db.endTransaction()
        }
    }

    fun query(sql: String) =
        readableDatabase.rawQuery(sql, null).use { c ->
            buildList {
                while (c.moveToNext()) add(
                    c.columnNames.mapIndexed { i, k -> k to c.getString(i) }.toMap()
                )
            }
        }

    companion object {
        fun hex(b: ByteArray) = b.slice(2..9).reversed().joinToString("") { "%02x".format(it) }

        fun uint(b: ByteArray, i: Int) = (0..3).sumOf { (b[i + it].toLong() and 255) shl (8 * it) }
    }
}

class Vault(ctx: Context) {
    private val prefs = ctx.getSharedPreferences("vault", 0)

    private fun key(): SecretKey {
        val k = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        return k.getKey("pulse", null) as? SecretKey
            ?: KeyGenerator.getInstance("AES", "AndroidKeyStore").run {
                init(
                    KeyGenParameterSpec.Builder(
                            "pulse",
                            KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT,
                        )
                        .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                        .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                        .build()
                )
                generateKey()
            }
    }

    fun save(s: String) {
        require(s.matches(Regex("[0-9]+:[A-Za-z0-9_-]+\\n-?[0-9]+")))
        val c = Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.ENCRYPT_MODE, key())
        check(
            prefs
                .edit()
                .putString("data", Base64.encodeToString(c.iv + c.doFinal(s.toByteArray()), 2))
                .commit()
        )
    }

    fun send(body: String): Boolean {
        val raw = Base64.decode(prefs.getString("data", null) ?: return false, 2)
        val c = Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, raw, 0, 12))
        val (token, chat) = String(c.doFinal(raw, 12, raw.size - 12)).lines()
        val h =
            URL("https://api.telegram.org/bot" + token + "/sendMessage").openConnection()
                as HttpsURLConnection
        try {
            h.connectTimeout = 5000
            h.readTimeout = 5000
            h.instanceFollowRedirects = false
            h.doOutput = true
            h.requestMethod = "POST"
            h.setRequestProperty("Content-Type", "application/json")
            h.outputStream.use {
                it.write(
                    JSONObject().put("chat_id", chat).put("text", body).toString().toByteArray()
                )
            }
            return h.responseCode == 200 &&
                h.inputStream.bufferedReader().use { JSONObject(it.readText()).optBoolean("ok") }
        } finally {
            h.disconnect()
        }
    }
}

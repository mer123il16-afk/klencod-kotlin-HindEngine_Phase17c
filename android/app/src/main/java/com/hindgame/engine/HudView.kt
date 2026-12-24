package com.hindgame.engine

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.view.View
import org.json.JSONArray

/** يرسم واجهة اللعبة (نصوص وأشرطة) القادمة من play.hud؛ الإحداثيات كسور من الشاشة (0..1). لا يستقبل اللمس. */
class HudView(ctx: Context) : View(ctx) {
    private val d = resources.displayMetrics.density
    private val p = Paint(Paint.ANTI_ALIAS_FLAG).apply { setShadowLayer(3f * d, 0f, 0f, Color.BLACK) }
    private var items: JSONArray = JSONArray()
    init { isClickable = false; isFocusable = false; setLayerType(LAYER_TYPE_SOFTWARE, null) }

    fun update(arr: JSONArray?) { items = arr ?: JSONArray(); invalidate() }

    private fun col(o: org.json.JSONObject, a: Int = 255) =
        Color.argb(a, (o.optDouble("r", 1.0) * 255).toInt().coerceIn(0, 255), (o.optDouble("g", 1.0) * 255).toInt().coerceIn(0, 255), (o.optDouble("b", 1.0) * 255).toInt().coerceIn(0, 255))

    override fun onDraw(c: Canvas) {
        val w = width.toFloat(); val h = height.toFloat()
        for (i in 0 until items.length()) {
            val o = items.optJSONObject(i) ?: continue
            if (o.optBoolean("bar")) {
                val x = o.optDouble("x").toFloat() * w; val y = o.optDouble("y").toFloat() * h
                val bw = o.optDouble("w").toFloat() * w; val bh = o.optDouble("h").toFloat() * h
                val f = o.optDouble("frac", 1.0).toFloat().coerceIn(0f, 1f)
                p.clearShadowLayer(); p.color = col(o, if (o.optString("id").endsWith("bg")) 170 else 255)
                c.drawRect(x, y, x + bw * f, y + bh, p); p.setShadowLayer(3f * d, 0f, 0f, Color.BLACK)
            } else {
                val t = o.optString("text"); if (t.isEmpty()) continue
                p.color = col(o); p.textSize = o.optDouble("size", 16.0).toFloat() * d
                c.drawText(t, o.optDouble("x").toFloat() * w - (if (t.length == 1) p.measureText(t) / 2f else 0f), o.optDouble("y").toFloat() * h + p.textSize, p)
            }
        }
    }
}

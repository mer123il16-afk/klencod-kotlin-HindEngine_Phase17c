package com.hindgame.engine

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.view.MotionEvent
import android.view.View

/**
 * أدوات اللعب على الشاشة: عصا حركة (يسار)، سحب أي مكان في النصف الأيمن للنظر،
 * وأزرار: نار 🔥، قفز، تعبئة. تُرسل المدخلات للمحرك عبر الاستدعاءين:
 *  onInput(h, v, jump, fire, reload)  — حالة الأزرار والعصا
 *  onLook(dx, dy)                      — فروق السحب بالبكسل (تتراكم في المحرك حتى الإطار التالي)
 */
class PlayPad(
    ctx: Context,
    private val onInput: (h: Float, v: Float, jump: Boolean, fire: Boolean, reload: Boolean) -> Unit,
    private val onLook: (dx: Float, dy: Float) -> Unit
) : View(ctx) {
    private val d = resources.displayMetrics.density
    private val base = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(70, 255, 255, 255) }
    private val knob = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(170, 255, 152, 0) }
    private val btn = Paint(Paint.ANTI_ALIAS_FLAG)
    private val txt = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.WHITE; textAlign = Paint.Align.CENTER; textSize = 13f * d }

    private var stickId = -1; private var jumpId = -1; private var fireId = -1; private var reloadId = -1; private var lookId = -1
    private var cx = 0f; private var cy = 0f; private var kx = 0f; private var ky = 0f
    private var lx = 0f; private var ly = 0f
    private val radius get() = 48f * d

    private fun fireX() = width - 70f * d;  private fun fireY() = height - 78f * d
    private fun jumpX() = width - 150f * d; private fun jumpY() = height - 44f * d
    private fun reloadX() = width - 40f * d; private fun reloadY() = height - 168f * d
    private fun stickX() = 82f * d;          private fun stickY() = height - 82f * d

    private fun hit(x: Float, y: Float, bx: Float, by: Float, r: Float) = (x - bx) * (x - bx) + (y - by) * (y - by) < r * r

    override fun onDraw(c: Canvas) {
        val sx = if (stickId >= 0) cx else stickX(); val sy = if (stickId >= 0) cy else stickY()
        c.drawCircle(sx, sy, radius, base); c.drawCircle(sx + kx, sy + ky, radius * 0.45f, knob)
        btn.color = if (fireId >= 0) Color.argb(220, 229, 57, 53) else Color.argb(130, 229, 57, 53)
        c.drawCircle(fireX(), fireY(), 42f * d, btn); c.drawText("نار", fireX(), fireY() + 5f * d, txt)
        btn.color = if (jumpId >= 0) Color.argb(200, 76, 175, 80) else Color.argb(110, 76, 175, 80)
        c.drawCircle(jumpX(), jumpY(), 30f * d, btn); c.drawText("قفز", jumpX(), jumpY() + 5f * d, txt)
        btn.color = if (reloadId >= 0) Color.argb(200, 255, 152, 0) else Color.argb(110, 255, 152, 0)
        c.drawCircle(reloadX(), reloadY(), 28f * d, btn); c.drawText("تعبئة", reloadX(), reloadY() + 5f * d, txt)
    }

    private fun send() = onInput((kx / radius).coerceIn(-1f, 1f), (-ky / radius).coerceIn(-1f, 1f), jumpId >= 0, fireId >= 0, reloadId >= 0)

    override fun onTouchEvent(e: MotionEvent): Boolean {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val i = e.actionIndex; val id = e.getPointerId(i); val x = e.getX(i); val y = e.getY(i)
                when {
                    hit(x, y, fireX(), fireY(), 50f * d) && fireId < 0 -> fireId = id
                    hit(x, y, jumpX(), jumpY(), 38f * d) && jumpId < 0 -> jumpId = id
                    hit(x, y, reloadX(), reloadY(), 36f * d) && reloadId < 0 -> reloadId = id
                    x < width * 0.45f && stickId < 0 -> { stickId = id; cx = x; cy = y; kx = 0f; ky = 0f }
                    x >= width * 0.45f && lookId < 0 -> { lookId = id; lx = x; ly = y }
                    else -> return false
                }
            }
            MotionEvent.ACTION_MOVE -> for (i in 0 until e.pointerCount) {
                val id = e.getPointerId(i)
                if (id == stickId) {
                    var dx = e.getX(i) - cx; var dy = e.getY(i) - cy
                    val len = Math.sqrt((dx * dx + dy * dy).toDouble()).toFloat()
                    if (len > radius) { dx = dx / len * radius; dy = dy / len * radius }
                    kx = dx; ky = dy
                } else if (id == lookId) {
                    onLook(e.getX(i) - lx, e.getY(i) - ly); lx = e.getX(i); ly = e.getY(i)
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP, MotionEvent.ACTION_CANCEL -> {
                val id = e.getPointerId(e.actionIndex); val cancel = e.actionMasked == MotionEvent.ACTION_CANCEL
                if (cancel || id == stickId) { stickId = -1; kx = 0f; ky = 0f }
                if (cancel || id == jumpId) jumpId = -1
                if (cancel || id == fireId) fireId = -1
                if (cancel || id == reloadId) reloadId = -1
                if (cancel || id == lookId) lookId = -1
            }
        }
        send(); invalidate()
        return true
    }
}

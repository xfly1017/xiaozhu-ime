package co.heyin.xiaozhu.ime

import android.content.Context
import android.view.MotionEvent
import android.view.View
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.TextView
import kotlin.math.abs

internal class WholeWordScroll(context: Context) : HorizontalScrollView(context) {
    private var touching = false
    private val row get() = getChildAt(0) as? LinearLayout
    private val settle = Runnable {
        val strip = row ?: return@Runnable
        val end = (strip.width - width).coerceAtLeast(0)
        if (touching || scrollX <= 0 || scrollX >= end) return@Runnable
        var best = end
        for (i in 0 until strip.childCount) {
            val item = strip.getChildAt(i)
            if (item !is TextView) return@Runnable
            if (item.width > width && scrollX in item.left..(item.right-width)) return@Runnable
            val start = if (i == 0) 0 else item.left.coerceAtMost(end)
            if (abs(start-scrollX) < abs(best-scrollX)) best = start
        }
        scrollTo(best,0)
    }

    fun fullyVisible(item: View): Boolean =
        item.parent === row && item.width > 0 && item.left >= scrollX && item.right <= scrollX + width

    private fun refresh() {
        val strip = row ?: return
        if (width <= 0) return
        for (i in 0 until strip.childCount) {
            val item = strip.getChildAt(i)
            if (item !is TextView) continue
            // INVISIBLE preserves the row length and original candidate indices.
            item.visibility = if (fullyVisible(item) || item.width > width) VISIBLE else INVISIBLE
        }
        removeCallbacks(settle)
        if (!touching && scrollX > 0) postDelayed(settle,100)
    }

    override fun onLayout(changed:Boolean,l:Int,t:Int,r:Int,b:Int) {
        super.onLayout(changed,l,t,r,b)
        refresh()
    }

    override fun onScrollChanged(l:Int,t:Int,oldl:Int,oldt:Int) {
        super.onScrollChanged(l,t,oldl,oldt)
        refresh()
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        if (event.actionMasked == MotionEvent.ACTION_DOWN) {
            touching = true
            removeCallbacks(settle)
        }
        val result = super.dispatchTouchEvent(event)
        if (event.actionMasked == MotionEvent.ACTION_UP || event.actionMasked == MotionEvent.ACTION_CANCEL) {
            touching = false
            refresh()
        }
        return result
    }

    override fun onDetachedFromWindow() {
        removeCallbacks(settle)
        super.onDetachedFromWindow()
    }
}

package me.magnum.melonds.ui.emulator.model

import me.magnum.melonds.domain.model.Rect

/** Largest visible viewport per logical DS screen, in layout pixels. */
internal data class ShaderLayoutSizes(
    val topWidth: Int = 0,
    val topHeight: Int = 0,
    val bottomWidth: Int = 0,
    val bottomHeight: Int = 0,
) {
    val maxWidth: Int get() = maxOf(topWidth, bottomWidth)

    fun mergedWith(other: ShaderLayoutSizes) = ShaderLayoutSizes(
        maxOf(topWidth, other.topWidth), maxOf(topHeight, other.topHeight),
        maxOf(bottomWidth, other.bottomWidth), maxOf(bottomHeight, other.bottomHeight),
    )

    companion object {
        fun fromRects(
            top: Rect?, topAlpha: Float,
            bottom: Rect?, bottomAlpha: Float,
            hybridTop: Rect?, hybridBottom: Rect?, hybridAlpha: Float,
        ): ShaderLayoutSizes {
            fun size(rect: Rect?, alpha: Float): Pair<Int, Int> =
                if (rect != null && rect.width > 0 && rect.height > 0 && alpha > 0f)
                    rect.width to rect.height
                else 0 to 0
            val (tw, th) = size(top, topAlpha)
            val (bw, bh) = size(bottom, bottomAlpha)
            val (htw, hth) = size(hybridTop, hybridAlpha)
            val (hbw, hbh) = size(hybridBottom, hybridAlpha)
            return ShaderLayoutSizes(maxOf(tw, htw), maxOf(th, hth), maxOf(bw, hbw), maxOf(bh, hbh))
        }
    }
}

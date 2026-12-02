package me.magnum.melonds.domain.model.render

import me.magnum.melonds.domain.model.SCREEN_HEIGHT

/** Texture coordinates for either the original two-screen atlas or a standalone filtered screen. */
internal object ScreenTextureCoordinates {
    fun forScreen(top: Boolean, separate: Boolean): FloatArray {
        val gap = 1f / (SCREEN_HEIGHT * 2 + 2).toFloat()
        val minV = if (separate || top) 0f else 0.5f + gap
        val maxV = if (separate || !top) 1f else 0.5f - gap
        return floatArrayOf(
            0f, maxV, 0f, minV, 1f, minV,
            0f, maxV, 1f, minV, 1f, maxV,
        )
    }
}

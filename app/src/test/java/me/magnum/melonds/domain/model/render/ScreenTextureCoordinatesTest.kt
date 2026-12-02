package me.magnum.melonds.domain.model.render

import org.junit.Assert.*
import org.junit.Test

class ScreenTextureCoordinatesTest {
    @Test fun standaloneTexturesCoverFullScreen() {
        val expected = floatArrayOf(0f, 1f, 0f, 0f, 1f, 0f, 0f, 1f, 1f, 0f, 1f, 1f)
        assertArrayEquals(expected, ScreenTextureCoordinates.forScreen(true, true), 0f)
        assertArrayEquals(expected, ScreenTextureCoordinates.forScreen(false, true), 0f)
    }

    @Test fun unfilteredAtlasRetainsGap() {
        val top = ScreenTextureCoordinates.forScreen(true, false)
        val bottom = ScreenTextureCoordinates.forScreen(false, false)
        assertTrue(top[1] < 0.5f)
        assertTrue(bottom[3] > 0.5f)
        assertEquals(0f, top[3], 0f)
        assertEquals(1f, bottom[1], 0f)
    }

    @Test fun fallbackUsesOriginalAtlasForBothScreens() {
        val frame = PresentFrameWrapper(true, 7, 11, 0)
        assertFalse(frame.hasFilteredTextures)
        assertEquals(7, frame.textureForScreen(true))
        assertEquals(7, frame.textureForScreen(false))
        frame.bottomTextureId = 12
        assertTrue(frame.hasFilteredTextures)
        assertEquals(11, frame.textureForScreen(true))
        assertEquals(12, frame.textureForScreen(false))
    }
}

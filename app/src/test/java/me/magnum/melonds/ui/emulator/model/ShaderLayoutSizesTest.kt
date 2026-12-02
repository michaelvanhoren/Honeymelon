package me.magnum.melonds.ui.emulator.model

import me.magnum.melonds.domain.model.Rect
import org.junit.Assert.assertEquals
import org.junit.Test

class ShaderLayoutSizesTest {
    @Test fun unequalPhysicalDisplaysKeepIndependentSizes() {
        val primary = ShaderLayoutSizes.fromRects(Rect(240, 0, 1440, 1080), 1f, null, 1f, null, null, 1f)
        val secondary = ShaderLayoutSizes.fromRects(null, 1f, Rect(0, 0, 1280, 960), 1f, null, null, 1f)
        assertEquals(ShaderLayoutSizes(1440, 1080, 1280, 960), primary.mergedWith(secondary))
    }

    @Test fun duplicateHybridAndTransparentTargets() {
        val sizes = ShaderLayoutSizes.fromRects(
            Rect(0, 0, 1440, 1080), 0f,
            Rect(0, 0, 1280, 960), 1f,
            Rect(0, 0, 640, 480), Rect(0, 480, 640, 480), 1f,
        )
        assertEquals(ShaderLayoutSizes(640, 480, 1280, 960), sizes)
    }
}

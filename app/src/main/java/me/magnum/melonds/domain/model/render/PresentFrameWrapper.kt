package me.magnum.melonds.domain.model.render

data class PresentFrameWrapper(
    var isValidFrame: Boolean = false,
    var textureId: Int = 0,
    var topTextureId: Int = 0,
    var bottomTextureId: Int = 0,
) {
    val hasFilteredTextures: Boolean get() = topTextureId != 0 && bottomTextureId != 0

    fun textureForScreen(top: Boolean): Int =
        if (!hasFilteredTextures) textureId else if (top) topTextureId else bottomTextureId
}

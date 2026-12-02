#include "renderer/OpenGlRetroArchFilter.h"

#include <algorithm>
#include <string>

#include "Platform.h"
#include "renderer/RetroArchOutputScale.h"

namespace MelonDSAndroid
{

namespace
{

constexpr melonDS::u32 kNativeScreenWidth = 256;
constexpr melonDS::u32 kNativeScreenHeight = 192;
class GlStateGuard
{
public:
    ~GlStateGuard()
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glUseProgram(0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
        glDisable(GL_SCISSOR_TEST);
    }
};

}

OpenGlRetroArchFilter& OpenGlRetroArchFilter::get()
{
    static OpenGlRetroArchFilter instance;
    return instance;
}

void OpenGlRetroArchFilter::setConfig(const Config& newConfig)
{
    std::lock_guard<std::mutex> lock(mutex);

    const bool sameChain = config.presetPath == newConfig.presetPath
        && config.parameterOverrides == newConfig.parameterOverrides;

    if (sameChain
        && config.enabled == newConfig.enabled
        && config.nativeSourceResolution == newConfig.nativeSourceResolution
        && config.topLayoutWidth == newConfig.topLayoutWidth
        && config.topLayoutHeight == newConfig.topLayoutHeight
        && config.bottomLayoutWidth == newConfig.bottomLayoutWidth
        && config.bottomLayoutHeight == newConfig.bottomLayoutHeight
        && config.passCount == newConfig.passCount)
    {
        config.clearHistory = newConfig.clearHistory;
        if (newConfig.clearHistory)
            pendingClearHistory = true;
        return;
    }

    config = newConfig;
    if (!sameChain)
        configDirty = true;
    failedConfigKey.clear();
    if (newConfig.clearHistory)
        pendingClearHistory = true;
}

OpenGlRetroArchFilter::Sizing OpenGlRetroArchFilter::calculateSizing(melonDS::u32 atlasWidth, melonDS::u32 atlasHeight) const
{
    Sizing sizing{};
    sizing.nativeDisplayMode = config.nativeSourceResolution;
    sizing.inputScale = std::max(1u, atlasWidth / kNativeScreenWidth);
    sizing.inputScreenWidth = kNativeScreenWidth * sizing.inputScale;
    sizing.inputScreenHeight = kNativeScreenHeight * sizing.inputScale;
    sizing.inputBottomOffsetY = atlasHeight > sizing.inputScreenHeight
        ? atlasHeight - sizing.inputScreenHeight
        : 0u;

    // Each logical screen can appear on one or more physical displays.
    // A hidden screen falls back to the other screen's layout size.
    const bool haveTop = config.topLayoutWidth > 0 && config.topLayoutHeight > 0;
    const bool haveBottom = config.bottomLayoutWidth > 0 && config.bottomLayoutHeight > 0;
    const RetroArchOutputSize top = computeRetroArchOutputSize(
        haveTop ? config.topLayoutWidth : config.bottomLayoutWidth,
        haveTop ? config.topLayoutHeight : config.bottomLayoutHeight,
        sizing.inputScreenWidth, sizing.inputScreenHeight, config.passCount);
    const RetroArchOutputSize bottom = computeRetroArchOutputSize(
        haveBottom ? config.bottomLayoutWidth : config.topLayoutWidth,
        haveBottom ? config.bottomLayoutHeight : config.topLayoutHeight,
        sizing.inputScreenWidth, sizing.inputScreenHeight, config.passCount);

    sizing.sourceScreenWidth = sizing.nativeDisplayMode ? kNativeScreenWidth : sizing.inputScreenWidth;
    sizing.sourceScreenHeight = sizing.nativeDisplayMode ? kNativeScreenHeight : sizing.inputScreenHeight;
    sizing.topOutputWidth = top.screenWidth;
    sizing.topOutputHeight = top.screenHeight;
    sizing.bottomOutputWidth = bottom.screenWidth;
    sizing.bottomOutputHeight = bottom.screenHeight;
    sizing.clamped = top.clamped || bottom.clamped;

    return sizing;
}

void OpenGlRetroArchFilter::logSizingIfNeeded(const Sizing& sizing, melonDS::u32 atlasWidth, melonDS::u32 atlasHeight)
{
    std::string key = std::to_string(atlasWidth) + "x" + std::to_string(atlasHeight)
        + "|" + std::to_string(sizing.sourceScreenWidth) + "x" + std::to_string(sizing.sourceScreenHeight)
        + "|top=" + std::to_string(sizing.topOutputWidth) + "x" + std::to_string(sizing.topOutputHeight)
        + "|bottom=" + std::to_string(sizing.bottomOutputWidth) + "x" + std::to_string(sizing.bottomOutputHeight)
        + "|" + (sizing.nativeDisplayMode ? "native" : "ir");
    if (key == lastSizingLogKey)
        return;
    lastSizingLogKey = std::move(key);

    melonDS::Platform::Log(
        melonDS::Platform::LogLevel::Info,
        "OpenGlPresenter[RetroArch]: sizing mode=%s atlas=%ux%u source=%ux%u top=%ux%u bottom=%ux%u%s",
        sizing.nativeDisplayMode ? "native" : "internal",
        atlasWidth, atlasHeight,
        sizing.sourceScreenWidth, sizing.sourceScreenHeight,
        sizing.topOutputWidth, sizing.topOutputHeight,
        sizing.bottomOutputWidth, sizing.bottomOutputHeight,
        sizing.clamped ? " (clamped)" : "");
}

std::string OpenGlRetroArchFilter::makeConfigKey(melonDS::u32 atlasWidth, melonDS::u32 atlasHeight) const
{
    std::string key = config.presetPath;
    key += '|';
    key += std::to_string(atlasWidth);
    key += 'x';
    key += std::to_string(atlasHeight);
    key += config.nativeSourceResolution ? "|native" : "|ir";
    key += '|';
    key += std::to_string(config.topLayoutWidth);
    key += 'x';
    key += std::to_string(config.topLayoutHeight);
    key += '|';
    key += std::to_string(config.bottomLayoutWidth);
    key += 'x';
    key += std::to_string(config.bottomLayoutHeight);
    key += "|p";
    key += std::to_string(config.passCount);
    for (const auto& [name, value] : config.parameterOverrides)
    {
        key += '|';
        key += name;
        key += '=';
        key += std::to_string(value);
    }
    return key;
}

OpenGlRetroArchFilter::FilteredTextures OpenGlRetroArchFilter::runFilter(GLuint sourceTexture, melonDS::u32 atlasWidth, melonDS::u32 atlasHeight)
{
    std::lock_guard<std::mutex> lock(mutex);

    if (!config.enabled || config.presetPath.empty() || sourceTexture == 0 || atlasWidth == 0 || atlasHeight == 0)
        return {};

    if (atlasWidth < kNativeScreenWidth || atlasHeight < kNativeScreenHeight)
        return {};

    const Sizing sizing = calculateSizing(atlasWidth, atlasHeight);
    if (sizing.sourceScreenWidth == 0 || sizing.topOutputWidth == 0 || sizing.bottomOutputWidth == 0)
        return {};

    const std::string configKey = makeConfigKey(atlasWidth, atlasHeight);
    if (!failedConfigKey.empty() && failedConfigKey == configKey)
        return {};

    GlStateGuard stateGuard;

    if (!ensureChains(sizing, configKey, atlasWidth, atlasHeight))
        return {};

    const bool downsampling = sizing.sourceScreenWidth < sizing.inputScreenWidth;
    if (!drawScreenInput(
            sourceTexture, 0, 0, sizing.inputScreenWidth, sizing.inputScreenHeight,
            atlasWidth, atlasHeight, topInput, downsampling)
        || !drawScreenInput(
            sourceTexture,
            0, sizing.inputBottomOffsetY, sizing.inputScreenWidth, sizing.inputBottomOffsetY + sizing.inputScreenHeight,
            atlasWidth, atlasHeight, bottomInput, downsampling))
    {
        return {};
    }

    frameCount++;
    const bool clearHistory = pendingClearHistory || frameCount <= 1;
    pendingClearHistory = false;
    constexpr melonDS::u32 kFrametimeDeltaMs = 16;
    if (!topChain.renderFrame(topInput.texture, topOutput.texture, frameCount, clearHistory, kFrametimeDeltaMs)
        || !bottomChain.renderFrame(bottomInput.texture, bottomOutput.texture, frameCount, clearHistory, kFrametimeDeltaMs))
    {
        failedConfigKey = configKey;
        melonDS::Platform::Log(
            melonDS::Platform::LogLevel::Warn,
            "OpenGlPresenter[RetroArch]: frame failed for %s; presenting unfiltered",
            config.presetPath.c_str());
        return {};
    }

    // Present final-sized textures directly, without copying to a shared atlas.
    return {topOutput.texture, bottomOutput.texture};
}

bool OpenGlRetroArchFilter::prewarm(melonDS::u32 atlasWidth, melonDS::u32 atlasHeight)
{
    std::lock_guard<std::mutex> lock(mutex);

    if (!config.enabled || config.presetPath.empty() || atlasWidth == 0 || atlasHeight == 0)
        return true;

    if (atlasWidth < kNativeScreenWidth || atlasHeight < kNativeScreenHeight)
        return true;

    const Sizing sizing = calculateSizing(atlasWidth, atlasHeight);
    if (sizing.sourceScreenWidth == 0 || sizing.topOutputWidth == 0 || sizing.bottomOutputWidth == 0)
        return true;

    const std::string configKey = makeConfigKey(atlasWidth, atlasHeight);
    if (!failedConfigKey.empty() && failedConfigKey == configKey)
        return false;

    melonDS::Platform::Log(
        melonDS::Platform::LogLevel::Info,
        "OpenGlPresenter[RetroArch]: prewarming %s for atlas %ux%u",
        config.presetPath.c_str(),
        atlasWidth,
        atlasHeight);

    GlStateGuard stateGuard;
    const bool ready = ensureChains(sizing, configKey, atlasWidth, atlasHeight);
    glFinish();
    return ready;
}

bool OpenGlRetroArchFilter::ensureChains(
    const Sizing& sizing,
    const std::string& configKey,
    melonDS::u32 atlasWidth,
    melonDS::u32 atlasHeight)
{
    if (configDirty)
    {
        topChain.shutdown();
        bottomChain.shutdown();
        configDirty = false;
    }

    logSizingIfNeeded(sizing, atlasWidth, atlasHeight);

    if (!ensureResources(sizing))
    {
        if (lastResourceFailureKey != configKey)
        {
            lastResourceFailureKey = configKey;
            melonDS::Platform::Log(
                melonDS::Platform::LogLevel::Warn,
                "OpenGlPresenter[RetroArch]: failed to allocate resources for %ux%u; presenting unfiltered",
                atlasWidth,
                atlasHeight);
        }
        return false;
    }

    lastResourceFailureKey.clear();

    if (!topChain.configure(
            config.presetPath,
            sizing.sourceScreenWidth, sizing.sourceScreenHeight,
            sizing.topOutputWidth, sizing.topOutputHeight,
            config.parameterOverrides)
        || !bottomChain.configure(
            config.presetPath,
            sizing.sourceScreenWidth, sizing.sourceScreenHeight,
            sizing.bottomOutputWidth, sizing.bottomOutputHeight,
            config.parameterOverrides))
    {
        failedConfigKey = configKey;
        melonDS::Platform::Log(
            melonDS::Platform::LogLevel::Warn,
            "OpenGlPresenter[RetroArch]: preset failed to compile (%s); presenting unfiltered",
            config.presetPath.c_str());
        return false;
    }

    return true;
}

bool OpenGlRetroArchFilter::ensureResources(const Sizing& sizing)
{
    if (drawFbo == 0)
        glGenFramebuffers(1, &drawFbo);
    if (drawFbo == 0)
        return false;

    GLint maxTextureSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    if (maxTextureSize > 0
        && (static_cast<GLint>(sizing.topOutputWidth) > maxTextureSize
            || static_cast<GLint>(sizing.topOutputHeight) > maxTextureSize
            || static_cast<GLint>(sizing.bottomOutputWidth) > maxTextureSize
            || static_cast<GLint>(sizing.bottomOutputHeight) > maxTextureSize))
    {
        return false;
    }

    if (!ensureChannelSwapProgram())
    {
        return false;
    }

    return ensureImage(topInput, sizing.sourceScreenWidth, sizing.sourceScreenHeight, false)
        && ensureImage(topOutput, sizing.topOutputWidth, sizing.topOutputHeight, true)
        && ensureImage(bottomInput, sizing.sourceScreenWidth, sizing.sourceScreenHeight, false)
        && ensureImage(bottomOutput, sizing.bottomOutputWidth, sizing.bottomOutputHeight, true);
}

bool OpenGlRetroArchFilter::ensureImage(ImageResource& image, melonDS::u32 width, melonDS::u32 height, bool swapRedAndBlue)
{
    if (image.texture != 0 && image.width == width && image.height == height)
        return true;

    destroyImage(image);

    while (glGetError() != GL_NO_ERROR)
    {
    }

    glGenTextures(1, &image.texture);
    if (image.texture == 0)
        return false;

    glBindTexture(GL_TEXTURE_2D, image.texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (swapRedAndBlue)
    {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
    }
    glBindTexture(GL_TEXTURE_2D, 0);

    if (glGetError() != GL_NO_ERROR)
    {
        destroyImage(image);
        return false;
    }

    image.width = width;
    image.height = height;
    return true;
}

void OpenGlRetroArchFilter::destroyImage(ImageResource& image)
{
    if (image.texture != 0)
        glDeleteTextures(1, &image.texture);
    image.texture = 0;
    image.width = 0;
    image.height = 0;
}

bool OpenGlRetroArchFilter::ensureChannelSwapProgram()
{
    if (channelSwapProgram != 0)
    {
        return true;
    }

    static const char* kVertexSource =
        "#version 300 es\n"
        "uniform vec4 uUvRect;\n"
        "out vec2 vUv;\n"
        "void main()\n"
        "{\n"
        "    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
        "    vUv = uUvRect.xy + p * uUvRect.zw;\n"
        "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
        "}\n";
    static const char* kFragmentSource =
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform sampler2D uSource;\n"
        "in vec2 vUv;\n"
        "out vec4 fragColor;\n"
        "void main()\n"
        "{\n"
        "    fragColor = vec4(texture(uSource, vUv).bgr, 1.0);\n"
        "}\n";

    auto compile = [](GLenum type, const char* source) -> GLuint {
        GLuint shader = glCreateShader(type);
        if (shader == 0)
            return 0;
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint compiled = GL_FALSE;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled != GL_TRUE)
        {
            char log[512] = {};
            glGetShaderInfoLog(shader, sizeof(log) - 1, nullptr, log);
            melonDS::Platform::Log(
                melonDS::Platform::LogLevel::Error,
                "OpenGlPresenter[RetroArch]: channel swap shader failed: %s",
                log);
            glDeleteShader(shader);
            return 0;
        }
        return shader;
    };

    const GLuint vertex = compile(GL_VERTEX_SHADER, kVertexSource);
    const GLuint fragment = vertex != 0 ? compile(GL_FRAGMENT_SHADER, kFragmentSource) : 0;
    if (vertex == 0 || fragment == 0)
    {
        if (vertex != 0)
            glDeleteShader(vertex);
        if (fragment != 0)
            glDeleteShader(fragment);
        return false;
    }

    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        char log[512] = {};
        glGetProgramInfoLog(program, sizeof(log) - 1, nullptr, log);
        melonDS::Platform::Log(
            melonDS::Platform::LogLevel::Error,
            "OpenGlPresenter[RetroArch]: channel swap link failed: %s",
            log);
        glDeleteProgram(program);
        return false;
    }

    glGenVertexArrays(1, &channelSwapVao);
    if (channelSwapVao == 0)
    {
        glDeleteProgram(program);
        return false;
    }

    channelSwapProgram = program;
    channelSwapUvRect = glGetUniformLocation(program, "uUvRect");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "uSource"), 0);
    glUseProgram(0);
    return true;
}

bool OpenGlRetroArchFilter::drawScreenInput(
    GLuint sourceTexture,
    melonDS::u32 srcX0, melonDS::u32 srcY0, melonDS::u32 srcX1, melonDS::u32 srcY1,
    melonDS::u32 sourceWidth, melonDS::u32 sourceHeight,
    const ImageResource& destination,
    bool linear)
{
    if (channelSwapProgram == 0 || destination.texture == 0 || sourceWidth == 0 || sourceHeight == 0)
    {
        return false;
    }

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination.texture, 0);
    const GLenum drawBuffers[] = { GL_COLOR_ATTACHMENT0 };
    glDrawBuffers(1, drawBuffers);

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glViewport(0, 0, static_cast<GLsizei>(destination.width), static_cast<GLsizei>(destination.height));

    glUseProgram(channelSwapProgram);
    glUniform4f(
        channelSwapUvRect,
        static_cast<float>(srcX0) / static_cast<float>(sourceWidth),
        static_cast<float>(srcY0) / static_cast<float>(sourceHeight),
        static_cast<float>(srcX1 - srcX0) / static_cast<float>(sourceWidth),
        static_cast<float>(srcY1 - srcY0) / static_cast<float>(sourceHeight));

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sourceTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);

    glBindVertexArray(channelSwapVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);

    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glUseProgram(0);
    return true;
}

void OpenGlRetroArchFilter::release()
{
    std::lock_guard<std::mutex> lock(mutex);

    topChain.shutdown();
    bottomChain.shutdown();
    destroyImage(topInput);
    destroyImage(topOutput);
    destroyImage(bottomInput);
    destroyImage(bottomOutput);
    if (drawFbo != 0)
    {
        glDeleteFramebuffers(1, &drawFbo);
        drawFbo = 0;
    }
    if (channelSwapProgram != 0)
    {
        glDeleteProgram(channelSwapProgram);
        channelSwapProgram = 0;
        channelSwapUvRect = -1;
    }
    if (channelSwapVao != 0)
    {
        glDeleteVertexArrays(1, &channelSwapVao);
        channelSwapVao = 0;
    }

    frameCount = 0;
    configDirty = true;
    failedConfigKey.clear();
}

}

#ifndef OPENGLRETROARCHFILTER_H
#define OPENGLRETROARCHFILTER_H

#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include ECD_GL_HEADER

#include "renderer/OpenGlRetroArchFilterChain.h"
#include "types.h"

namespace EcdAndroid
{

class OpenGlRetroArchFilter
{
public:
    struct Config
    {
        bool enabled = false;
        std::string presetPath;
        std::vector<std::pair<std::string, float>> parameterOverrides;
        bool clearHistory = false;
        bool nativeSourceResolution = false;
        ecd::u32 maxLayoutWidth = 0;
        ecd::u32 maxLayoutHeight = 0;
        ecd::u32 passCount = 0;
    };

    struct Sizing
    {
        ecd::u32 inputScale = 1;
        ecd::u32 inputScreenWidth = 0;
        ecd::u32 inputScreenHeight = 0;
        ecd::u32 inputBottomOffsetY = 0;
        ecd::u32 sourceScreenWidth = 0;
        ecd::u32 sourceScreenHeight = 0;
        ecd::u32 requestedOutputWidth = 0;
        ecd::u32 requestedOutputHeight = 0;
        ecd::u32 outputScreenWidth = 0;
        ecd::u32 outputScreenHeight = 0;
        ecd::u32 outputAtlasWidth = 0;
        ecd::u32 outputAtlasHeight = 0;
        ecd::u32 outputBottomOffsetY = 0;
        bool nativeDisplayMode = false;
        bool clamped = false;
    };

    static OpenGlRetroArchFilter& get();

    void setConfig(const Config& config);

    GLuint runFilter(GLuint sourceTexture, ecd::u32 atlasWidth, ecd::u32 atlasHeight);

    bool prewarm(ecd::u32 atlasWidth, ecd::u32 atlasHeight);

    void release();

private:
    struct ImageResource
    {
        GLuint texture = 0;
        ecd::u32 width = 0;
        ecd::u32 height = 0;
    };

    OpenGlRetroArchFilter() = default;

    Sizing calculateSizing(ecd::u32 atlasWidth, ecd::u32 atlasHeight) const;
    bool ensureChains(const Sizing& sizing, const std::string& configKey, ecd::u32 atlasWidth, ecd::u32 atlasHeight);
    bool ensureResources(const Sizing& sizing);
    void logSizingIfNeeded(const Sizing& sizing, ecd::u32 atlasWidth, ecd::u32 atlasHeight);
    bool ensureImage(ImageResource& image, ecd::u32 width, ecd::u32 height, bool swapRedAndBlue);
    bool drawScreenInput(
        GLuint sourceTexture,
        ecd::u32 srcX0, ecd::u32 srcY0, ecd::u32 srcX1, ecd::u32 srcY1,
        ecd::u32 sourceWidth, ecd::u32 sourceHeight,
        const ImageResource& destination,
        bool linear);
    bool ensureChannelSwapProgram();
    void destroyImage(ImageResource& image);
    void blitRegion(
        GLuint sourceTexture,
        ecd::u32 srcX0, ecd::u32 srcY0, ecd::u32 srcX1, ecd::u32 srcY1,
        GLuint destinationTexture,
        ecd::u32 dstX0, ecd::u32 dstY0, ecd::u32 dstX1, ecd::u32 dstY1,
        bool linear);
    std::string makeConfigKey(ecd::u32 atlasWidth, ecd::u32 atlasHeight) const;

private:
    std::mutex mutex;
    Config config;
    bool configDirty = false;

    OpenGlRetroArchFilterChain topChain;
    OpenGlRetroArchFilterChain bottomChain;
    ImageResource topInput;
    ImageResource topOutput;
    ImageResource bottomInput;
    ImageResource bottomOutput;
    ImageResource atlasOutput;
    GLuint readFbo = 0;
    GLuint drawFbo = 0;
    GLuint channelSwapProgram = 0;
    GLint channelSwapUvRect = -1;
    GLuint channelSwapVao = 0;

    ecd::u64 frameCount = 0;
    bool pendingClearHistory = false;
    std::string failedConfigKey;
    std::string lastResourceFailureKey;
    std::string lastSizingLogKey;
};

}

#endif

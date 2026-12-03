#include "frame_input.h"
#include "ofxhBinary.h"
#include "ofxhImageEffect.h"
#include "ofxhPluginAPICache.h"
#include "ofxhPluginCache.h"
#include "ofxhImageEffectAPI.h"
#include "hostDemoHostDescriptor.h"
#include "hostDemoEffectInstance.h"
#include "hostDemoClipInstance.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>

MyHost::FrameInput MyHost::frameInput;

namespace {
int dimension(const wchar_t* arg)
{
    wchar_t* end = nullptr;
    const auto value = std::wcstol(arg, &end, 10);
    return end != arg && *end == L'\0' && value > 0 && value <= 8192 ? static_cast<int>(value) : 0;
}

bool readFrame(std::ifstream& input)
{
    auto& frame = MyHost::frameInput;
    for (int y = frame.height - 1; y >= 0; --y) {
        const auto row = frame.pixels.data() + size_t(y) * frame.width;
        if (!input.read(reinterpret_cast<char*>(row), frame.width * sizeof(OfxRGBAColourB)))
            return false;
    }
    return true;
}

bool writeFrame(std::FILE* output, const MyHost::MyImage& image)
{
    const auto& frame = MyHost::frameInput;
    for (int y = frame.height - 1; y >= 0; --y) {
        const auto* row = image.pixel(0, y);
        if (!row || std::fwrite(row, sizeof(OfxRGBAColourB), frame.width, output) != size_t(frame.width))
            return false;
    }
    return true;
}

bool accepted(OfxStatus status)
{
    return status == kOfxStatOK || status == kOfxStatReplyDefault;
}

bool renderFixture(std::ifstream& input, std::FILE* output)
{
    MyHost::Host host;
    OFX::Host::ImageEffect::PluginCache effects(host);
    struct CacheCleanup {
        ~CacheCleanup() { OFX::Host::PluginCache::clearPluginCache(); }
    } cleanup;
    auto& cache = *OFX::Host::PluginCache::getPluginCache();
    effects.registerInCache(cache);
    cache.scanPluginFiles();

    auto* plugin = effects.getPluginById("net.sf.openfx.invertPlugin");
    if (!plugin)
        return false;
    std::unique_ptr<OFX::Host::ImageEffect::Instance> instance(
        plugin->createInstance(kOfxImageEffectContextFilter, nullptr));
    if (!instance || !accepted(instance->createInstanceAction()) || !instance->getClipPreferences())
        return false;

    auto& frame = MyHost::frameInput;
    const OfxPointD scale{1, 1};
    const OfxRectI window{0, 0, frame.width, frame.height};
    const OfxRectD region{0, 0, double(frame.width), double(frame.height)};
    auto* clip = dynamic_cast<MyHost::MyClipInstance*>(instance->getClip("Output"));
    const auto last = frame.count - 1;
    if (!clip || !accepted(instance->beginRenderAction(0, last, 1, false, scale, true, false)))
        return false;

    bool rendered = true;
    for (int index = 0; index < frame.count; ++index) {
        frame.current = index;
        std::map<OFX::Host::ImageEffect::ClipInstance*, OfxRectD> rois;
        if (!readFrame(input) || !accepted(instance->getRegionOfInterestAction(index, scale, region, rois))
            || instance->renderAction(index, kOfxImageFieldBoth, window, scale, true, false, false) != kOfxStatOK) {
            rendered = false;
            break;
        }
        const auto* image = clip->getOutputImage();
        if (!image || !writeFrame(output, *image)) {
            rendered = false;
            break;
        }
    }
    const bool ended = accepted(instance->endRenderAction(0, last, 1, false, scale, true, false));
    return rendered && ended;
}
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 5 && argc != 6) {
        std::cerr << "Usage: CazyOfxHostCheck WIDTH HEIGHT input.rgba output.rgba [FPS]\n";
        return 2;
    }
    auto& frame = MyHost::frameInput;
    frame.width = dimension(argv[1]);
    frame.height = dimension(argv[2]);
    const auto pixels = size_t(frame.width) * frame.height;
    if (argc == 6) {
        wchar_t* end = nullptr;
        frame.rate = std::wcstod(argv[5], &end);
        if (end == argv[5] || *end != L'\0' || !std::isfinite(frame.rate) || frame.rate < 1 || frame.rate > 120)
            return 2;
    }
    static_assert(sizeof(OfxRGBAColourB) == 4);
    std::ifstream input(std::filesystem::path(argv[3]), std::ios::binary | std::ios::ate);
    const auto bytes = static_cast<std::streamoff>(input.tellg());
    const auto frameBytes = static_cast<std::streamoff>(pixels * sizeof(OfxRGBAColourB));
    if (pixels == 0 || pixels > 32U * 1024 * 1024 || bytes <= 0 || bytes % frameBytes != 0
        || bytes / frameBytes > std::numeric_limits<int>::max()) {
        std::cerr << "Invalid dimensions or RGBA input length\n";
        return 2;
    }
    frame.count = static_cast<int>(bytes / frameBytes);
    frame.pixels.resize(pixels);
    input.seekg(0);

    const std::filesystem::path destination(argv[4]);
    std::FILE* output = nullptr;
    if (_wfopen_s(&output, destination.c_str(), L"wbx") != 0) {
        std::cerr << "Could not create a new output file\n";
        return 1;
    }
    const bool rendered = renderFixture(input, output);
    if (std::fclose(output) != 0 || !rendered) {
        std::error_code ignored;
        std::filesystem::remove(destination, ignored);
        std::cerr << "OpenFX fixture render or output write failed\n";
        return 1;
    }
    return 0;
}

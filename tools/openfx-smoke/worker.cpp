#include "frame_input.h"
#include "ofxhBinary.h"
#include "ofxhImageEffect.h"
#include "ofxhPluginAPICache.h"
#include "ofxhPluginCache.h"
#include "ofxhImageEffectAPI.h"
#include "hostDemoHostDescriptor.h"
#include "hostDemoEffectInstance.h"
#include "hostDemoClipInstance.h"

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>

MyHost::FrameInput MyHost::frameInput;

namespace {
int dimension(const wchar_t* arg)
{
    wchar_t* end = nullptr;
    const auto value = std::wcstol(arg, &end, 10);
    return end != arg && *end == L'\0' && value > 0 && value <= 8192 ? static_cast<int>(value) : 0;
}

bool readFrame(const std::filesystem::path& path, size_t pixelCount)
{
    static_assert(sizeof(OfxRGBAColourB) == 4);
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto bytes = static_cast<std::streamsize>(pixelCount * sizeof(OfxRGBAColourB));
    if (!input || input.tellg() != bytes)
        return false;

    auto& frame = MyHost::frameInput;
    frame.pixels.resize(pixelCount);
    input.seekg(0);
    for (int y = frame.height - 1; y >= 0; --y) {
        const auto row = frame.pixels.data() + size_t(y) * frame.width;
        if (!input.read(reinterpret_cast<char*>(row), frame.width * sizeof(OfxRGBAColourB)))
            return false;
    }
    return true;
}

bool writeFrame(const std::filesystem::path& path, const MyHost::MyImage& image)
{
    const auto& frame = MyHost::frameInput;
    std::FILE* output = nullptr;
    if (_wfopen_s(&output, path.c_str(), L"wbx") != 0)
        return false;
    bool written = true;
    for (int y = frame.height - 1; y >= 0; --y) {
        const auto* row = image.pixel(0, y);
        if (!row || std::fwrite(row, sizeof(OfxRGBAColourB), frame.width, output) != size_t(frame.width)) {
            written = false;
            break;
        }
    }
    if (std::fclose(output) == 0 && written)
        return true;
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    return false;
}

bool accepted(OfxStatus status)
{
    return status == kOfxStatOK || status == kOfxStatReplyDefault;
}

bool renderFixture(const std::filesystem::path& output)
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

    const auto& frame = MyHost::frameInput;
    const OfxPointD scale{1, 1};
    const OfxRectI window{0, 0, frame.width, frame.height};
    const OfxRectD region{0, 0, double(frame.width), double(frame.height)};
    std::map<OFX::Host::ImageEffect::ClipInstance*, OfxRectD> rois;
    if (!accepted(instance->beginRenderAction(0, 0, 1, false, scale, true, false)))
        return false;

    const bool rendered = accepted(instance->getRegionOfInterestAction(0, scale, region, rois))
        && instance->renderAction(0, kOfxImageFieldBoth, window, scale, true, false, false) == kOfxStatOK;
    const bool ended = accepted(instance->endRenderAction(0, 0, 1, false, scale, true, false));
    auto* clip = dynamic_cast<MyHost::MyClipInstance*>(instance->getClip("Output"));
    const auto* image = clip ? clip->getOutputImage() : nullptr;
    return rendered && ended && image && writeFrame(output, *image);
}
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 5) {
        std::cerr << "Usage: CazyOfxHostCheck WIDTH HEIGHT input.rgba output.rgba\n";
        return 2;
    }
    auto& frame = MyHost::frameInput;
    frame.width = dimension(argv[1]);
    frame.height = dimension(argv[2]);
    const auto count = size_t(frame.width) * frame.height;
    if (count == 0 || count > 32U * 1024 * 1024 || !readFrame(argv[3], count)) {
        std::cerr << "Invalid dimensions or RGBA input length\n";
        return 2;
    }
    if (!renderFixture(argv[4])) {
        std::cerr << "OpenFX fixture render or output write failed\n";
        return 1;
    }
    return 0;
}

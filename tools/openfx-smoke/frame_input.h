#pragma once

#include <ofxPixels.h>
#include <vector>

namespace MyHost {
struct FrameInput {
    int width = 0;
    int height = 0;
    int count = 0;
    int current = 0;
    double rate = 25.0;
    std::vector<OfxRGBAColourB> pixels;
};

extern FrameInput frameInput;
}

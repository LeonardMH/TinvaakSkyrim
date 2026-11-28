#include <cstdio>

#include "sherpa-onnx/c-api/c-api.h"

int main()
{
    std::printf("TinvaakListener (sherpa-onnx %s)\n", SherpaOnnxGetVersionStr());
    return 0;
}

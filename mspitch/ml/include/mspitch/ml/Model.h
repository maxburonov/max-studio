#pragma once
// Small task models (F0, voicing, note segmentation / ornaments) in ONNX, run with ONNX Runtime + the CoreML
// execution provider. Stage 2: this is the interface the analysis code will call.
#include <string>
#include <vector>

namespace mspitch
{
    struct ModelInfo { std::string name, path, version; bool available = false; };

    class Model
    {
    public:
        virtual ~Model() = default;
        virtual ModelInfo info() const = 0;
        // input: features [frames x channels] (row-major); output: [frames x outputs]
        virtual bool run (const std::vector<float>& input, int frames, int channels, std::vector<float>& output, int& outputs) = 0;
    };
}

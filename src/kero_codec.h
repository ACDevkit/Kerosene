#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include "kero_tags.h"
namespace kair {
constexpr int rate = 48000;
using Frame = int64_t;
struct MediaSystem {
    bool com = false, mf = false;
    MediaSystem();
    ~MediaSystem();
};
Frame headerLength(const std::wstring& path);
TrackTags readTags(const std::wstring& path);
struct Decoder {
    virtual ~Decoder() = default;
    virtual int read(int16_t* dst, int frames) = 0;
    static std::unique_ptr<Decoder> open(const std::wstring& path, Frame offset);
};
} // namespace kair

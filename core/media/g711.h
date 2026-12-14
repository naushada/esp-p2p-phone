// ---------------------------------------------------------------------------
// File:        core/media/g711.h
// Created:     2026-12-14
// Description: ITU-T G.711 mu-law and A-law codecs: 16-bit linear PCM <-> 8-bit companded
//              samples, single-sample and span helpers. Pure functions.
// ---------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace phone::media {

std::uint8_t linearToUlaw(std::int16_t pcm);
std::int16_t ulawToLinear(std::uint8_t code);
std::uint8_t linearToAlaw(std::int16_t pcm);
std::int16_t alawToLinear(std::uint8_t code);

// min(in.size(), out.size()) elements are converted.
void encodeUlaw(std::span<const std::int16_t> in, std::span<std::uint8_t> out);
void decodeUlaw(std::span<const std::uint8_t> in, std::span<std::int16_t> out);
void encodeAlaw(std::span<const std::int16_t> in, std::span<std::uint8_t> out);
void decodeAlaw(std::span<const std::uint8_t> in, std::span<std::int16_t> out);

}  // namespace phone::media

#include "media/g711.h"

#include <algorithm>

namespace phone::media {
namespace {

constexpr int kUlawBias = 0x84;
constexpr int kUlawClip = 32635;

int segmentOf(int value, const int* ends, int count) {
  for (int i = 0; i < count; ++i) {
    if (value <= ends[i]) return i;
  }
  return count;
}

}  // namespace

std::uint8_t linearToUlaw(std::int16_t pcm) {
  static constexpr int kEnds[8] = {0xFF, 0x1FF, 0x3FF, 0x7FF, 0xFFF, 0x1FFF, 0x3FFF, 0x7FFF};
  int s = pcm;
  int sign = 0;
  if (s < 0) {
    s = -s;
    sign = 0x80;
  }
  s = std::min(s, kUlawClip) + kUlawBias;
  const int seg = segmentOf(s, kEnds, 8);
  const int mant = (s >> (seg + 3)) & 0x0F;
  return static_cast<std::uint8_t>(~(sign | (seg << 4) | mant));
}

std::int16_t ulawToLinear(std::uint8_t code) {
  const int u = ~code & 0xFF;
  int t = ((u & 0x0F) << 3) + kUlawBias;
  t <<= (u & 0x70) >> 4;
  return static_cast<std::int16_t>((u & 0x80) ? (kUlawBias - t) : (t - kUlawBias));
}

std::uint8_t linearToAlaw(std::int16_t pcm) {
  static constexpr int kEnds[8] = {0x1F, 0x3F, 0x7F, 0xFF, 0x1FF, 0x3FF, 0x7FF, 0xFFF};
  int v = static_cast<int>(pcm) >> 3;
  int mask;
  if (v >= 0) {
    mask = 0xD5;
  } else {
    mask = 0x55;
    v = -v - 1;
  }
  const int seg = segmentOf(v, kEnds, 8);
  if (seg >= 8) return static_cast<std::uint8_t>(0x7F ^ mask);
  int a = seg << 4;
  a |= (seg < 2) ? ((v >> 1) & 0x0F) : ((v >> seg) & 0x0F);
  return static_cast<std::uint8_t>(a ^ mask);
}

std::int16_t alawToLinear(std::uint8_t code) {
  const int a = code ^ 0x55;
  int t = (a & 0x0F) << 4;
  const int seg = (a & 0x70) >> 4;
  if (seg == 0) {
    t += 8;
  } else {
    t += 0x108;
    t <<= seg - 1;
  }
  return static_cast<std::int16_t>((a & 0x80) ? t : -t);
}

void encodeUlaw(std::span<const std::int16_t> in, std::span<std::uint8_t> out) {
  const std::size_t n = std::min(in.size(), out.size());
  for (std::size_t i = 0; i < n; ++i) out[i] = linearToUlaw(in[i]);
}
void decodeUlaw(std::span<const std::uint8_t> in, std::span<std::int16_t> out) {
  const std::size_t n = std::min(in.size(), out.size());
  for (std::size_t i = 0; i < n; ++i) out[i] = ulawToLinear(in[i]);
}
void encodeAlaw(std::span<const std::int16_t> in, std::span<std::uint8_t> out) {
  const std::size_t n = std::min(in.size(), out.size());
  for (std::size_t i = 0; i < n; ++i) out[i] = linearToAlaw(in[i]);
}
void decodeAlaw(std::span<const std::uint8_t> in, std::span<std::int16_t> out) {
  const std::size_t n = std::min(in.size(), out.size());
  for (std::size_t i = 0; i < n; ++i) out[i] = alawToLinear(in[i]);
}

}  // namespace phone::media

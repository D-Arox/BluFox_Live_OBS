// SPDX-License-Identifier: GPL-2.0-or-later
// The channel's profile picture in the dock: what the plugin accepts from the
// image host, and the letter it shows instead. Pure C++17, unit tested.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace blufox {

// Profile pictures larger than this are not loaded (Twitch's are far smaller).
constexpr size_t kMaxAvatarBytes = 512 * 1024;
// Nor are images wider or taller than this.
constexpr int kMaxAvatarSide = 1024;

enum class ImageType { None, Png, Jpeg };

// What the first bytes say the image is (PNG or JPEG signature), never the name.
ImageType sniffImageType(const unsigned char *data, size_t size);

// The response's Content-Type must be image/png or image/jpeg (parameters and
// case ignored) and agree with what the bytes are.
bool isAcceptedImage(std::string_view contentType, ImageType sniffed);

// The letter shown when there is no picture: the first character of the
// display name (ASCII letters upper-cased), or "?" when the name is empty.
std::string avatarInitial(std::string_view utf8Name);

} // namespace blufox

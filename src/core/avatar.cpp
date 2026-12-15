// SPDX-License-Identifier: GPL-2.0-or-later
#include "avatar.hpp"

#include <cctype>

namespace blufox {

ImageType sniffImageType(const unsigned char *data, size_t size)
{
	static const unsigned char png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
	if (data && size >= sizeof(png)) {
		bool match = true;
		for (size_t i = 0; i < sizeof(png); ++i)
			match = match && data[i] == png[i];
		if (match)
			return ImageType::Png;
	}
	if (data && size >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF)
		return ImageType::Jpeg;
	return ImageType::None;
}

bool isAcceptedImage(std::string_view contentType, ImageType sniffed)
{
	const size_t semicolon = contentType.find(';');
	std::string_view type = contentType.substr(0, semicolon);
	while (!type.empty() && (type.front() == ' ' || type.front() == '\t'))
		type.remove_prefix(1);
	while (!type.empty() &&
	       (type.back() == ' ' || type.back() == '\t' || type.back() == '\r' || type.back() == '\n'))
		type.remove_suffix(1);
	std::string lower(type);
	for (char &c : lower)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	if (lower == "image/png")
		return sniffed == ImageType::Png;
	if (lower == "image/jpeg" || lower == "image/jpg")
		return sniffed == ImageType::Jpeg;
	return false;
}

std::string avatarInitial(std::string_view utf8Name)
{
	size_t start = 0;
	while (start < utf8Name.size() && (utf8Name[start] == ' ' || utf8Name[start] == '\t'))
		++start;
	if (start >= utf8Name.size())
		return "?";
	const auto first = static_cast<unsigned char>(utf8Name[start]);
	size_t len = 1;
	if (first >= 0xF0)
		len = 4;
	else if (first >= 0xE0)
		len = 3;
	else if (first >= 0xC0)
		len = 2;
	else if (first >= 0x80)
		return "?"; // a continuation byte: not the start of a character
	if (start + len > utf8Name.size())
		return "?";
	for (size_t i = 1; i < len; ++i)
		if ((static_cast<unsigned char>(utf8Name[start + i]) & 0xC0) != 0x80)
			return "?";
	std::string out(utf8Name.substr(start, len));
	if (len == 1)
		out[0] = static_cast<char>(std::toupper(first));
	return out;
}

} // namespace blufox

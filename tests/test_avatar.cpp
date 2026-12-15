// SPDX-License-Identifier: GPL-2.0-or-later
#include "avatar.hpp"
#include "check.hpp"

using namespace blufox;

int main()
{
	// Only PNG and JPEG, and the bytes must agree with the Content-Type
	const unsigned char png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0};
	const unsigned char jpg[] = {0xFF, 0xD8, 0xFF, 0xE0, 0, 0};
	const unsigned char gif[] = {'G', 'I', 'F', '8', '9', 'a'};
	const unsigned char svg[] = {'<', 's', 'v', 'g', ' ', '/', '>'};
	CHECK(sniffImageType(png, sizeof(png)) == ImageType::Png);
	CHECK(sniffImageType(jpg, sizeof(jpg)) == ImageType::Jpeg);
	CHECK(sniffImageType(gif, sizeof(gif)) == ImageType::None);
	CHECK(sniffImageType(svg, sizeof(svg)) == ImageType::None);
	CHECK(sniffImageType(png, 4) == ImageType::None);
	CHECK(sniffImageType(nullptr, 0) == ImageType::None);
	CHECK(isAcceptedImage("image/png", ImageType::Png));
	CHECK(isAcceptedImage("Image/PNG; charset=binary", ImageType::Png));
	CHECK(isAcceptedImage(" image/jpeg\r\n", ImageType::Jpeg));
	CHECK(!isAcceptedImage("image/png", ImageType::Jpeg));
	CHECK(!isAcceptedImage("image/svg+xml", ImageType::None));
	CHECK(!isAcceptedImage("text/html", ImageType::Png));
	CHECK(!isAcceptedImage("", ImageType::Png));
	CHECK(kMaxAvatarBytes <= 1024u * 1024u);

	// The letter instead of a picture
	CHECK_EQ(avatarInitial("foxy"), std::string("F"));
	CHECK_EQ(avatarInitial("  Mira"), std::string("M"));
	CHECK_EQ(avatarInitial("\xC3\xA4rger"), std::string("\xC3\xA4")); // "ä" stays as it is
	CHECK_EQ(avatarInitial("\xF0\x9F\xA6\x8A fox"), std::string("\xF0\x9F\xA6\x8A"));
	CHECK_EQ(avatarInitial(""), std::string("?"));
	CHECK_EQ(avatarInitial("   "), std::string("?"));
	CHECK_EQ(avatarInitial("\x80x"), std::string("?"));
	CHECK_EQ(avatarInitial("\xC3"), std::string("?"));
	CHECK_EQ(avatarInitial("1up"), std::string("1"));

	TEST_MAIN_END();
}

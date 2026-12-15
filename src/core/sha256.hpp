// SPDX-License-Identifier: GPL-2.0-or-later
// SHA-256 (FIPS 180-4) for checking the downloaded Windows installer against
// the checksum published with the release. Pure C++17, unit tested.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace blufox {

class Sha256 {
public:
	Sha256();
	void update(const void *data, size_t size);
	void update(std::string_view data) { update(data.data(), data.size()); }
	// Finishes the hash; the object must not be updated afterwards.
	std::array<uint8_t, 32> digest();
	// The digest as 64 lowercase hex characters.
	std::string hexDigest();

private:
	void block(const uint8_t *p);
	std::array<uint32_t, 8> h_;
	std::array<uint8_t, 64> buffer_{};
	size_t bufferSize_ = 0;
	uint64_t totalBytes_ = 0;
	bool finished_ = false;
};

std::string sha256Hex(std::string_view data);

} // namespace blufox

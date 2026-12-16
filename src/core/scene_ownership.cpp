// SPDX-License-Identifier: GPL-2.0-or-later
#include "scene_ownership.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace blufox {

namespace {

bool near(float a, float b, float eps)
{
	return std::fabs(a - b) <= eps;
}

char lower(char c)
{
	return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
}

bool parseInt(std::string_view s, long long lo, long long hi, long long &out)
{
	if (s.empty() || s.size() > 20 || !(s[0] == '-' || (s[0] >= '0' && s[0] <= '9')))
		return false;
	const std::string copy(s);
	char *end = nullptr;
	const long long v = std::strtoll(copy.c_str(), &end, 10);
	if (end != copy.c_str() + copy.size() || v < lo || v > hi)
		return false;
	out = v;
	return true;
}

std::vector<std::string_view> split(std::string_view s, char sep)
{
	std::vector<std::string_view> out;
	size_t start = 0;
	while (true) {
		const size_t at = s.find(sep, start);
		if (at == std::string_view::npos) {
			out.push_back(s.substr(start));
			break;
		}
		out.push_back(s.substr(start, at - start));
		start = at + 1;
	}
	return out;
}

} // namespace

bool sameTransform(const ItemTransform &a, const ItemTransform &b)
{
	return near(a.posX, b.posX, 0.5f) && near(a.posY, b.posY, 0.5f) && near(a.rot, b.rot, 0.05f) &&
	       near(a.scaleX, b.scaleX, 0.001f) && near(a.scaleY, b.scaleY, 0.001f) && a.alignment == b.alignment &&
	       a.boundsType == b.boundsType && (a.boundsType == 0 || a.boundsAlignment == b.boundsAlignment) &&
	       (a.boundsType == 0 || (near(a.boundsX, b.boundsX, 0.5f) && near(a.boundsY, b.boundsY, 0.5f))) &&
	       a.cropLeft == b.cropLeft && a.cropTop == b.cropTop && a.cropRight == b.cropRight &&
	       a.cropBottom == b.cropBottom;
}

// Numbers are stored as integers (thousandths), so the record never depends
// on the C locale's decimal separator (Qt sets it from the system on Unix).
std::string encodeTransform(const ItemTransform &t)
{
	auto milli = [](float v) {
		return std::llround(double(v) * 1000.0);
	};
	char buf[256];
	std::snprintf(buf, sizeof(buf), "v1;%lld;%lld;%lld;%lld;%lld;%u;%d;%u;%lld;%lld;%d;%d;%d;%d", milli(t.posX),
		      milli(t.posY), milli(t.rot), milli(t.scaleX), milli(t.scaleY), unsigned(t.alignment),
		      t.boundsType, unsigned(t.boundsAlignment), milli(t.boundsX), milli(t.boundsY), t.cropLeft,
		      t.cropTop, t.cropRight, t.cropBottom);
	return buf;
}

std::optional<ItemTransform> decodeTransform(std::string_view text)
{
	const std::vector<std::string_view> f = split(text, ';');
	if (f.size() != 15 || f[0] != "v1")
		return std::nullopt;
	ItemTransform t;
	long long n = 0;
	constexpr long long kMax = 10000000000LL; // 10 million units, in thousandths
	float *floats[] = {&t.posX, &t.posY, &t.rot, &t.scaleX, &t.scaleY};
	for (size_t i = 0; i < 5; ++i) {
		if (!parseInt(f[1 + i], -kMax, kMax, n))
			return std::nullopt;
		*floats[i] = float(double(n) / 1000.0);
	}
	if (!parseInt(f[6], 0, 0xffff, n))
		return std::nullopt;
	t.alignment = uint32_t(n);
	if (!parseInt(f[7], 0, 16, n))
		return std::nullopt;
	t.boundsType = int(n);
	if (!parseInt(f[8], 0, 0xffff, n))
		return std::nullopt;
	t.boundsAlignment = uint32_t(n);
	if (!parseInt(f[9], -kMax, kMax, n))
		return std::nullopt;
	t.boundsX = float(double(n) / 1000.0);
	if (!parseInt(f[10], -kMax, kMax, n))
		return std::nullopt;
	t.boundsY = float(double(n) / 1000.0);
	int *crops[] = {&t.cropLeft, &t.cropTop, &t.cropRight, &t.cropBottom};
	for (size_t i = 0; i < 4; ++i) {
		if (!parseInt(f[11 + i], -100000, 100000, n))
			return std::nullopt;
		*crops[i] = int(n);
	}
	return t;
}

ItemAction decideItem(const ItemState &s)
{
	if (!s.exists)
		return s.madeBefore ? ItemAction::KeepRemoved : ItemAction::Create;
	if (!s.recorded)
		return ItemAction::NotOurs;
	return sameTransform(s.current, *s.recorded) ? ItemAction::Update : ItemAction::KeepMoved;
}

bool sameName(std::string_view a, std::string_view b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
		if (lower(a[i]) != lower(b[i]))
			return false;
	return true;
}

std::string uniqueName(const std::string &base, const std::vector<std::string> &taken)
{
	auto isTaken = [&](const std::string &name) {
		return std::any_of(taken.begin(), taken.end(), [&](const std::string &t) { return sameName(t, name); });
	};
	if (!isTaken(base))
		return base;
	for (int n = 2; n < 10000; ++n) {
		std::string candidate = base + " " + std::to_string(n);
		if (!isTaken(candidate))
			return candidate;
	}
	return base + " " + std::to_string(taken.size() + 10000);
}

std::string joinKeys(const std::vector<std::string> &keys)
{
	std::string out;
	for (const std::string &k : keys) {
		if (k.empty() || k.find('|') != std::string::npos)
			continue;
		if (!out.empty())
			out += '|';
		out += k;
	}
	return out;
}

std::vector<std::string> splitKeys(std::string_view text)
{
	std::vector<std::string> out;
	if (text.empty())
		return out;
	for (std::string_view k : split(text, '|')) {
		if (k.empty() || k.size() > 64)
			continue;
		std::string key(k);
		if (std::find(out.begin(), out.end(), key) == out.end())
			out.push_back(std::move(key));
	}
	return out;
}

} // namespace blufox

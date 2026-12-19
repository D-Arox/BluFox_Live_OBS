// SPDX-License-Identifier: GPL-2.0-or-later
// Update check, pre-release opt-in, download URLs, checksum verification and
// the never-while-live rule.
#include "check.hpp"
#include "sha256.hpp"
#include "update.hpp"

#include <string>

using namespace blufox;

namespace {

ReleaseInfo rel(const char *tag, bool pre = false, bool draft = false)
{
	ReleaseInfo r;
	r.tag = tag;
	r.prerelease = pre;
	r.draft = draft;
	r.assets = {kWindowsSetupAsset, kChecksumsAsset};
	return r;
}

void testSha256()
{
	// FIPS 180-4 / NIST test vectors
	CHECK_EQ(sha256Hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
	CHECK_EQ(sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
	CHECK_EQ(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
		 std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
	// One million 'a', fed in odd-sized pieces so the block buffer is exercised.
	Sha256 h;
	const std::string chunk(997, 'a');
	size_t left = 1000000;
	while (left > 0) {
		const size_t n = left < chunk.size() ? left : chunk.size();
		h.update(chunk.data(), n);
		left -= n;
	}
	CHECK_EQ(h.hexDigest(), std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
	// 55, 56 and 64 bytes: the padding edge cases
	CHECK_EQ(sha256Hex(std::string(55, 'x')).size(), 64u);
	CHECK(sha256Hex(std::string(56, 'x')) != sha256Hex(std::string(55, 'x')));
	CHECK(sha256Hex(std::string(64, 'x')) != sha256Hex(std::string(63, 'x')));
}

void testVersionAndBeta()
{
	// Beta updates default: off on a normal release, on when running a pre-release.
	CHECK(!defaultBetaUpdates("0.2.0"));
	CHECK(defaultBetaUpdates("0.2.0-beta.1"));
	CHECK(!defaultBetaUpdates("garbage"));

	CHECK(isUpdateAvailable("0.1.0", "v0.1.1", false));
	CHECK(!isUpdateAvailable("0.1.0", "v0.1.0", false));
	CHECK(!isUpdateAvailable("0.1.1", "v0.1.0", true));
	CHECK(!isUpdateAvailable("0.1.0", "v0.2.0-beta.1", false));
	CHECK(isUpdateAvailable("0.1.0", "v0.2.0-beta.1", true));
	CHECK(isUpdateAvailable("0.2.0-beta.1", "v0.2.0", false));
	CHECK(!isUpdateAvailable("0.2.0-beta.1", "v0.2.0-beta.2", false));
	CHECK(isUpdateAvailable("0.2.0-beta.1", "v0.2.0-beta.2", true));
	CHECK(isUpdateAvailable("0.2.0-beta.2", "v0.2.0-beta.10", true));
	CHECK(!isUpdateAvailable("0.2.0", "v0.2.0-rc.1", true));
}

void testPickUpdate()
{
	const std::vector<ReleaseInfo> list{rel("v0.3.0-beta.1", true), rel("v0.2.1"), rel("v0.2.0"),
					    rel("v0.4.0", false, true), rel("not-a-version")};
	// Stable channel: the newest stable release, never the draft.
	auto pick = pickUpdate("0.2.0", list, false);
	CHECK(pick.has_value() && list[*pick].tag == "v0.2.1");
	// Beta channel: the pre-release is newer.
	pick = pickUpdate("0.2.0", list, true);
	CHECK(pick.has_value() && list[*pick].tag == "v0.3.0-beta.1");
	// Nothing newer
	CHECK(!pickUpdate("0.3.0", list, true).has_value());
	CHECK(!pickUpdate("0.2.1", list, false).has_value());
	// GitHub says normal release, but the tag is a pre-release: still beta only.
	const std::vector<ReleaseInfo> mislabelled{rel("v0.5.0-rc.1", false)};
	CHECK(!pickUpdate("0.4.0", mislabelled, false).has_value());
	CHECK(pickUpdate("0.4.0", mislabelled, true).has_value());
	// And the other way round: a plain tag published as a pre-release.
	const std::vector<ReleaseInfo> flagged{rel("v0.5.0", true)};
	CHECK(!pickUpdate("0.4.0", flagged, false).has_value());
	// Order in the list does not matter.
	const std::vector<ReleaseInfo> shuffled{rel("v0.2.0"), rel("v0.2.2"), rel("v0.2.1")};
	pick = pickUpdate("0.1.0", shuffled, false);
	CHECK(pick.has_value() && shuffled[*pick].tag == "v0.2.2");
	CHECK(hasAsset(list[1], kWindowsSetupAsset));
	CHECK(!hasAsset(list[1], "other.exe"));
}

void testUrls()
{
	const std::string url = releaseAssetUrl("v0.2.1", kWindowsSetupAsset);
	CHECK_EQ(url, std::string("https://github.com/D-Arox/BluFox_Live_OBS/releases/download/v0.2.1/"
				  "BluFox-Live-OBS-windows-x64-setup.exe"));
	CHECK(isReleaseDownloadUrl(url));
	CHECK(releaseAssetUrl("v0.2.1/../x", kWindowsSetupAsset).empty());
	CHECK(releaseAssetUrl("v0.2.1", "../evil.exe").empty());
	CHECK(releaseAssetUrl("v0.2.1", "a b.exe").empty());
	CHECK(releaseAssetUrl("v0.2.1", "").empty());

	// Other repositories, hosts, schemes and tricks are refused.
	CHECK(!isReleaseDownloadUrl("https://github.com/evil/BluFox_Live_OBS/releases/download/v0.2.1/x.exe"));
	CHECK(!isReleaseDownloadUrl("http://github.com/D-Arox/BluFox_Live_OBS/releases/download/v0.2.1/x.exe"));
	CHECK(!isReleaseDownloadUrl("https://github.com/D-Arox/BluFox_Live_OBS/releases/download/v0.2.1/x.exe?y"));
	CHECK(!isReleaseDownloadUrl("https://github.com/D-Arox/BluFox_Live_OBS/releases/download/v0.2.1/a/b.exe"));
	CHECK(!isReleaseDownloadUrl("https://github.com/D-Arox/BluFox_Live_OBS/releases/download/evil/x.exe"));
	CHECK(!isReleaseDownloadUrl(
		"https://github.com.evil.example/D-Arox/BluFox_Live_OBS/releases/download/v1.0.0/x"));
	CHECK(!isReleaseDownloadUrl("https://objects.githubusercontent.com/github-production-release-asset/1"));

	CHECK(isReleaseRedirectUrl("https://objects.githubusercontent.com/github-production-release-asset-2e65be/1/2"
				   "?X-Amz-Algorithm=AWS4-HMAC-SHA256&response-content-disposition=attachment"));
	CHECK(isReleaseRedirectUrl(
		"https://release-assets.githubusercontent.com/github-production-release-asset/1498396996/abc"));
	CHECK(!isReleaseRedirectUrl("http://release-assets.githubusercontent.com/x"));
	CHECK(!isReleaseRedirectUrl("https://release-assets.githubusercontent.com.evil.example/x"));
	CHECK(!isReleaseRedirectUrl("http://objects.githubusercontent.com/x"));
	CHECK(!isReleaseRedirectUrl("https://objects.githubusercontent.com:8443/x"));
	CHECK(!isReleaseRedirectUrl("https://evil.example/objects.githubusercontent.com/x"));
	CHECK(!isReleaseRedirectUrl("https://objects.githubusercontent.com.evil.example/x"));
	CHECK(!isReleaseRedirectUrl("https://raw.githubusercontent.com/x"));
	CHECK(!isReleaseRedirectUrl("https://github.com/D-Arox/BluFox_Live_OBS/releases/download/v1.0.0/x"));
}

void testChecksums()
{
	const std::string good = "bf471172b5a9eda91097409961e3cb028af7d189696c9d7b6d2ad99a69ce30c4";
	const std::string other = "de4e60c080008e18ef38406f65229d7a839c7b0191ed360838cadd3b9a9b782f";

	// sha256sum format, both separators
	const std::string sums = other + "  BluFox-Live-OBS-windows-x64.zip\n" + good +
				 "  BluFox-Live-OBS-windows-x64-setup.exe\n" + other + " *something-else.exe\r\n";
	CHECK_EQ(findChecksum(sums, kWindowsSetupAsset), good);
	CHECK_EQ(findChecksum(sums, "something-else.exe"), other);
	CHECK(findChecksum(sums, "missing.exe").empty());
	// A name that only starts like ours does not count.
	CHECK(findChecksum(good + "  BluFox-Live-OBS-windows-x64-setup.exe.old\n", kWindowsSetupAsset).empty());

	// The release notes' format (what release.yml writes)
	const std::string notes = "### Checksums (SHA-256)\n\n    BluFox-Live-OBS-windows-x64-setup.exe: " + good +
				  "\n    BluFox-Live-OBS-windows-x64.zip: " + other + "\n\n**Note**\n";
	CHECK_EQ(findChecksum(notes, kWindowsSetupAsset), good);

	// Upper case is accepted and normalised
	std::string upper = good;
	for (char &c : upper)
		c = static_cast<char>(c >= 'a' && c <= 'f' ? c - 32 : c);
	CHECK_EQ(findChecksum(upper + "  BluFox-Live-OBS-windows-x64-setup.exe\n", kWindowsSetupAsset), good);

	// Listed twice with different values: trust neither
	CHECK(findChecksum(good + "  a.exe\n" + other + "  a.exe\n", "a.exe").empty());
	// Listed twice with the same value is fine
	CHECK_EQ(findChecksum(good + "  a.exe\n" + good + "  a.exe\n", "a.exe"), good);
	// Malformed hashes
	CHECK(findChecksum(good.substr(0, 63) + "  a.exe\n", "a.exe").empty());
	CHECK(findChecksum("a.exe: " + good + "0\n", "a.exe").empty());
	CHECK(findChecksum("zz" + good.substr(2) + "  a.exe\n", "a.exe").empty());

	CHECK(verifyChecksum(good, good, "") == ChecksumVerdict::Match);
	CHECK(verifyChecksum(good, "", good) == ChecksumVerdict::Match);
	CHECK(verifyChecksum(good, good, good) == ChecksumVerdict::Match);
	CHECK(verifyChecksum(upper, good, "") == ChecksumVerdict::Match);
	CHECK(verifyChecksum(other, good, good) == ChecksumVerdict::Mismatch);
	CHECK(verifyChecksum(good, good, other) == ChecksumVerdict::Conflict);
	CHECK(verifyChecksum(good, "", "") == ChecksumVerdict::Missing);
	CHECK(verifyChecksum(good, "not-a-hash", "") == ChecksumVerdict::Missing);
	CHECK(verifyChecksum("", good, "") == ChecksumVerdict::Mismatch);

	// End to end: the hash of downloaded bytes against a published list
	const std::string file = "MZ pretend this is the setup";
	const std::string published = sha256Hex(file) + "  " + kWindowsSetupAsset + "\n";
	CHECK(verifyChecksum(sha256Hex(file), findChecksum(published, kWindowsSetupAsset), "") ==
	      ChecksumVerdict::Match);
	CHECK(verifyChecksum(sha256Hex(file + "!"), findChecksum(published, kWindowsSetupAsset), "") ==
	      ChecksumVerdict::Mismatch);
}

void testNeverWhileLive()
{
	CHECK(updateBlock({}) == UpdateBlock::None);
	LiveActivity a;
	a.streaming = true;
	CHECK(updateBlock(a) == UpdateBlock::Streaming);
	a = LiveActivity();
	a.extraOutputs = true;
	CHECK(updateBlock(a) == UpdateBlock::Streaming);
	a = LiveActivity();
	a.recording = true;
	CHECK(updateBlock(a) == UpdateBlock::Recording);
	a.streaming = true;
	CHECK(updateBlock(a) == UpdateBlock::Streaming);
}

} // namespace

int main()
{
	testSha256();
	testVersionAndBeta();
	testPickUpdate();
	testUrls();
	testChecksums();
	testNeverWhileLive();
	TEST_MAIN_END();
}

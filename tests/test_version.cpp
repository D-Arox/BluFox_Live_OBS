// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "version.hpp"

using namespace blufox;

int main()
{
	auto v = parseVersion("v1.2.3");
	CHECK(v.has_value());
	CHECK(v && v->major == 1 && v->minor == 2 && v->patch == 3 && v->prerelease.empty());
	CHECK(parseVersion("1.2.3-beta.1").has_value());
	CHECK(!parseVersion("1.2").has_value());
	CHECK(!parseVersion("1.2.3.4").has_value());
	CHECK(!parseVersion("01.2.3").has_value());
	CHECK(!parseVersion("1.2.3-").has_value());
	CHECK(!parseVersion("1.2.3-beta..1").has_value());
	CHECK(!parseVersion("1.2.3+build").has_value());
	CHECK(!parseVersion("1.2.3/../../evil").has_value());
	CHECK(!parseVersion("1.2.3-beta/x").has_value());
	CHECK(!parseVersion("").has_value());
	CHECK(!parseVersion("v").has_value());
	CHECK(!parseVersion("1.2.9999999999").has_value());

	CHECK(isUpdateAvailable("1.0.0", "v1.0.1"));
	CHECK(isUpdateAvailable("1.0.0", "1.1.0"));
	CHECK(isUpdateAvailable("1.9.9", "2.0.0"));
	CHECK(isUpdateAvailable("1.10.0", "1.11.0"));
	CHECK(!isUpdateAvailable("1.10.0", "1.9.0"));
	CHECK(!isUpdateAvailable("1.0.0", "1.0.0"));
	CHECK(!isUpdateAvailable("1.0.1", "1.0.0"));
	CHECK(!isUpdateAvailable("1.0.0", "garbage"));
	CHECK(!isUpdateAvailable("garbage", "1.0.0"));
	// Pre-releases are not offered to people on a normal release...
	CHECK(!isUpdateAvailable("1.0.0", "1.1.0-beta.1"));
	// ...but someone on a beta is told about the final release.
	CHECK(isUpdateAvailable("1.1.0-beta.1", "1.1.0"));
	CHECK(isUpdateAvailable("1.1.0-beta.1", "1.1.0-beta.2"));

	// SemVer precedence for pre-releases
	auto cmp = [](const char *a, const char *b) {
		return compareVersions(*parseVersion(a), *parseVersion(b));
	};
	CHECK(cmp("1.0.0-alpha", "1.0.0-alpha.1") < 0);
	CHECK(cmp("1.0.0-alpha.1", "1.0.0-alpha.beta") < 0);
	CHECK(cmp("1.0.0-beta.2", "1.0.0-beta.11") < 0);
	CHECK(cmp("1.0.0-rc.1", "1.0.0") < 0);
	CHECK(cmp("1.0.0", "1.0.0") == 0);

	CHECK_EQ(releasePageUrl("v1.2.3"),
		 std::string("https://github.com/D-Arox/BluFox_Live_OBS/releases/tag/v1.2.3"));
	CHECK(releasePageUrl("v1.2.3\"><script>").empty());
	CHECK(releasePageUrl("../../evil").empty());

	TEST_MAIN_END();
}

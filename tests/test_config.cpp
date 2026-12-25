// SPDX-License-Identifier: GPL-2.0-or-later
// Settings must survive a save/load round trip, including "start with OBS".
#include "check.hpp"
#include "config_data.hpp"

#include <QFile>
#include <QTemporaryDir>

using namespace blufox;

int main()
{
	ConfigData data;
	data.wizardDone = true;
	data.uploadKbps = 23500;
	data.uploadAtLeast = true;
	data.updateCheckEnabled = false;
	data.lastUpdateCheck = 1765700000;
	data.lastSeenTag = QStringLiteral("v1.2.0");
	data.dockChatOpen = false;
	data.betaUpdates = 1;
	data.mainWithGoLive = false;
	data.dockDetailsOpen = true;
	data.dockRailOpen = false;
	data.dockRailOpenLive = true;
	data.twitchNoteDismissed = QStringLiteral("1440p60/1080p60");
	data.reopenObsAfterUpdate = false;
	data.scenesCollection = QStringLiteral("BluFox Live 2");
	data.scenesLayoutVersion = 7;
	data.scenesLayoutDismissed = 8;
	data.scenesOverlaysSeen = QStringLiteral("2026-12-11T09:00:00.000Z");
	data.quickActions = QStringLiteral("marker,clip|cols=4|ad=90,BRB,1|clip=1|brb=");
	data.startScene = QStringLiteral("Starting soon");
	data.lastStreamEndedAt = 1766620080000;
	data.lastStreamSeconds = 13260;
	data.lastPeakViewers = 1612;
	data.replayAlsoClip = true;
	data.miniBarOnTop = false;

	Destination yt;
	yt.id = QStringLiteral("a1");
	yt.platform = Platform::YouTube;
	yt.server = QStringLiteral("rtmps://a.rtmp.youtube.com/live2");
	yt.startWithObs = false; // the setting people reported as "not sticking"
	yt.encoderMode = EncoderMode::Share;
	data.destinations.push_back(yt);

	Destination kick;
	kick.id = QStringLiteral("b2");
	kick.platform = Platform::Kick;
	kick.server = QStringLiteral("rtmps://x.global-contribute.live-video.net/app");
	kick.enabled = false;
	kick.encoderMode = EncoderMode::Own;
	kick.encoderId = QStringLiteral("jim_nvenc");
	kick.bitrateKbps = 4500;
	kick.height = 936;
	kick.audioKbps = 128;
	kick.audioTrack = 3;
	kick.delaySeconds = 30;
	kick.canvasUuid = QStringLiteral("canvas-uuid");
	data.destinations.push_back(kick);

	Destination custom;
	custom.id = QStringLiteral("c3");
	custom.platform = Platform::Custom;
	custom.name = QStringLiteral("My server");
	custom.server = QStringLiteral("rtmp://example.org/live");
	data.destinations.push_back(custom);

	// In memory
	{
		ConfigData back;
		CHECK(parseConfig(serializeConfig(data), back));
		CHECK_EQ(back.version, kConfigVersion);
		CHECK(back.wizardDone);
		CHECK_EQ(back.uploadKbps, 23500);
		CHECK(back.uploadAtLeast);
		CHECK(!back.updateCheckEnabled);
		CHECK_EQ(back.lastUpdateCheck, qint64(1765700000));
		CHECK(back.lastSeenTag == QStringLiteral("v1.2.0"));
		CHECK(!back.dockChatOpen);
		CHECK_EQ(back.betaUpdates, 1);
		CHECK(!back.mainWithGoLive);
		CHECK(back.dockDetailsOpen);
		CHECK(!back.dockRailOpen);
		CHECK(back.dockRailOpenLive);
		CHECK(back.twitchNoteDismissed == QStringLiteral("1440p60/1080p60"));
		CHECK(!back.reopenObsAfterUpdate);
		CHECK(back.scenesCollection == QStringLiteral("BluFox Live 2"));
		CHECK_EQ(back.scenesLayoutVersion, 7);
		CHECK_EQ(back.scenesLayoutDismissed, 8);
		CHECK(back.scenesOverlaysSeen == QStringLiteral("2026-12-11T09:00:00.000Z"));
		CHECK(back.quickActions == data.quickActions);
		CHECK(back.startScene == QStringLiteral("Starting soon"));
		CHECK_EQ(back.lastStreamEndedAt, qint64(1766620080000));
		CHECK_EQ(back.lastStreamSeconds, qint64(13260));
		CHECK_EQ(back.lastPeakViewers, 1612);
		CHECK(back.replayAlsoClip);
		CHECK(!back.miniBarOnTop);
		CHECK_EQ(back.destinations.size(), 3);
		if (back.destinations.size() == 3) {
			const Destination &a = back.destinations[0];
			CHECK(a.id == yt.id && a.platform == Platform::YouTube && a.server == yt.server);
			CHECK(!a.startWithObs);
			CHECK(a.enabled);
			CHECK(a.encoderMode == EncoderMode::Share);
			const Destination &b = back.destinations[1];
			CHECK(b.platform == Platform::Kick && !b.enabled && b.startWithObs);
			CHECK(b.encoderMode == EncoderMode::Own && b.encoderId == QStringLiteral("jim_nvenc"));
			CHECK(b.bitrateKbps == 4500 && b.height == 936 && b.audioKbps == 128);
			CHECK(b.audioTrack == 3 && b.delaySeconds == 30 &&
			      b.canvasUuid == QStringLiteral("canvas-uuid"));
			const Destination &c = back.destinations[2];
			CHECK(c.name == QStringLiteral("My server") && c.displayName() == QStringLiteral("My server"));
		}
	}

	// The file never contains a key field
	CHECK(!serializeConfig(data).contains("\"key\""));

	// On disk, atomically, with a backup
	{
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("sub/blufox-live.json"));
		CHECK(saveConfigFile(path, data));
		CHECK(QFile::exists(path));
		CHECK(QFile::exists(path + QStringLiteral(".bak")));
		ConfigData loaded;
		CHECK(loadConfigFile(path, loaded));
		CHECK_EQ(loaded.destinations.size(), 3);
		CHECK(loaded.destinations.size() == 3 && !loaded.destinations[0].startWithObs);

		// A damaged main file falls back to the backup
		QFile f(path);
		CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
		f.write("{ broken");
		f.close();
		ConfigData fromBackup;
		CHECK(loadConfigFile(path, fromBackup));
		CHECK_EQ(fromBackup.destinations.size(), 3);

		// Missing files: nothing loaded
		ConfigData none;
		CHECK(!loadConfigFile(dir.filePath(QStringLiteral("missing.json")), none));
	}

	// Garbage and hostile values
	{
		ConfigData out;
		CHECK(!parseConfig("[]", out));
		CHECK(!parseConfig("{}", out)); // no version
		CHECK(!parseConfig("", out));
		CHECK(parseConfig(R"({"version":1,"destinations":[{"id":"x","platform":"nope","bitrate":-5,
			"height":99999,"audio_track":42,"delay_sec":-1,"start_with_obs":"yes"},{"platform":"kick"}]})",
				  out));
		CHECK_EQ(out.destinations.size(), 1); // the entry without an id is dropped
		CHECK(out.dockChatOpen);              // missing: the dock's chat is open
		CHECK_EQ(out.betaUpdates, -1);        // missing: not chosen, follows the running version
		CHECK(out.mainWithGoLive);            // missing: Go live starts OBS's own stream
		CHECK(!out.dockDetailsOpen);
		CHECK(out.dockRailOpen);      // missing: the sidebar shows its words before the stream
		CHECK(!out.dockRailOpenLive); // and folds away while live
		CHECK(out.reopenObsAfterUpdate);
		CHECK(out.scenesCollection.isEmpty()); // missing: no scenes built yet
		CHECK_EQ(out.scenesLayoutVersion, 0);
		CHECK(!out.uploadAtLeast); // missing: the figure is taken as the line's limit
		if (!out.destinations.isEmpty()) {
			const Destination &d = out.destinations[0];
			CHECK(d.platform == Platform::Custom);
			CHECK_EQ(d.bitrateKbps, 200);
			CHECK_EQ(d.height, 4320);
			CHECK_EQ(d.audioTrack, 6);
			CHECK_EQ(d.delaySeconds, 0);
			CHECK(d.startWithObs); // wrong type: default
		}
	}

	TEST_MAIN_END();
}

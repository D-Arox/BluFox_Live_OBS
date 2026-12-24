// SPDX-License-Identifier: GPL-2.0-or-later
#include "config_data.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace blufox {

namespace {

const char *modeToString(EncoderMode m)
{
	switch (m) {
	case EncoderMode::Share:
		return "share";
	case EncoderMode::Own:
		return "own";
	case EncoderMode::Auto:
		break;
	}
	return "auto";
}

EncoderMode modeFromString(const QString &v)
{
	if (v == QLatin1String("share"))
		return EncoderMode::Share;
	if (v == QLatin1String("own"))
		return EncoderMode::Own;
	return EncoderMode::Auto;
}

int clampInt(const QJsonValue &v, int fallback, int lo, int hi)
{
	if (!v.isDouble())
		return fallback;
	const double d = v.toDouble();
	if (d < lo)
		return lo;
	if (d > hi)
		return hi;
	return static_cast<int>(d);
}

bool boolOr(const QJsonValue &v, bool fallback)
{
	return v.isBool() ? v.toBool() : fallback;
}

bool writeAtomically(const QString &path, const QByteArray &bytes)
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return false;
	if (file.write(bytes) != bytes.size()) {
		file.cancelWriting();
		return false;
	}
	return file.commit();
}

bool readFile(const QString &path, ConfigData &out)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return false;
	const QByteArray bytes = file.read(4 * 1024 * 1024);
	return parseConfig(bytes, out);
}

} // namespace

QString Destination::displayName() const
{
	if (!name.trimmed().isEmpty())
		return name.trimmed();
	return QString::fromUtf8(platformInfo(platform).displayName);
}

QByteArray serializeConfig(const ConfigData &data)
{
	QJsonObject root;
	root["version"] = kConfigVersion;
	root["wizard_done"] = data.wizardDone;
	root["upload_kbps"] = data.uploadKbps;
	root["upload_at_least"] = data.uploadAtLeast;
	root["update_check"] = data.updateCheckEnabled;
	root["last_update_check"] = static_cast<double>(data.lastUpdateCheck);
	root["last_seen_tag"] = data.lastSeenTag;
	root["dock_chat_open"] = data.dockChatOpen;
	root["beta_updates"] = data.betaUpdates;
	root["main_with_go_live"] = data.mainWithGoLive;
	root["dock_details_open"] = data.dockDetailsOpen;
	root["dock_rail_open"] = data.dockRailOpen;
	root["dock_rail_open_live"] = data.dockRailOpenLive;
	root["twitch_note_dismissed"] = data.twitchNoteDismissed;
	root["reopen_obs_after_update"] = data.reopenObsAfterUpdate;
	root["scenes_collection"] = data.scenesCollection;
	root["scenes_layout_version"] = data.scenesLayoutVersion;
	root["scenes_layout_dismissed"] = data.scenesLayoutDismissed;
	root["scenes_overlays_seen"] = data.scenesOverlaysSeen;
	root["quick_actions"] = data.quickActions;
	root["start_scene"] = data.startScene;
	root["last_stream_ended_at"] = static_cast<double>(data.lastStreamEndedAt);
	root["last_stream_seconds"] = static_cast<double>(data.lastStreamSeconds);
	root["last_peak_viewers"] = data.lastPeakViewers;
	root["replay_also_clip"] = data.replayAlsoClip;
	root["mini_bar_on_top"] = data.miniBarOnTop;

	QJsonArray list;
	for (const Destination &d : data.destinations) {
		QJsonObject o;
		o["id"] = d.id;
		o["platform"] = QString::fromUtf8(platformInfo(d.platform).id);
		o["name"] = d.name;
		o["server"] = d.server;
		o["enabled"] = d.enabled;
		o["start_with_obs"] = d.startWithObs;
		o["encoder_mode"] = QString::fromUtf8(modeToString(d.encoderMode));
		o["encoder_id"] = d.encoderId;
		o["bitrate"] = d.bitrateKbps;
		o["height"] = d.height;
		o["audio_bitrate"] = d.audioKbps;
		o["audio_track"] = d.audioTrack;
		o["delay_sec"] = d.delaySeconds;
		o["canvas"] = d.canvasUuid;
		// No key field, on purpose.
		list.append(o);
	}
	root["destinations"] = list;
	return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool parseConfig(const QByteArray &json, ConfigData &out)
{
	QJsonParseError error{};
	const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject())
		return false;
	const QJsonObject root = doc.object();
	if (!root["version"].isDouble())
		return false;

	ConfigData data;
	data.version = clampInt(root["version"], kConfigVersion, 1, 1000000);
	data.wizardDone = boolOr(root["wizard_done"], false);
	data.uploadKbps = clampInt(root["upload_kbps"], 0, 0, 10000000);
	data.uploadAtLeast = boolOr(root["upload_at_least"], false);
	data.updateCheckEnabled = boolOr(root["update_check"], true);
	data.lastUpdateCheck =
		root["last_update_check"].isDouble() ? static_cast<qint64>(root["last_update_check"].toDouble()) : 0;
	data.lastSeenTag = root["last_seen_tag"].toString().left(64);
	data.dockChatOpen = boolOr(root["dock_chat_open"], true);
	data.betaUpdates = clampInt(root["beta_updates"], -1, -1, 1);
	data.mainWithGoLive = boolOr(root["main_with_go_live"], true);
	data.dockDetailsOpen = boolOr(root["dock_details_open"], false);
	data.dockRailOpen = boolOr(root["dock_rail_open"], true);
	data.dockRailOpenLive = boolOr(root["dock_rail_open_live"], false);
	data.twitchNoteDismissed = root["twitch_note_dismissed"].toString().left(200);
	data.reopenObsAfterUpdate = boolOr(root["reopen_obs_after_update"], true);
	data.scenesCollection = root["scenes_collection"].toString().left(200);
	data.scenesLayoutVersion = clampInt(root["scenes_layout_version"], 0, 0, 2147483647);
	data.scenesLayoutDismissed = clampInt(root["scenes_layout_dismissed"], 0, 0, 2147483647);
	data.scenesOverlaysSeen = root["scenes_overlays_seen"].toString().left(40);
	data.quickActions = root["quick_actions"].toString().left(2000);
	data.startScene = root["start_scene"].toString().left(200);
	data.lastStreamEndedAt = root["last_stream_ended_at"].isDouble()
					 ? qMax<qint64>(0, static_cast<qint64>(root["last_stream_ended_at"].toDouble()))
					 : 0;
	data.lastStreamSeconds = root["last_stream_seconds"].isDouble()
					 ? qBound<qint64>(0,
							  static_cast<qint64>(root["last_stream_seconds"].toDouble()),
							  qint64(7) * 24 * 3600)
					 : 0;
	data.lastPeakViewers = clampInt(root["last_peak_viewers"], -1, -1, 100000000);
	data.replayAlsoClip = boolOr(root["replay_also_clip"], false);
	data.miniBarOnTop = boolOr(root["mini_bar_on_top"], true);

	const QJsonArray list = root["destinations"].toArray();
	for (qsizetype i = 0; i < list.size(); ++i) {
		const QJsonValue v = list.at(i);
		if (!v.isObject())
			continue;
		const QJsonObject o = v.toObject();
		Destination d;
		d.id = o["id"].toString().left(64);
		if (d.id.isEmpty())
			continue;
		d.platform = platformFromId(o["platform"].toString().toStdString());
		d.name = o["name"].toString().left(40);
		d.server = o["server"].toString().left(512);
		d.enabled = boolOr(o["enabled"], true);
		d.startWithObs = boolOr(o["start_with_obs"], true);
		d.encoderMode = modeFromString(o["encoder_mode"].toString());
		const QString encoder = o["encoder_id"].toString().left(128);
		if (!encoder.isEmpty())
			d.encoderId = encoder;
		d.bitrateKbps = clampInt(o["bitrate"], 6000, 200, 100000);
		d.height = clampInt(o["height"], 1080, 144, 4320);
		d.audioKbps = clampInt(o["audio_bitrate"], 160, 32, 512);
		d.audioTrack = clampInt(o["audio_track"], 1, 1, 6);
		d.delaySeconds = clampInt(o["delay_sec"], 0, 0, 3600);
		d.canvasUuid = o["canvas"].toString().left(64);
		data.destinations.push_back(d);
	}
	out = data;
	return true;
}

bool saveConfigFile(const QString &path, const ConfigData &data)
{
	const QByteArray bytes = serializeConfig(data);
	if (!writeAtomically(path, bytes))
		return false;
	writeAtomically(path + QStringLiteral(".bak"), bytes);
	return true;
}

bool loadConfigFile(const QString &path, ConfigData &out)
{
	if (readFile(path, out))
		return true;
	return readFile(path + QStringLiteral(".bak"), out);
}

} // namespace blufox

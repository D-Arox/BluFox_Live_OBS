// SPDX-License-Identifier: GPL-2.0-or-later
// Keeps the "BluFox Live" scenes in step with BluFox after they were built:
// - asks BluFox for the layout about once a minute (only while connected,
//   BluFox Live is available and the scenes exist);
// - a new overlay link (made again in BluFox) goes into the builder's browser
//   sources by itself, and overlay changes are told once ("Your overlays
//   were updated");
// - a new layout from the web's "Send to OBS" is only offered ("New layout
//   from BluFox, apply?"): nothing changes until the streamer says Apply.
#pragma once

#include "layout.hpp"
#include "obs_scenes.hpp"

#include <QObject>
#include <QTimer>

#include <functional>

namespace blufox {

enum class LayoutError {
	None,
	NeedsReconnect, // the connection is older than the scene builder (403 insufficient_scope)
	NotAllowed,     // 403: the person's role doesn't allow the overlays (or Live isn't available)
	Unreachable,    // no answer, or something that isn't a layout
};

class SceneSync : public QObject {
	Q_OBJECT

public:
	static SceneSync &instance();

	// The latest layout (valid after a successful fetch).
	bool hasLayout() const { return hasLayout_; }
	const Layout &layout() const { return layout_; }
	LayoutError lastError() const { return error_; }

	// Fetches now; 'done' runs on the UI thread with the result.
	void fetch(std::function<void(bool ok)> done = {});
	void setPolling(bool on);

	// The builder finished: remember the collection and what is in it.
	void builtInto(const QString &collection);
	// The scenes exist and their collection is the current one.
	bool scenesOpen() const;
	bool scenesBuilt() const;

	// The dock's two cards.
	bool layoutOffered() const; // "New layout from BluFox"
	ApplyReport offeredChanges() const { return offered_; }
	bool overlaysNotice() const { return overlaysNotice_; }
	void applyLayout();
	void dismissLayout();
	void acknowledgeOverlays();

	// Called on OBS's scene collection events.
	void collectionChanged();

signals:
	void changed();

private:
	SceneSync();
	void onLayout();

	QTimer timer_;
	bool polling_ = false;
	bool inFlight_ = false;
	bool hasLayout_ = false;
	Layout layout_;
	LayoutError error_ = LayoutError::None;
	ApplyReport offered_;
	bool overlaysNotice_ = false;
};

} // namespace blufox

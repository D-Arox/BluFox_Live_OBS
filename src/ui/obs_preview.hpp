// SPDX-License-Identifier: GPL-2.0-or-later
// Live pictures for "Build my scenes": a source drawn by OBS itself into a
// native child window (obs_display), and a mic level meter (obs_volmeter).
// Where OBS can't draw into a window (Wayland), the preview paints the
// fallback the caller gives it instead.
#pragma once

#include <QPaintEngine>
#include <QTimer>
#include <QWidget>

#include <obs.h>

#include <atomic>
#include <functional>

namespace blufox {

class SourcePreview : public QWidget {
	Q_OBJECT
public:
	explicit SourcePreview(QWidget *parent = nullptr);
	~SourcePreview() override;

	// Draws 'source' (a scene or an input) scaled to fit. Holds a weak reference
	// only; null shows the fallback.
	void setSource(obs_source_t *source);
	void setFallback(std::function<void(QPainter &, const QRectF &)> paint);
	// False where OBS can't draw into a window here (the fallback is shown).
	static bool liveSupported();
	QPaintEngine *paintEngine() const override;

protected:
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;

private:
	static void draw(void *param, uint32_t cx, uint32_t cy);
	void createDisplay();
	void destroyDisplay();
	void syncDisplaySize();
	bool live() const { return display_ != nullptr && weak_ != nullptr; }

	obs_display_t *display_ = nullptr;
	bool screenHooked_ = false;
	obs_weak_source_t *weak_ = nullptr;
	std::function<void(QPainter &, const QRectF &)> fallback_;
};

class MicMeter : public QWidget {
	Q_OBJECT
public:
	explicit MicMeter(QWidget *parent = nullptr);
	~MicMeter() override;
	void setSource(obs_source_t *source); // null: an empty meter
	void setColors(const QColor &ok, const QColor &warn, const QColor &bad, const QColor &off);
	QSize sizeHint() const override { return QSize(96, 18); }

protected:
	void paintEvent(QPaintEvent *e) override;

private:
	static void levels(void *param, const float magnitude[MAX_AUDIO_CHANNELS], const float peak[MAX_AUDIO_CHANNELS],
			   const float inputPeak[MAX_AUDIO_CHANNELS]);

	obs_volmeter_t *meter_ = nullptr;
	std::atomic<float> peakDb_{-100.0f};
	float shownDb_ = -100.0f;
	QTimer timer_;
	QColor ok_, warn_, bad_, off_;
};

} // namespace blufox

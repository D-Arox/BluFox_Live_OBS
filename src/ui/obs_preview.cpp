// SPDX-License-Identifier: GPL-2.0-or-later
#include "obs_preview.hpp"

#include "i18n.hpp"

#include <QPainter>
#include <QResizeEvent>
#include <QShowEvent>
#include <QWindow>

#if !defined(_WIN32) && !defined(__APPLE__)
#include <obs-nix-platform.h>
#endif

#include <algorithm>
#include <cmath>

namespace blufox {

namespace {

bool toGsWindow(QWidget *w, gs_window &out)
{
#if defined(_WIN32)
	out.hwnd = reinterpret_cast<void *>(w->winId());
	return true;
#elif defined(__APPLE__)
	out.view = reinterpret_cast<id>(w->winId());
	return true;
#else
	if (obs_get_nix_platform() != OBS_NIX_PLATFORM_X11_EGL)
		return false; // Wayland needs a wl_surface: the painted preview instead
	out.id = static_cast<uint32_t>(w->winId());
	out.display = obs_get_nix_platform_display();
	return true;
#endif
}

} // namespace

SourcePreview::SourcePreview(QWidget *parent) : QWidget(parent)
{
	setAttribute(Qt::WA_PaintOnScreen);
	setAttribute(Qt::WA_StaticContents);
	setAttribute(Qt::WA_NoSystemBackground);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAttribute(Qt::WA_DontCreateNativeAncestors);
	setAttribute(Qt::WA_NativeWindow);
	setFocusPolicy(Qt::NoFocus);
}

SourcePreview::~SourcePreview()
{
	destroyDisplay();
	setSource(nullptr);
}

bool SourcePreview::liveSupported()
{
#if defined(_WIN32) || defined(__APPLE__)
	return true;
#else
	return obs_get_nix_platform() == OBS_NIX_PLATFORM_X11_EGL;
#endif
}

QPaintEngine *SourcePreview::paintEngine() const
{
	// OBS draws into the native window; Qt paints only the fallback.
	return live() ? nullptr : QWidget::paintEngine();
}

void SourcePreview::setSource(obs_source_t *source)
{
	obs_weak_source_t *old = weak_;
	weak_ = source ? obs_source_get_weak_source(source) : nullptr;
	if (old)
		obs_weak_source_release(old);
	const bool wantLive = weak_ != nullptr && liveSupported();
	setAttribute(Qt::WA_PaintOnScreen, wantLive);
	if (wantLive && isVisible() && !display_)
		createDisplay();
	if (!wantLive)
		destroyDisplay();
	update();
}

void SourcePreview::setFallback(std::function<void(QPainter &, const QRectF &)> paint)
{
	fallback_ = std::move(paint);
	update();
}

void SourcePreview::createDisplay()
{
	if (display_ || !weak_ || width() <= 0 || height() <= 0 || !windowHandle())
		return;
	gs_init_data info = {};
	if (!toGsWindow(this, info.window))
		return;
	const qreal dpr = devicePixelRatioF();
	info.cx = uint32_t(std::lround(width() * dpr));
	info.cy = uint32_t(std::lround(height() * dpr));
	info.format = GS_BGRA;
	info.zsformat = GS_ZS_NONE;
	display_ = obs_display_create(&info, 0x141a2c);
	if (display_)
		obs_display_add_draw_callback(display_, &SourcePreview::draw, this);
	// Moved to a screen with another scaling (125 %, 150 %): OBS's surface
	// follows in device pixels, or it would be drawn too small or too large.
	if (QWindow *w = windowHandle(); w && !screenHooked_) {
		screenHooked_ = true;
		connect(w, &QWindow::screenChanged, this, [this] { syncDisplaySize(); });
	}
}

void SourcePreview::syncDisplaySize()
{
	if (!display_)
		return;
	const qreal dpr = devicePixelRatioF();
	obs_display_resize(display_, uint32_t(std::lround(width() * dpr)), uint32_t(std::lround(height() * dpr)));
}

void SourcePreview::destroyDisplay()
{
	if (!display_)
		return;
	obs_display_remove_draw_callback(display_, &SourcePreview::draw, this);
	obs_display_destroy(display_);
	display_ = nullptr;
}

void SourcePreview::draw(void *param, uint32_t cx, uint32_t cy)
{
	auto *self = static_cast<SourcePreview *>(param);
	obs_source_t *source = obs_weak_source_get_source(self->weak_);
	if (!source)
		return;
	const uint32_t sw = obs_source_get_width(source);
	const uint32_t sh = obs_source_get_height(source);
	if (sw > 0 && sh > 0 && cx > 0 && cy > 0) {
		const float scale = std::min(float(cx) / float(sw), float(cy) / float(sh));
		const int pw = int(float(sw) * scale);
		const int ph = int(float(sh) * scale);
		const int px = (int(cx) - pw) / 2;
		const int py = (int(cy) - ph) / 2;
		gs_projection_push();
		gs_viewport_push();
		gs_ortho(0.0f, float(sw), 0.0f, float(sh), -100.0f, 100.0f);
		gs_set_viewport(px, py, pw, ph);
		obs_source_video_render(source);
		gs_viewport_pop();
		gs_projection_pop();
	}
	obs_source_release(source);
}

void SourcePreview::paintEvent(QPaintEvent *)
{
	if (live())
		return;
	QPainter p(this);
	p.fillRect(rect(), QColor(0x14, 0x1a, 0x2c));
	if (fallback_)
		fallback_(p, QRectF(rect()));
}

void SourcePreview::resizeEvent(QResizeEvent *e)
{
	QWidget::resizeEvent(e);
	if (display_) {
		syncDisplaySize();
	} else if (weak_ && isVisible()) {
		createDisplay();
	}
}

void SourcePreview::showEvent(QShowEvent *e)
{
	QWidget::showEvent(e);
	if (weak_ && liveSupported())
		createDisplay();
}

void SourcePreview::hideEvent(QHideEvent *e)
{
	destroyDisplay();
	QWidget::hideEvent(e);
}

// ---------------------------------------------------------------------------

MicMeter::MicMeter(QWidget *parent)
	: QWidget(parent),
	  ok_(0x4c, 0xc3, 0x8a),
	  warn_(0xe6, 0xb4, 0x50),
	  bad_(0xff, 0x6b, 0x6b),
	  off_(0x4a, 0x4f, 0x5e)
{
	setAccessibleName(T("Scenes.Devices.MicLevel"));
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	timer_.setInterval(50);
	connect(&timer_, &QTimer::timeout, this, [this] {
		// falls back slowly, rises at once (like OBS's own meters)
		const float now = peakDb_.exchange(-100.0f);
		shownDb_ = now > shownDb_ ? now : std::max(now, shownDb_ - 1.5f);
		update();
	});
}

MicMeter::~MicMeter()
{
	setSource(nullptr);
}

void MicMeter::setColors(const QColor &ok, const QColor &warn, const QColor &bad, const QColor &off)
{
	ok_ = ok;
	warn_ = warn;
	bad_ = bad;
	off_ = off;
	update();
}

void MicMeter::setSource(obs_source_t *source)
{
	if (meter_) {
		obs_volmeter_remove_callback(meter_, &MicMeter::levels, this);
		obs_volmeter_detach_source(meter_);
		obs_volmeter_destroy(meter_);
		meter_ = nullptr;
	}
	timer_.stop();
	shownDb_ = -100.0f;
	peakDb_ = -100.0f;
	if (source) {
		meter_ = obs_volmeter_create(OBS_FADER_LOG);
		obs_volmeter_attach_source(meter_, source);
		obs_volmeter_add_callback(meter_, &MicMeter::levels, this);
		timer_.start();
	}
	update();
}

void MicMeter::levels(void *param, const float[MAX_AUDIO_CHANNELS], const float peak[MAX_AUDIO_CHANNELS],
		      const float[MAX_AUDIO_CHANNELS])
{
	auto *self = static_cast<MicMeter *>(param);
	float top = -100.0f;
	for (int i = 0; i < MAX_AUDIO_CHANNELS; ++i)
		if (std::isfinite(peak[i]))
			top = std::max(top, peak[i]);
	float cur = self->peakDb_.load();
	while (top > cur && !self->peakDb_.compare_exchange_weak(cur, top)) {
	}
}

void MicMeter::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	constexpr int kSegments = 10;
	const qreal gap = 3.0;
	const qreal w = (width() - gap * (kSegments - 1)) / kSegments;
	const qreal h = 14.0;
	const qreal top = (height() - h) / 2.0;
	// -60 dB .. 0 dB over ten segments
	const int lit = std::clamp(int(std::ceil((shownDb_ + 60.0f) / 6.0f)), 0, kSegments);
	for (int i = 0; i < kSegments; ++i) {
		QColor c = off_;
		if (i < lit)
			c = i < 6 ? ok_ : (i < 8 ? warn_ : bad_);
		p.setPen(Qt::NoPen);
		p.setBrush(c);
		p.drawRoundedRect(QRectF(i * (w + gap), top, w, h), 2.0, 2.0);
	}
}

} // namespace blufox

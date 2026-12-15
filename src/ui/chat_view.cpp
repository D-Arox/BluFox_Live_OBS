// SPDX-License-Identifier: GPL-2.0-or-later
#include "chat_view.hpp"
#include "i18n.hpp"

#include "../core/contrast.hpp"
#include "../net/blufox_api.hpp"

#include <QScrollBar>
#include <QUrl>
#include <QVBoxLayout>

namespace blufox {

namespace {

constexpr const char *kIconScheme = "blufox-chat";

Rgb toRgb(const QColor &c)
{
	return Rgb{static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue())};
}

QString platformName(ChatPlatform p)
{
	return p == ChatPlatform::YouTube ? QStringLiteral("YouTube") : QStringLiteral("Twitch");
}

QString platformKey(ChatPlatform p)
{
	return p == ChatPlatform::YouTube ? QStringLiteral("youtube") : QStringLiteral("twitch");
}

} // namespace

ChatBrowser::ChatBrowser(QWidget *parent) : QTextBrowser(parent)
{
	setOpenLinks(false);
	setOpenExternalLinks(false);
	setReadOnly(true);
	setUndoRedoEnabled(false);
}

QVariant ChatBrowser::loadResource(int type, const QUrl &name)
{
	if (type != QTextDocument::ImageResource || name.scheme() != QLatin1String(kIconScheme))
		return QVariant(); // nothing else is ever loaded
	const QString which = name.path();
	const Platform p = which == QLatin1String("youtube") ? Platform::YouTube : Platform::Twitch;
	const qreal ratio = devicePixelRatioF();
	QPixmap pixmap = platformIcon(p).pixmap(QSize(14, 14) * ratio);
	pixmap.setDevicePixelRatio(ratio);
	return pixmap.toImage();
}

ChatView::ChatView(QWidget *parent) : QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);

	status_ = new QLabel(this);
	status_->setWordWrap(true);
	status_->setTextFormat(Qt::PlainText);
	status_->hide();
	layout->addWidget(status_);

	view_ = new ChatBrowser(this);
	view_->setMinimumHeight(160);
	view_->setMaximumHeight(320);
	view_->setFocusPolicy(Qt::StrongFocus);
	describe(view_, T("Chat.Name"), T("Chat.Tip"));
	layout->addWidget(view_);

	note_ = new QLabel(T("Chat.DockOnly"), this);
	note_->setWordWrap(true);
	note_->setTextFormat(Qt::PlainText);
	layout->addWidget(note_);

	connect(&BluFoxApi::instance(), &BluFoxApi::chatUpdated, this, &ChatView::refresh);
	refresh();
}

void ChatView::applyTheme(const ThemeColors &c)
{
	colors_ = c;
	makeMuted(note_, c);
	makeMuted(status_, c);
	refresh();
}

void ChatView::refresh()
{
	if (!colors_.ember.isValid())
		colors_ = themeColors(palette());
	const BluFoxApi &api = BluFoxApi::instance();
	const auto &lines = api.chat().lines();

	QString status;
	switch (api.chatState()) {
	case ChatState::NeedsReconnect:
		status = T("Chat.NeedsReconnect");
		break;
	case ChatState::NotAllowed:
		status = T("Chat.NotAllowed");
		break;
	case ChatState::Unreachable:
		status = T("Chat.Unreachable");
		break;
	case ChatState::Loading:
		status = T("Chat.Loading");
		break;
	case ChatState::Ok:
		if (!api.chatBotOn())
			status = T("Chat.BotOff");
		else if (lines.empty())
			status = T("Chat.Empty");
		break;
	case ChatState::Off:
		break;
	}
	status_->setText(status);
	status_->setVisible(!status.isEmpty());
	view_->setVisible(api.chatState() != ChatState::NeedsReconnect && api.chatState() != ChatState::NotAllowed);

	// Names in the chatter's colour, made readable on this theme; everything
	// the chat sent is escaped, so it is shown as text and never as markup.
	const QColor base = view_->palette().color(QPalette::Base);
	const Rgb bg = toRgb(base);
	QString html;
	html.reserve(static_cast<qsizetype>(lines.size()) * 160);
	for (const ChatLine &l : lines) {
		const QString name = QString::fromStdString(l.name).toHtmlEscaped();
		const QString text = QString::fromStdString(l.text).toHtmlEscaped();
		QColor nameColor = colors_.text;
		if (!l.color.empty()) {
			const QColor wanted(QString::fromStdString(l.color));
			if (wanted.isValid()) {
				const Rgb fixed = ensureContrast(toRgb(wanted), bg);
				nameColor = QColor(fixed.r, fixed.g, fixed.b);
			}
		}
		const QString icon =
			QStringLiteral("<img src=\"%1:%2\" width=\"14\" height=\"14\" alt=\"%3\">")
				.arg(QLatin1String(kIconScheme), platformKey(l.platform), platformName(l.platform));
		const QString textColor = l.bot ? colors_.muted.name() : colors_.text.name();
		html += QStringLiteral(
				"<p style=\"margin:0 0 3px 0;\">%1 <span style=\"color:%2;font-weight:600;\">%3</span>"
				"<span style=\"color:%4;\">: %5</span></p>")
				.arg(icon, nameColor.name(), name, textColor, text);
	}

	QScrollBar *bar = view_->verticalScrollBar();
	const bool atBottom = bar->value() >= bar->maximum() - 4;
	const int keep = bar->value();
	view_->setHtml(html);
	bar->setValue(atBottom ? bar->maximum() : keep);
	view_->setAccessibleDescription(lines.empty() ? status : T("Chat.Count").arg(static_cast<int>(lines.size())));
}

} // namespace blufox

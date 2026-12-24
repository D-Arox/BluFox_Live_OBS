// SPDX-License-Identifier: GPL-2.0-or-later
#include "chat_view.hpp"
#include "i18n.hpp"

#include "../core/contrast.hpp"
#include "../net/blufox_api.hpp"

#include <QMenu>
#include <QResizeEvent>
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

std::string lineKey(const ChatLine &l)
{
	return (l.platform == ChatPlatform::YouTube ? "y:" : "t:") + l.id;
}

} // namespace

ChatBrowser::ChatBrowser(QWidget *parent) : QTextBrowser(parent)
{
	setOpenLinks(false);
	setOpenExternalLinks(false);
	setReadOnly(true);
	setUndoRedoEnabled(false);
	setFrameShape(QFrame::NoFrame);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

QVariant ChatBrowser::loadResource(int type, const QUrl &name)
{
	if (type != QTextDocument::ImageResource || name.scheme() != QLatin1String(kIconScheme))
		return QVariant(); // nothing else is ever loaded
	const QString which = name.path();
	const Platform p = which == QLatin1String("youtube") ? Platform::YouTube : Platform::Twitch;
	return platformTile(p, 18, devicePixelRatioF()).toImage();
}

ChatPanel::ChatPanel(Mode mode, QWidget *parent) : QWidget(parent), mode_(mode)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	note_ = makeLabel(T("Chat.OnlyYou"), "chatNote", this, true);
	layout->addWidget(note_);

	head_ = new QFrame(this);
	head_->setObjectName(QStringLiteral("chatHead"));
	head_->setMinimumHeight(44);
	auto *headRow = new QHBoxLayout(head_);
	headRow->setContentsMargins(16, 0, 8, 0);
	headTitle_ = makeLabel(T("Chat.Title"), "chatHeadTitle", head_);
	headNote_ = makeLabel(T("Chat.OnlyYouShort"), "chatHeadNote", head_);
	options_ = new QToolButton(head_);
	options_->setObjectName(QStringLiteral("more"));
	options_->setPopupMode(QToolButton::InstantPopup);
	options_->setFocusPolicy(Qt::StrongFocus);
	describe(options_, T("Chat.Options"));
	auto *menu = new QMenu(options_);
	QAction *back = menu->addAction(T("Chat.ShowInDock"));
	connect(back, &QAction::triggered, this, &ChatPanel::showInMainDock);
	options_->setMenu(menu);
	headRow->addWidget(headTitle_);
	headRow->addStretch(1);
	headRow->addWidget(headNote_);
	headRow->addWidget(options_);
	layout->addWidget(head_);

	stack_ = new QStackedWidget(this);
	layout->addWidget(stack_, 1);

	// Not connected: says what it would show and what it needs.
	signedOut_ = new QWidget(stack_);
	auto *so = new QVBoxLayout(signedOut_);
	so->setContentsMargins(20, 28, 20, 32);
	so->setSpacing(12);
	signedOutFox_ = new QLabel(signedOut_);
	signedOutFox_->setFixedSize(44, 44);
	so->addWidget(signedOutFox_);
	so->addWidget(makeLabel(T("Chat.SignedOut.Title"), "emptyTitleLarge", signedOut_, true));
	so->addWidget(makeLabel(T("Chat.SignedOut.Text"), "emptyText", signedOut_, true));
	connect_ = makeButton(T("Dock.Connect"), "secondary", 40, signedOut_);
	connect(connect_, &QPushButton::clicked, this, &ChatPanel::connectRequested);
	auto *connectRow = new QHBoxLayout();
	connectRow->addWidget(connect_);
	connectRow->addStretch(1);
	so->addLayout(connectRow);
	so->addStretch(1);
	stack_->addWidget(signedOut_);

	// Connected, quiet (or a state such as "BluFox isn't answering").
	empty_ = new QWidget(stack_);
	auto *em = new QVBoxLayout(empty_);
	em->setContentsMargins(20, 36, 20, 40);
	em->setSpacing(8);
	emptyTitle_ = makeLabel(T("Chat.Empty.Title"), "emptyTitle", empty_, true);
	emptyText_ = makeLabel(T("Chat.Empty.Text"), "emptyText", empty_, true);
	em->addWidget(emptyTitle_);
	em->addWidget(emptyText_);
	em->addStretch(1);
	stack_->addWidget(empty_);

	listHost_ = new QWidget(stack_);
	auto *lh = new QVBoxLayout(listHost_);
	lh->setContentsMargins(0, 6, 0, 0);
	view_ = new ChatBrowser(listHost_);
	view_->setObjectName(QStringLiteral("chatList"));
	view_->setFocusPolicy(Qt::StrongFocus);
	describe(view_, T("Chat.Name"), T("Chat.Tip"));
	lh->addWidget(view_);
	stack_->addWidget(listHost_);

	// New messages never yank the list while it is scrolled up; this says
	// how many and jumps down.
	pill_ = makeButton(QString(), "secondary", 36, listHost_);
	pill_->setObjectName(QStringLiteral("newPill"));
	pill_->setProperty("kind", QVariant());
	pill_->hide();
	connect(pill_, &QPushButton::clicked, this, [this] {
		QScrollBar *bar = view_->verticalScrollBar();
		bar->setValue(bar->maximum());
		newBelow_ = 0;
		pill_->hide();
	});
	connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int v) {
		if (v >= view_->verticalScrollBar()->maximum() - 4) {
			newBelow_ = 0;
			pill_->hide();
		}
	});

	connect(&BluFoxApi::instance(), &BluFoxApi::chatUpdated, this, &ChatPanel::refresh);
	connect(&BluFoxApi::instance(), &BluFoxApi::signedInChanged, this, &ChatPanel::refresh);
	setMode(mode);
}

void ChatPanel::setMode(Mode mode)
{
	mode_ = mode;
	note_->setVisible(mode == Mode::Tab);
	head_->setVisible(mode != Mode::Tab);
	headTitle_->setVisible(mode == Mode::Column);
	headNote_->setText(mode == Mode::Dock ? T("Chat.OnlyYouChat") : T("Chat.OnlyYouShort"));
	options_->setVisible(mode == Mode::Dock);
	refresh();
}

void ChatPanel::applyTheme(const ThemeColors &c)
{
	colors_ = c;
	const qreal dpr = devicePixelRatioF();
	signedOutFox_->setPixmap(foxMark(44, dpr));
	options_->setIcon(lineIconSet(QStringLiteral("dots"), c.text2));
	options_->setIconSize(QSize(20, 20));
	options_->menu()->setStyleSheet(menuStyleSheet(c));
	pill_->setIcon(lineIconSet(QStringLiteral("chevd"), c.text));
	lastRendered_.clear();
	refresh();
}

void ChatPanel::showEvent(QShowEvent *e)
{
	QWidget::showEvent(e);
	markRead();
}

void ChatPanel::resizeEvent(QResizeEvent *e)
{
	QWidget::resizeEvent(e);
	placePill();
}

void ChatPanel::placePill()
{
	const QSize s = pill_->sizeHint();
	pill_->setGeometry((listHost_->width() - s.width()) / 2, listHost_->height() - s.height() - 14, s.width(),
			   s.height());
	pill_->raise();
}

void ChatPanel::markRead()
{
	const auto &lines = BluFoxApi::instance().chat().lines();
	if (!lines.empty())
		lastSeen_ = lineKey(lines.back());
	if (unread_ != 0) {
		unread_ = 0;
		emit unreadChanged(0);
	}
}

void ChatPanel::countUnread()
{
	const auto &lines = BluFoxApi::instance().chat().lines();
	if (isVisible()) {
		markRead();
		return;
	}
	int n = 0;
	for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
		if (lineKey(*it) == lastSeen_)
			break;
		if (!it->deleted)
			++n;
	}
	if (n != unread_) {
		unread_ = n;
		emit unreadChanged(n);
	}
}

void ChatPanel::setFilter(Filter f)
{
	if (filter_ == f)
		return;
	filter_ = f;
	lastRendered_.clear();
	refresh();
}

void ChatPanel::refresh()
{
	if (!colors_.ember.isValid())
		return;
	const BluFoxApi &api = BluFoxApi::instance();
	if (!api.isSignedIn()) {
		stack_->setCurrentWidget(signedOut_);
		note_->setVisible(false);
		head_->setVisible(mode_ == Mode::Column);
		return;
	}
	note_->setVisible(mode_ == Mode::Tab);
	head_->setVisible(mode_ != Mode::Tab);

	const auto &lines = api.chat().lines();
	QString title, text;
	switch (api.chatState()) {
	case ChatState::NeedsReconnect:
		title = T("Chat.NeedsReconnect");
		break;
	case ChatState::NotAllowed:
		title = T("Chat.NotAllowed");
		break;
	case ChatState::Unreachable:
		if (lines.empty())
			title = T("Chat.Unreachable");
		break;
	case ChatState::Loading:
	case ChatState::Off:
		if (lines.empty())
			title = T("Chat.Loading");
		break;
	case ChatState::Ok:
		if (!api.chatBotOn() && lines.empty()) {
			title = T("Chat.Empty.Title");
			text = T("Chat.BotOff");
		} else if (lines.empty()) {
			title = T("Chat.Empty.Title");
			text = T("Chat.Empty.Text");
		}
		break;
	}
	if (!title.isEmpty()) {
		emptyTitle_->setText(title);
		emptyText_->setText(text);
		emptyText_->setVisible(!text.isEmpty());
		stack_->setCurrentWidget(empty_);
		countUnread();
		return;
	}
	stack_->setCurrentWidget(listHost_);

	const std::string newest = lines.empty() ? std::string() : lineKey(lines.back());
	// Names in the chatter's colour, made readable here; everything the chat
	// sent is escaped, so it is shown as text and never as markup.
	const Rgb bg = toRgb(colors_.background);
	QString html;
	html.reserve(static_cast<qsizetype>(lines.size()) * 220);
	html += QStringLiteral("<div style=\"font-size:14px;\">");
	for (const ChatLine &l : lines) {
		if ((filter_ == Filter::Twitch && l.platform != ChatPlatform::Twitch) ||
		    (filter_ == Filter::YouTube && l.platform != ChatPlatform::YouTube))
			continue;
		if (l.deleted) {
			html += QStringLiteral(
					"<p style=\"margin:7px 14px 7px 41px; color:%1; font-style:italic;\">%2</p>")
					.arg(colors_.text3.name(), T("Chat.Deleted").toHtmlEscaped());
			continue;
		}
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
		const QString textColor = l.bot ? colors_.text2.name() : colors_.text.name();
		html += QStringLiteral(
				"<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\" style=\"margin:0 14px 0 14px;\">"
				"<tr><td width=\"27\" valign=\"top\" style=\"padding-top:9px;\">"
				"<img src=\"%1:%2\" width=\"18\" height=\"18\" alt=\"%3\"></td>"
				"<td valign=\"top\" style=\"padding:7px 0 7px 0; line-height:145%;\">"
				"<span style=\"color:%4; font-weight:700;\">%5</span> "
				"<span style=\"color:%6;\">%7</span></td></tr></table>")
				.arg(QLatin1String(kIconScheme), platformKey(l.platform), platformName(l.platform),
				     nameColor.name(), name, textColor, text);
	}
	html += QStringLiteral("</div>");

	QScrollBar *bar = view_->verticalScrollBar();
	const bool atBottom = bar->value() >= bar->maximum() - 4;
	const int keep = bar->value();
	int added = 0;
	if (!lastRendered_.empty()) {
		for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
			if (lineKey(*it) == lastRendered_)
				break;
			++added;
		}
	}
	view_->setHtml(html);
	if (atBottom) {
		bar->setValue(bar->maximum());
	} else {
		bar->setValue(keep);
		newBelow_ += added;
		if (newBelow_ > 0) {
			pill_->setText(newBelow_ == 1 ? T("Chat.NewOne") : T("Chat.NewMany").arg(newBelow_));
			pill_->setAccessibleName(pill_->text());
			pill_->show();
			placePill();
		}
	}
	lastRendered_ = newest;
	view_->setAccessibleDescription(T("Chat.Count").arg(static_cast<int>(lines.size())));
	countUnread();
}

} // namespace blufox

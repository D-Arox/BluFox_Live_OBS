// SPDX-License-Identifier: GPL-2.0-or-later
#include "chat_view.hpp"
#include "dock_widgets.hpp"
#include "i18n.hpp"

#include "../core/brand.hpp"
#include "../core/contrast.hpp"
#include "../net/blufox_api.hpp"
#include "../net/dock_routes.hpp"

#include <QAbstractTextDocumentLayout>
#include <QContextMenuEvent>
#include <QMenu>
#include <QTextBlock>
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

constexpr const char *kMessageScheme = "msg:";

QString messageIdOf(const QString &href)
{
	if (!href.startsWith(QLatin1String(kMessageScheme)))
		return QString();
	const QString id = href.mid(4);
	return isChatMessageId(id) ? id : QString();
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
	// Hovering a line shows its moderation buttons.
	viewport()->setMouseTracking(true);
}

QVariant ChatBrowser::loadResource(int type, const QUrl &name)
{
	if (type != QTextDocument::ImageResource || name.scheme() != QLatin1String(kIconScheme))
		return QVariant(); // nothing else is ever loaded
	const QString which = name.path();
	const Platform p = which == QLatin1String("youtube") ? Platform::YouTube : Platform::Twitch;
	return platformTile(p, 18, devicePixelRatioF()).toImage();
}

QString ChatBrowser::messageAt(const QPoint &viewportPos, QRect *lineRect) const
{
	// The whole line counts, not only its letters: the anchor of the block
	// nearest to the pointer, when the pointer is within that line.
	const QPointF docPos(viewportPos.x() + horizontalScrollBar()->value(),
			     viewportPos.y() + verticalScrollBar()->value());
	const int pos = document()->documentLayout()->hitTest(docPos, Qt::FuzzyHit);
	if (pos < 0)
		return QString();
	const QTextBlock block = document()->findBlock(pos);
	if (!block.isValid())
		return QString();
	QString id;
	for (QTextBlock::iterator it = block.begin(); !it.atEnd() && id.isEmpty(); ++it)
		id = messageIdOf(it.fragment().charFormat().anchorHref());
	if (id.isEmpty())
		return QString();
	QTextCursor start(block);
	QTextCursor end(block);
	end.movePosition(QTextCursor::EndOfBlock);
	// The line's padding (7 px above and below) belongs to it.
	const int top = cursorRect(start).top() - 8;
	const int bottom = cursorRect(end).bottom() + 8;
	if (viewportPos.y() < top || viewportPos.y() > bottom)
		return QString();
	if (lineRect)
		*lineRect = QRect(0, top, viewport()->width(), bottom - top);
	return id;
}

void ChatBrowser::mouseMoveEvent(QMouseEvent *e)
{
	QTextBrowser::mouseMoveEvent(e);
	QRect rect;
	const QString id = messageAt(e->position().toPoint(), &rect);
	// Lines are not links to follow: no pointing hand.
	viewport()->setCursor(Qt::ArrowCursor);
	emit lineHovered(id, rect);
}

void ChatBrowser::leaveEvent(QEvent *e)
{
	QTextBrowser::leaveEvent(e);
	emit lineHovered(QString(), QRect());
}

void ChatBrowser::contextMenuEvent(QContextMenuEvent *e)
{
	QString id;
	QPoint at = e->globalPos();
	if (e->reason() == QContextMenuEvent::Keyboard) {
		// A line reached with Tab: the text cursor is on its anchor.
		id = messageIdOf(textCursor().charFormat().anchorHref());
		at = viewport()->mapToGlobal(cursorRect().bottomLeft());
	} else {
		id = messageAt(e->pos(), nullptr);
	}
	if (id.isEmpty()) {
		QTextBrowser::contextMenuEvent(e);
		return;
	}
	emit lineMenu(id, at);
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
	so->setContentsMargins(16, 24, 16, 24);
	so->setSpacing(6);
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
	em->setContentsMargins(16, 20, 16, 20);
	em->setSpacing(3);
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

	// Delete / Time out / Ban, over the line the pointer is on (moderation only).
	modBar_ = new QFrame(listHost_);
	modBar_->setObjectName(QStringLiteral("modBar"));
	auto *mb = new QHBoxLayout(modBar_);
	mb->setContentsMargins(3, 3, 3, 3);
	mb->setSpacing(2);
	const std::pair<const char *, const char *> mods[] = {{"trash", "ChatWindow.Delete"},
							      {"clock", "ChatWindow.Timeout"},
							      {"lock", "ChatWindow.Ban"}};
	for (int i = 0; i < 3; ++i) {
		QToolButton *b = makeIconButton(QString::fromLatin1(mods[i].first), T(mods[i].second), modBar_, 26);
		b->setProperty("modAction", i);
		connect(b, &QToolButton::clicked, this, [this, i] {
			if (!modId_.isEmpty())
				emit moderateRequested(modId_, i, namesById_.value(modId_));
			hideModBar();
		});
		mb->addWidget(b);
	}
	modBar_->hide();
	modHide_.setSingleShot(true);
	modHide_.setInterval(300);
	connect(&modHide_, &QTimer::timeout, this, [this] {
		if (modBar_->underMouse()) {
			modHide_.start();
		} else {
			hideModBar();
		}
	});
	connect(view_, &ChatBrowser::lineHovered, this, &ChatPanel::showModBar);
	connect(view_, &ChatBrowser::lineMenu, this, &ChatPanel::showModMenu);
	connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
		if (!rendering_)
			hideModBar();
	});

	connect(&BluFoxApi::instance(), &BluFoxApi::chatUpdated, this, &ChatPanel::refresh);
	connect(&BluFoxApi::instance(), &BluFoxApi::signedInChanged, this, &ChatPanel::refresh);
	setMode(mode);
}

void ChatPanel::hideModBar()
{
	modBar_->hide();
}

void ChatPanel::setModeration(bool on)
{
	if (moderation_ == on)
		return;
	moderation_ = on;
	hideModBar();
	lastRendered_.clear();
	lastHtml_.clear();
	refresh();
}

void ChatPanel::showModBar(const QString &messageId, const QRect &lineRect)
{
	if (!moderation_ || messageId.isEmpty()) {
		if (modBar_->isVisible())
			modHide_.start();
		return;
	}
	modHide_.stop();
	modId_ = messageId;
	const QString name = namesById_.value(messageId);
	for (QToolButton *b : modBar_->findChildren<QToolButton *>()) {
		const int i = b->property("modAction").toInt();
		const char *key = i == 0 ? "ChatWindow.DeleteFrom"
					 : (i == 1 ? "ChatWindow.TimeoutName" : "ChatWindow.BanName");
		b->setAccessibleName(T(key).arg(name));
		b->setToolTip(b->accessibleName());
	}
	modBar_->adjustSize();
	const QPoint top = view_->viewport()->mapTo(listHost_, lineRect.topLeft());
	const int y = qBound(0, top.y() + (lineRect.height() - modBar_->height()) / 2,
			     qMax(0, listHost_->height() - modBar_->height()));
	modBar_->move(listHost_->width() - modBar_->width() - 22, y);
	modBar_->raise();
	modBar_->show();
}

void ChatPanel::showModMenu(const QString &messageId, const QPoint &globalPos)
{
	if (!moderation_)
		return;
	const QString name = namesById_.value(messageId);
	QMenu menu(this);
	menu.setStyleSheet(menuStyleSheet(colors_));
	QAction *del = menu.addAction(lineIconSet(QStringLiteral("trash"), colors_.text2),
				      T("ChatWindow.DeleteFrom").arg(name));
	QAction *timeout = menu.addAction(lineIconSet(QStringLiteral("clock"), colors_.text2),
					  T("ChatWindow.TimeoutName").arg(name));
	menu.addSeparator();
	QAction *ban =
		menu.addAction(lineIconSet(QStringLiteral("lock"), colors_.bad), T("ChatWindow.BanName").arg(name));
	QAction *picked = menu.exec(globalPos);
	if (picked == del)
		emit moderateRequested(messageId, 0, name);
	else if (picked == timeout)
		emit moderateRequested(messageId, 1, name);
	else if (picked == ban)
		emit moderateRequested(messageId, 2, name);
}

void ChatPanel::setMode(Mode mode)
{
	mode_ = mode;
	note_->setVisible(mode == Mode::Tab);
	head_->setVisible(mode != Mode::Tab);
	// In the wide dock the section head above says "Chat" already: the card
	// keeps only the quiet note, as on the board.
	headTitle_->setVisible(false);
	head_->setMinimumHeight(mode == Mode::Column ? 0 : 44);
	head_->layout()->setContentsMargins(mode == Mode::Column ? 12 : 16, mode == Mode::Column ? 8 : 0,
					    mode == Mode::Column ? 12 : 8, mode == Mode::Column ? 6 : 0);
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
	for (QToolButton *b : modBar_->findChildren<QToolButton *>()) {
		const int i = b->property("modAction").toInt();
		setIconButtonIcon(b,
				  i == 0 ? QStringLiteral("trash")
					 : (i == 1 ? QStringLiteral("clock") : QStringLiteral("lock")),
				  i == 2 ? c.bad : c.text2, 15);
	}
	lastRendered_.clear();
	lastHtml_.clear();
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
	lastHtml_.clear();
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
	// The boards' chat: 13 px lines, names in their colour, the message a
	// little softer than other text.
	html += QStringLiteral("<div style=\"font-size:13px;\">");
	namesById_.clear();
	for (const ChatLine &l : lines) {
		if ((filter_ == Filter::Twitch && l.platform != ChatPlatform::Twitch) ||
		    (filter_ == Filter::YouTube && l.platform != ChatPlatform::YouTube))
			continue;
		if (l.deleted) {
			html += QStringLiteral(
					"<p style=\"margin:3px 12px 3px 34px; color:%1; font-style:italic;\">%2</p>")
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
		const QString textColor =
			l.bot ? colors_.text2.name()
			      : (colors_.brand
					 ? QColor(brand::kChatText.r, brand::kChatText.g, brand::kChatText.b).name()
					 : colors_.text.name());
		// Twitch lines can be moderated from the chat window: the line is an
		// anchor that names its message (never followed, only hovered).
		const QString id = QString::fromStdString(l.id);
		const bool moderatable = moderation_ && l.platform == ChatPlatform::Twitch && !l.bot &&
					 isChatMessageId(id);
		if (moderatable)
			namesById_.insert(id, QString::fromStdString(l.name));
		const QString open = moderatable ? QStringLiteral("<a href=\"%1%2\" style=\"text-decoration:none;\">")
							   .arg(QLatin1String(kMessageScheme), id)
						 : QString();
		const QString close = moderatable ? QStringLiteral("</a>") : QString();
		html += QStringLiteral(
				"<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\" style=\"margin:0 12px 0 12px;\">"
				"<tr><td width=\"22\" valign=\"top\" style=\"padding-top:4px;\">"
				"<img src=\"%1:%2\" width=\"14\" height=\"14\" alt=\"%3\"></td>"
				"<td valign=\"top\" style=\"padding:2px 0 2px 0; line-height:135%;\">%8"
				"<span style=\"color:%4; font-weight:700;\">%5</span> "
				"<span style=\"color:%6;\">%7</span>%9</td></tr></table>")
				.arg(QLatin1String(kIconScheme), platformKey(l.platform), platformName(l.platform),
				     nameColor.name(), name, textColor, text, open, close);
	}
	html += QStringLiteral("</div>");
	// Nothing new: keep the list as it is (the pointer's moderation buttons
	// and a line reached with Tab stay where they are).
	if (html == lastHtml_) {
		countUnread();
		return;
	}
	lastHtml_ = html;
	hideModBar();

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
	rendering_ = true;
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
	rendering_ = false;
	lastRendered_ = newest;
	view_->setAccessibleDescription(T("Chat.Count").arg(static_cast<int>(lines.size())));
	countUnread();
}

} // namespace blufox

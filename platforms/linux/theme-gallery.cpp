// SPDX-License-Identifier: GPL-3.0-only
#include "theme-gallery.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCache>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

namespace wanxiang::settings {
namespace {

// Use the real candidate renderer. Only the underlined editor text belongs
// to the application, so it is drawn separately in the inline preview.
QPixmap renderSample(const Preview &preview, qreal scale) {
    auto model = panel::preview(preview.style);
    if (preview.compact) model.aux.clear();
    const auto code = preview.commitPreview ? QStringLiteral("段") : QString::fromStdString(model.code);
    QFont font(QString::fromStdString(preview.style.family.empty() ?
        panel::defaultFontFamily() : preview.style.family));
    font.setPixelSize(std::clamp(preview.style.font, panel::MinFontSize, panel::MaxFontSize));
    const int advance = preview.embedded ? QFontMetrics(font).horizontalAdvance(code) + 8 : 0;
    if (preview.embedded) model.code.clear();
    auto frame = panel::render(model, 960, scale, advance);
    if (!frame.image) return {};
    auto *s = frame.image.get();
    QImage image(cairo_image_surface_get_data(s), cairo_image_surface_get_width(s),
                 cairo_image_surface_get_height(s), cairo_image_surface_get_stride(s),
                 QImage::Format_ARGB32_Premultiplied);
    auto sample = QPixmap::fromImage(image.copy());
    sample.setDevicePixelRatio(scale);
    if (!preview.embedded) return sample;
    const int top = frame.strip.h ? 0 : frame.bandHeight;
    QPixmap result(sample.width(), sample.height() + qRound(top * scale));
    result.setDevicePixelRatio(scale);
    result.fill(Qt::transparent);
    QPainter p(&result);
    p.drawPixmap(0, top, sample);
    p.setFont(font);
    p.setPen(QApplication::palette().color(QPalette::Text));
    const auto height = frame.bandHeight;
    p.drawText(QRect(4, 0, advance, height), Qt::AlignLeft | Qt::AlignVCenter, code);
    p.drawLine(4, height - 2, advance - 3, height - 2);
    return result;
}

void drawSample(QPainter &p, const QRect &box, const QPixmap &image) {
    if (image.isNull() || box.isEmpty()) return;
    auto size = QSizeF(image.size()) / image.devicePixelRatio();
    if (size.width() > box.width() || size.height() > box.height())
        size.scale(box.size(), Qt::KeepAspectRatio);
    const auto origin = QPointF(box.x() + qRound((box.width() - size.width()) / 2),
                                box.y() + qRound((box.height() - size.height()) / 2));
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawPixmap(QRectF(origin, size), image, QRectF(image.rect()));
}

constexpr int Key = Qt::UserRole;
constexpr int Theme = Qt::UserRole + 1;
} // namespace

Preview Preview::fromConfig(const QVariantMap &values) {
    Preview preview;
    auto &s = preview.style;
    s.theme = std::max(0, panel::themeIndex(values.value("panel_theme").toString().toStdString()));
    s.family = values.value("panel_font").toString().toStdString();
    s.font = values.value("panel_font_size", panel::DefaultFontSize).toInt();
    s.vertical = values.value("panel_vertical").toBool();
    s.showPaging = values.value("show_paging", false).toBool();
    s.showEmojiButton = values.value("show_emoji_button", true).toBool();
    s.tail = values.value("auxiliary_alignment").toString() == "end";
    preview.compact = values.value("panel_mode").toString() == "compact";
    const auto mode = values.value("PreeditMode").toString();
    preview.embedded = !mode.isEmpty() && mode != "Do not show";
    preview.commitPreview = mode == "Commit preview";
    return preview;
}

PanelSample::PanelSample() {
    setAccessibleName(tr("候选窗预览"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void PanelSample::showPreview(const Preview &preview) {
    image_ = renderSample(preview, std::clamp(devicePixelRatioF(), 1., 4.));
    update();
}

void PanelSample::showSystem() {
    image_ = {};
    update();
}

void PanelSample::paintEvent(QPaintEvent *) {
    QPainter p(this);
    if (image_.isNull()) {
        p.drawText(rect(), Qt::AlignCenter, tr("外观和排列由 Fcitx5 或当前应用控制。"));
        return;
    }
    drawSample(p, rect().adjusted(6, 2, -6, -2), image_);
}

// QListView requests paint only for exposed items. Cache rendered samples,
// not the card or selection, so scrolling and changing focus stay cheap.
class ThemeGrid final : public QListWidget {
    class Cards final : public QStyledItemDelegate {
    public:
        explicit Cards(ThemeGrid *grid) : QStyledItemDelegate(grid), grid_(grid) {}
        QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override {
            return grid_->gridSize();
        }
        void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
            const auto box = option.rect.adjusted(5, 5, -5, -5);
            const auto palette = grid_->window()->palette();
            const bool chosen = option.state & QStyle::State_Selected;
            const bool hover = option.state & QStyle::State_MouseOver;
            const bool focus = option.state & QStyle::State_HasFocus;
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            auto outline = palette.mid().color();
            if (!hover) outline.setAlpha(84);
            if (chosen || focus) outline = palette.highlight().color();
            p->setPen(QPen(outline, chosen ? 2 : 1));
            p->setBrush(palette.base());
            p->drawRoundedRect(box, 11, 11);
            const int id = index.data(Theme).toInt();
            const bool shortRow = box.height() < 92 && box.width() > 322;
            const auto labelWidth = std::min(174, box.width() * 2 / 5);
            const auto sample = shortRow ? box.adjusted(10, 4, -labelWidth, -4)
                                         : box.adjusted(12, 9, -12, -34);
            drawSample(*p, sample, grid_->thumbnail(id));
            auto caption = shortRow ? box.adjusted(box.width() - labelWidth + 6, 0, -36, 0)
                                    : box.adjusted(14, box.height() - 32, -36, -5);
            p->setPen(palette.text().color());
            p->drawText(caption, Qt::AlignLeft | Qt::AlignVCenter,
                        p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, caption.width()));
            if (chosen) {
                const QPointF center(box.right() - 21, caption.center().y());
                p->setPen(Qt::NoPen);
                p->setBrush(palette.highlight());
                p->drawEllipse(center, 9, 9);
                p->setPen(QPen(palette.highlightedText(), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                QPainterPath check(center + QPointF(-4, 0));
                check.lineTo(center + QPointF(-1, 3));
                check.lineTo(center + QPointF(4, -3));
                p->drawPath(check);
            }
            p->restore();
        }
    private:
        ThemeGrid *grid_;
    };

public:
    ThemeGrid() {
        setObjectName("themeGrid");
        setAccessibleName(tr("预设主题"));
        setViewMode(QListView::IconMode);
        setMovement(QListView::Static);
        setResizeMode(QListView::Adjust);
        setUniformItemSizes(true);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setMouseTracking(true);
        setFrameShape(QFrame::NoFrame);
        setItemDelegate(new Cards(this));
        setMinimumHeight(80);
    }

    void populate(const QList<ThemeOption> &options, const QVariantMap &values, const std::string &directory) {
        clear();
        previews_.clear();
        base = Preview::fromConfig(values);
        appearances_ = panel::loadPreviewAppearances(directory);
        for (const auto &option : options) {
            const int index = panel::themeIndex(option.key.toStdString());
            if (index < 0) continue;
            auto *item = new QListWidgetItem(option.label, this);
            item->setData(Key, option.key);
            item->setData(Theme, index);
            item->setToolTip(option.label);
        }
        fitColumns();
    }

    Preview preview(int index) const {
        auto result = base;
        result.style.theme = index;
        result.style.appearance = appearances_.at(index);
        return result;
    }
    void revealSelection() {
        // The viewport can lose a column when the scroll bar first appears.
        // Wait for the final item layout before revealing the selected card.
        QTimer::singleShot(0, this, [this] {
            auto *item = currentItem();
            if (item && !item->isHidden()) scrollToItem(item);
        });
    }

    Preview base;

protected:
    void resizeEvent(QResizeEvent *event) override {
        QListWidget::resizeEvent(event);
        fitColumns();
    }

private:
    void fitColumns() {
        // Keep a small gutter. Qt wraps the last tile when the row exactly
        // reaches the viewport edge on some styles / fractional scales.
        const int width = std::max(1, viewport()->width() - 4);
        const int columns = std::clamp(width / (base.style.vertical ? 215 : 277), 1, 4);
        const int height = std::clamp(viewport()->height() - 2, 78, base.style.vertical ? 218 : 129);
        const QSize cell(width / columns, height);
        if (cell != gridSize()) {
            setGridSize(cell);
            revealSelection();
        }
    }

    QPixmap thumbnail(int index) {
        const auto scale = std::clamp(devicePixelRatioF(), 1.5, 4.);
        if (auto *cached = previews_.object(index); cached && cached->devicePixelRatio() == scale)
            return *cached;
        auto sample = renderSample(preview(index), scale);
        previews_.insert(index, new QPixmap(sample), std::max(1, sample.width() * sample.height() / 256));
        return sample;
    }
    QCache<int, QPixmap> previews_{12 * 1024}; // KiB
    std::vector<panel::Appearance> appearances_;
};

ThemeGallery::ThemeGallery(std::function<void(QString)> apply) {
    auto *body = new QVBoxLayout(this);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(8);
    auto *header = new QHBoxLayout;
    name_ = new QLabel;
    name_->setProperty("sectionTitle", true);
    name_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    header->addWidget(name_, 1);
    const auto pair = [&](QPushButton *&first, const QString &a, QPushButton *&second, const QString &b) {
        auto *group = new QButtonGroup(this);
        first = new QPushButton(a);
        second = new QPushButton(b);
        for (auto *button : {first, second}) {
            button->setCheckable(true);
            button->setProperty("settingChoice", true);
            button->setMinimumWidth(53);
            button->setToolTip(tr("仅切换预览，不更改输入设置"));
            group->addButton(button);
            header->addWidget(button);
            connect(button, &QPushButton::clicked, this, &ThemeGallery::updateSample);
        }
    };
    pair(horizontal_, tr("横排"), vertical_, tr("竖排"));
    header->addSpacing(10);
    pair(inline_, tr("嵌入"), separate_, tr("非嵌入"));
    body->addLayout(header);
    auto *card = new QFrame;
    card->setObjectName("themePreviewCard");
    card->setProperty("settingCard", true);
    auto *preview = new QHBoxLayout(card);
    preview->setContentsMargins(6, 3, 6, 3);
    sample_ = new PanelSample;
    preview->addWidget(sample_);
    body->addWidget(card);

    auto *filters = new QHBoxLayout;
    count_ = new QLabel;
    count_->setProperty("sectionTitle", true);
    filters->addWidget(count_, 1);
    search_ = new QLineEdit;
    search_->setPlaceholderText(tr("搜索主题"));
    search_->setAccessibleName(tr("搜索主题"));
    search_->setClearButtonEnabled(true);
    search_->setMaximumWidth(222);
    filters->addWidget(search_);
    body->addLayout(filters);
    grid_ = new ThemeGrid;
    body->addWidget(grid_, 1);
    empty_ = new QLabel;
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setProperty("secondaryText", true);
    body->addWidget(empty_, 1);
    auto *footer = new QHBoxLayout;
    restore_ = new QPushButton(tr("恢复默认"));
    cancel_ = new QPushButton(tr("取消修改"));
    apply_ = new QPushButton(tr("应用"));
    apply_->setProperty("settingsPrimary", true);
    apply_->setObjectName("applyTheme");
    footer->addWidget(restore_);
    footer->addStretch();
    footer->addWidget(cancel_);
    footer->addWidget(apply_);
    body->addLayout(footer);
    connect(search_, &QLineEdit::textChanged, this, &ThemeGallery::filter);
    connect(grid_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
        if (!item) return;
        selected_ = item->data(Key).toString();
        updateSample();
    });
    connect(restore_, &QPushButton::clicked, this, [this] { choose(default_); });
    connect(cancel_, &QPushButton::clicked, this, [this] { choose(saved_); });
    connect(apply_, &QPushButton::clicked, this, [this, apply] { apply(selected_); });
}

void ThemeGallery::load(const QList<ThemeOption> &options, const QVariantMap &values,
                        const QString &defaultKey, const std::string &directory) {
    const auto draft = selected_ != saved_ ? selected_ : QString();
    const QSignalBlocker blocker(grid_);
    grid_->populate(options, values, directory);
    saved_ = values.value("panel_theme", defaultKey).toString();
    default_ = defaultKey;
    (grid_->base.style.vertical ? vertical_ : horizontal_)->setChecked(true);
    (grid_->base.embedded ? inline_ : separate_)->setChecked(true);
    choose(draft.isEmpty() ? saved_ : draft);
}

void ThemeGallery::choose(const QString &key) {
    const QSignalBlocker blocker(grid_);
    if (search_->text().isEmpty()) filter({});
    else search_->clear();
    int row = -1;
    for (int i = 0; i < grid_->count(); ++i) {
        const auto id = grid_->item(i)->data(Key).toString();
        if (id == key) { row = i; break; }
        if (id == saved_) row = i;
    }
    grid_->setCurrentRow(row);
    auto *item = grid_->currentItem();
    selected_ = item ? item->data(Key).toString() : QString();
    updateSample();
    grid_->revealSelection();
}

void ThemeGallery::filter(const QString &text) {
    const QSignalBlocker blocker(grid_);
    const auto needle = text.trimmed();
    int n = 0;
    for (int i = 0; i < grid_->count(); ++i) {
        auto *item = grid_->item(i);
        const bool match = item->text().contains(needle, Qt::CaseInsensitive) ||
                           item->data(Key).toString().contains(needle, Qt::CaseInsensitive);
        item->setHidden(!match);
        if (match) ++n;
    }
    count_->setText(tr("预设主题（%1）").arg(n));
    empty_->setText(grid_->count() ? tr("没有匹配的主题") : tr("没有可用的主题，请检查 Fcitx5 和万象输入法。"));
    grid_->setVisible(n > 0);
    empty_->setVisible(n == 0);
    if (needle.isEmpty()) grid_->revealSelection();
    else grid_->scrollToTop();
}

void ThemeGallery::updateSample() {
    auto *item = grid_->currentItem();
    const bool changed = item && selected_ != saved_;
    apply_->setEnabled(changed);
    cancel_->setEnabled(changed);
    restore_->setEnabled(grid_->count() && !default_.isEmpty() && selected_ != default_);
    name_->setText(item ? item->text() : tr("主题预览"));
    name_->setToolTip(name_->text());
    sample_->parentWidget()->setVisible(item != nullptr);
    if (!item) return;
    // Keep the card grid stable when switching the large preview.
    auto sample = grid_->preview(item->data(Theme).toInt());
    sample.style.vertical = vertical_->isChecked();
    sample.embedded = inline_->isChecked();
    sizeSample();
    sample_->showPreview(sample);
}

void ThemeGallery::sizeSample() {
    const int limit = vertical_->isChecked() ? 228 : 95;
    sample_->parentWidget()->setFixedHeight(std::clamp(height() - 303, 60, limit) + 8);
}

void ThemeGallery::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    sizeSample();
}
} // namespace wanxiang::settings

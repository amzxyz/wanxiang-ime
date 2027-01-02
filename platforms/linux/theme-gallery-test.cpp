// SPDX-License-Identifier: GPL-3.0-only
#include "theme-gallery.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTemporaryDir>
#include <stdexcept>

namespace {
void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}
} // namespace

int main(int argc, char **argv) {
    using namespace wanxiang::settings;
    namespace panel = wanxiang::panel;
    QApplication app(argc, argv);
    const QMap<QString, QString> labels{
#include "wanxiang-theme-labels.inc"
    };
    const char *ids[] = {
#include "wanxiang-theme-ids.inc"
    };
    QList<ThemeOption> options;
    for (const auto &[key, label] : labels.asKeyValueRange()) {
        const auto index = panel::themeIndex(key.toStdString());
        check(index >= 0 && size_t(index) < std::size(ids), "unknown enum key");
        check(panel::themeIndex(ids[index]) == index, "wrong palette");
        options.append({key, label});
    }
    check(size_t(options.size()) == std::size(ids), "missing preset");
    check(panel::themeIndex("unknown-theme") < 0, "unknown theme used a different palette");

    QTemporaryDir dir;
    check(dir.isValid() && QDir(dir.path()).mkdir("build"), "temporary directory");
    QFile yaml(dir.filePath("build/wanxiang_ime.yaml"));
    check(yaml.open(QIODevice::WriteOnly), "theme file");
    yaml.write("style: {color_scheme: capsule_mist}\n"
               "preset_color_schemes:\n"
               "  capsule_mist: {back_color: 0x101010}\n"
               "  wechat: {back_color: 0x202020, style: {layout: {border_width: 3}}}\n");
    yaml.close();
    const auto directory = dir.path().toStdString();
    const auto appearances = panel::loadPreviewAppearances(directory);
    const auto &wechat = appearances.at(panel::themeIndex("wechat"));
    check(wechat.palette && wechat.palette->bg == 0x202020 && wechat.borderWidth == 3,
          "preview did not use the individual deployed theme");
    const auto active = panel::loadAppearance(directory, 0);
    check(active.palette && active.palette->bg == 0x101010, "active theme changed by preview");

    QVariantMap values{{"panel_theme", "mist"}, {"PreeditMode", "Composing text"},
                       {"show_paging", "False"}, {"show_emoji_button", "True"}};
    const auto preview = Preview::fromConfig(values);
    check(preview.embedded && !preview.style.showPaging && preview.style.showEmojiButton,
          "incorrect preview options");
    QStringList writes;
    ThemeGallery gallery([&](const QString &key) { writes.append(key); });
    gallery.resize(760, 520);
    gallery.load(options, values, "morandi", directory);
    gallery.show();
    app.processEvents();
    auto *grid = gallery.findChild<QListWidget *>("themeGrid");
    auto *search = gallery.findChild<QLineEdit *>();
    auto *apply = gallery.findChild<QPushButton *>("applyTheme");
    check(grid && search && apply && grid->count() == options.size(), "missing cards");
    auto selected = [&] { return grid->currentItem()->data(Qt::UserRole).toString(); };
    auto click = [&](const QString &label) {
        for (auto *button : gallery.findChildren<QPushButton *>()) {
            if (button->text() == label) { button->click(); return; }
        }
        throw std::runtime_error("missing button");
    };
    check(selected() == "mist" && !apply->isEnabled(), "wrong initial selection");
    auto *card = gallery.findChild<QFrame *>("themePreviewCard");
    const auto first = grid->visualItemRect(grid->item(0));
    const auto second = grid->visualItemRect(grid->item(1));
    check(first.isValid() && second.top() == first.top() && second.left() > first.right(),
          "a full-width preview row should hold two cards");
    check(card != nullptr, "missing preview");
    const auto height = card->height();
    click("竖排");
    click("非嵌入");
    app.processEvents();
    check(card->height() > height, "vertical preview did not expand");
    check(!apply->isEnabled() && writes.isEmpty(), "preview changed runtime");
    search->setText("微信");
    app.processEvents();
    int matched = 0;
    for (int i = 0; i < grid->count(); ++i) {
        if (grid->isRowHidden(i)) continue;
        grid->setCurrentRow(i);
        ++matched;
    }
    check(matched == 1 && selected() == "wechat", "search or selected key");
    click("取消修改");
    check(selected() == "mist" && search->text().isEmpty() && writes.isEmpty(), "cancel");
    click("恢复默认");
    check(selected() == "morandi" && writes.isEmpty(), "default wrote too early");
    apply->click();
    check(writes == QStringList{"morandi"}, "wrong theme applied");
    values["panel_theme"] = "morandi";
    gallery.load(options, values, "morandi", directory);
    check(!apply->isEnabled(), "applied theme still dirty");
    search->setText("NOT-A-PRESET");
    check(!grid->isVisible(), "no results");
    search->clear();
    gallery.resize(440, 330);
    app.processEvents();
    check(grid->gridSize().width() <= grid->viewport()->width(), "narrow layout clipped");
    gallery.load({}, {}, {}, {});
    check(!grid->isVisible() && !apply->isEnabled(), "unavailable configuration");
}

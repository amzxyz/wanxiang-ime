// SPDX-License-Identifier: GPL-3.0-only
#include "resource-page.h"

#include <QApplication>
#include <QComboBox>
#include <stdexcept>

namespace {
void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

QPushButton *button(QWidget *parent, const QString &text) {
    for (auto *b : parent->findChildren<QPushButton *>())
        if (b->text() == text && b->isVisible()) return b;
    throw std::runtime_error("missing resource action");
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const QJsonObject chinese{{"kind", "DICTIONARY"}, {"scheme", "wanxiang"}, {"title", "万象拼音"},
                              {"symbol", "$shared"}, {"label", "固定词库"}};
    auto phrases = chinese;
    phrases["symbol"] = "$custom_phrase";
    phrases["label"] = "自定义短语";
    auto english = chinese;
    english["scheme"] = "wanxiang_english";
    english["title"] = "英文";
    const QJsonObject aux{{"kind", "AUXILIARY"}, {"scheme", "wanxiang"}, {"title", "万象拼音"},
                          {"symbol", "$aux_code"}, {"label", "辅助码"}};
    const QJsonArray files{
        QJsonObject{{"kind", "DICTIONARY"}, {"file", "used.dict.yaml"}},
        QJsonObject{{"kind", "DICTIONARY"}, {"file", "other.dict.yaml"}},
        QJsonObject{{"kind", "AUXILIARY"}, {"file", "aux.yaml"}}};
    const QJsonObject binding{{"kind", "DICTIONARY"}, {"symbol", "$shared"},
                              {"file", "used.dict.yaml"}, {"enabled", false}};
    const QJsonObject catalog{{"targets", QJsonArray{chinese, phrases, english, aux}},
                              {"bindings", QJsonArray{binding}}, {"assets", files}};
    QList<QJsonObject> sent;
    ResourcePage page([&](const QJsonObject &request) { sent.append(request); });
    page.load(catalog);
    page.show();
    auto fold = [&](const QString &id) {
        QCoreApplication::processEvents();
        auto *menu = page.findChild<QToolButton *>(id);
        if (!menu || !menu->isVisible()) throw std::runtime_error("missing disclosure " + id.toStdString());
        return menu;
    };
    check(page.findChildren<QComboBox *>().isEmpty(), "resource dropdown");
    const auto shared = QStringLiteral("wanxiang/DICTIONARY/$shared");
    auto *category = fold("kind/wanxiang/DICTIONARY");
    check(category->isChecked(), "dictionary category should be open initially");
    category->click();
    check(!page.findChild<QToolButton *>(shared)->isVisible(), "collapsed category is still visible");
    category->click();
    auto *target = fold(shared);
    check(target->accessibleDescription().contains("2 个方案共享"), "shared target count");
    target->click();
    auto *enable = page.findChild<QCheckBox *>();
    check(enable && !enable->isChecked(), "disabled file disappeared");
    enable->click();
    check(!enable->isChecked() && sent.takeLast()["action"] == "enable", "optimistic toggle");
    button(&page, "移除挂载")->click();
    const auto request = sent.takeLast();
    check(request["action"] == "remove" && request["scheme"] == "wanxiang" &&
          request["file"] == "used.dict.yaml", "removing a binding deleted a file");
    fold(shared + "/available")->click();
    button(&page, "挂载")->click();
    auto attach = sent.takeLast();
    check(attach["action"] == "attach" && attach["file"] == "other.dict.yaml" &&
          attach["symbol"] == "$shared", "wrong existing asset");
    page.load(catalog);
    check(fold(shared)->isChecked(), "refresh collapsed the open menu");
    fold(shared)->click();
    fold("wanxiang/AUXILIARY/$aux_code")->click();
    fold("wanxiang/AUXILIARY/$aux_code/available")->click();
    button(&page, "挂载")->click();
    attach = sent.takeLast();
    check(attach["file"] == "aux.yaml" && attach["symbol"] == "$aux_code", "cross-kind attachment");
    fold("library")->click();
    fold("library/DICTIONARY")->click();
    int locked = 0, deletable = 0;
    for (auto *b : page.findChildren<QPushButton *>()) {
        if (b->text() == "删除文件" && b->isVisible()) ++(b->isEnabled() ? deletable : locked);
    }
    check(locked == 1 && deletable == 1, "a disabled binding still owns its file");
    page.load({{"assets", files}, {"bindings", QJsonArray{binding}}});
    check(fold("library")->isChecked() && sent.isEmpty(), "orphaned library inaccessible");
}

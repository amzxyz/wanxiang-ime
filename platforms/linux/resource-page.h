// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QToolButton>
#include <QVBoxLayout>
#include <functional>
#include <utility>

namespace {
class ResourcePage final : public QWidget {
    using Rows = QList<QJsonObject>;
    using Key = QPair<QString, QString>;
    using Populate = std::function<void(QVBoxLayout *)>;

    std::function<void(QJsonObject)> submit;
    QVBoxLayout *stack = new QVBoxLayout(this);
    QSet<QString> expanded;
    QMap<Key, Rows> bindings;
    QMap<Key, int> owners;
    QSet<Key> used;
    QMap<QString, QStringList> assets;
    bool initialized = false;

    static Key group(const QJsonObject &target) {
        return {target["kind"].toString(), target["symbol"].toString()};
    }

    static QString kindLabel(const QString &kind) {
        if (kind == "DICTIONARY") return tr("词库");
        if (kind == "AUXILIARY") return tr("辅助码");
        return tr("复写数据");
    }

    static QLabel *note(const QString &text) {
        auto *label = new QLabel(text);
        label->setTextFormat(Qt::PlainText);
        label->setProperty("secondaryText", true);
        label->setWordWrap(true);
        return label;
    }

    QVBoxLayout *card() {
        auto *frame = new QFrame;
        frame->setProperty("settingCard", true);
        auto *layout = new QVBoxLayout(frame);
        layout->setContentsMargins(12, 8, 12, 8);
        layout->setSpacing(4);
        stack->addWidget(frame);
        return layout;
    }

    // Each disclosure owns its target. No action depends on another row's selection.
    void fold(QVBoxLayout *layout, const QString &id, const QString &title,
              const QString &detail, Populate populate, bool heading = false) {
        auto *button = new QToolButton;
        button->setObjectName(id);
        button->setProperty("resourceHeading", heading);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        button->setText(QString(title).replace("&", "&&"));
        button->setToolTip(title + "  " + detail);
        button->setAccessibleName(title);
        button->setAccessibleDescription(detail);
        button->setCheckable(true);
        button->setChecked(expanded.contains(id));
        auto *row = new QHBoxLayout(button);
        row->setContentsMargins(0, 0, 12, 0);
        row->addStretch();
        auto *badge = note(detail);
        badge->setAttribute(Qt::WA_TransparentForMouseEvents);
        badge->setWordWrap(false);
        row->addWidget(badge);
        layout->addWidget(button);

        auto *content = new QWidget;
        layout->addWidget(content);
        const auto toggle = [this, button, content, id, populate](bool open) {
            button->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
            if (open) {
                expanded.insert(id);
                if (!content->layout()) {
                    auto *body = new QVBoxLayout(content);
                    body->setContentsMargins(14, 2, 4, 8);
                    body->setSpacing(6);
                    populate(body);
                }
            } else {
                expanded.remove(id);
            }
            content->setVisible(open);
        };
        connect(button, &QToolButton::toggled, content, toggle);
        toggle(button->isChecked());
    }

    void apply(QJsonObject target, const QString &action, const QString &file = {},
               const QStringList &paths = {}) {
        target["action"] = action;
        target["file"] = file;
        target["paths"] = QJsonArray::fromStringList(paths);
        submit(target);
    }

    void choose(const QJsonObject &target, const QString &file = {}) {
        const auto kind = target["kind"].toString();
        const auto filter = kind == "DICTIONARY" ? tr("词库 (*.dict.yaml)")
                            : kind == "AUXILIARY" ? tr("辅助码 (*.yaml)") : tr("复写数据 (*.txt)");
        QStringList paths;
        if (kind == "AUXILIARY" || !file.isEmpty()) {
            const auto path = QFileDialog::getOpenFileName(this, tr("选择资源"), {}, filter);
            if (!path.isEmpty()) paths << path;
        } else {
            paths = QFileDialog::getOpenFileNames(this, tr("选择资源"), {}, filter);
        }
        if (paths.isEmpty()) return;
        if (!file.isEmpty() && QFileInfo(paths.first()).fileName() != file) {
            QMessageBox::warning(this, tr("重新导入"), tr("请选择同名文件 %1").arg(file));
            return;
        }
        for (const auto &path : paths) {
            if (!assets.value(kind).contains(QFileInfo(path).fileName())) continue;
            if (QMessageBox::question(this, tr("重新导入"),
                                      tr("将更新同名文件和引用它的所有挂载，继续吗？")) != QMessageBox::Yes)
                return;
            break;
        }
        apply(target, file.isEmpty() ? "import" : "replace", file, paths);
    }

    void bindingRow(QVBoxLayout *layout, const QJsonObject &target, const QJsonObject &binding) {
        const auto file = binding["file"].toString();
        auto *row = new QHBoxLayout;
        auto *enabled = new QCheckBox(QString(file).replace("&", "&&"));
        enabled->setToolTip(file);
        enabled->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        enabled->setChecked(binding["enabled"].toBool());
        auto *replace = new QPushButton(tr("重新导入"));
        auto *remove = new QPushButton(tr("移除挂载"));
        row->addWidget(enabled, 1);
        row->addWidget(replace);
        row->addWidget(remove);
        layout->addLayout(row);
        connect(enabled, &QCheckBox::clicked, this, [this, target, file, enabled](bool on) {
            enabled->setChecked(!on);
            apply(target, on ? "enable" : "disable", file);
        });
        connect(replace, &QPushButton::clicked, this, [this, target, file] { choose(target, file); });
        connect(remove, &QPushButton::clicked, this, [this, target, file] { apply(target, "remove", file); });
    }

    void fileRow(QVBoxLayout *layout, const QString &kind, const QString &file,
                 const QJsonObject &target = {}) {
        auto *row = new QHBoxLayout;
        auto *name = new QLabel(file);
        name->setTextFormat(Qt::PlainText);
        name->setToolTip(file);
        name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        row->addWidget(name, 1);
        if (!target.isEmpty()) {
            auto *attach = new QPushButton(tr("挂载"));
            row->addWidget(attach);
            connect(attach, &QPushButton::clicked, this, [this, target, file] { apply(target, "attach", file); });
        } else {
            const bool bound = used.contains({kind, file});
            auto *erase = new QPushButton(tr("删除文件"));
            erase->setEnabled(!bound);
            if (bound) {
                row->addWidget(note(tr("已挂载")));
                erase->setToolTip(tr("请先移除所有挂载，包括已停用的挂载"));
            }
            row->addWidget(erase);
            connect(erase, &QPushButton::clicked, this, [this, kind, file] {
                if (QMessageBox::question(this, tr("删除导入文件"),
                                          tr("永久删除已导入的 %1？").arg(file)) == QMessageBox::Yes)
                    apply({{"kind", kind}, {"scheme", ""}, {"symbol", ""}}, "delete", file);
            });
        }
        layout->addLayout(row);
    }

    void targetMenu(QVBoxLayout *layout, const QJsonObject &target) {
        const auto key = group(target);
        const auto &[kind, symbol] = key;
        const auto label = target["label"].toString();
        const auto id = target["scheme"].toString() + "/" + kind + "/" + symbol;
        const auto count = bindings.value(key).size();
        QStringList details;
        if (owners.value(key) > 1) details << tr("%1 个方案共享").arg(owners.value(key));
        if (count) details << tr("已挂载 %1").arg(count);
        if (!target["warning"].toString().isEmpty()) details << tr("需检查");
        fold(layout, id, label, details.join(" · "), [this, target, key, id](QVBoxLayout *body) {
            const auto &[kind, symbol] = key;
            const auto warning = target["warning"].toString();
            if (!warning.isEmpty()) body->addWidget(note(warning));
            if (kind == "AUXILIARY")
                body->addWidget(note(tr("辅助码每次挂载一份。停用或移除后，恢复方案原有的辅助码。")));
            auto *top = new QHBoxLayout;
            top->addWidget(note(symbol), 1);
            auto *importButton = new QPushButton(tr("导入并挂载"));
            importButton->setProperty("settingsPrimary", true);
            top->addWidget(importButton);
            body->addLayout(top);
            connect(importButton, &QPushButton::clicked, this, [this, target] { choose(target); });
            QSet<QString> attached;
            for (const auto &binding : bindings.value(key)) {
                attached.insert(binding["file"].toString());
                bindingRow(body, target, binding);
            }
            QStringList available;
            for (const auto &file : assets.value(kind))
                if (!attached.contains(file)) available.append(file);
            if (!available.isEmpty())
                fold(body, id + "/available", tr("挂载已有文件"), QString::number(available.size()),
                     [this, target, available](QVBoxLayout *files) {
                         for (const auto &file : available) fileRow(files, target["kind"].toString(), file, target);
                     });
        });
    }

  public:
    explicit ResourcePage(std::function<void(QJsonObject)> save) : submit(std::move(save)) {
        setObjectName("settingsPane");
        stack->setContentsMargins(0, 0, 2, 0);
        stack->setSpacing(12);
    }

    void load(const QJsonObject &catalog) {
        while (auto *item = stack->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        owners.clear();
        bindings.clear();
        used.clear();
        assets.clear();
        QMap<QString, Rows> schemes;
        for (const auto &item : catalog["targets"].toArray()) {
            const auto target = item.toObject();
            schemes[target["scheme"].toString()].append(target);
            ++owners[group(target)];
        }
        for (const auto &item : catalog["bindings"].toArray()) {
            const auto binding = item.toObject();
            bindings[group(binding)].append(binding);
            used.insert({binding["kind"].toString(), binding["file"].toString()});
        }
        for (const auto &item : catalog["assets"].toArray()) {
            const auto file = item.toObject();
            assets[file["kind"].toString()].append(file["file"].toString());
        }

        if (!initialized && !schemes.isEmpty()) {
            expanded.insert("scheme/" + schemes.firstKey());
            for (auto it = schemes.cbegin(); it != schemes.cend(); ++it)
                expanded.insert("kind/" + it.key() + "/DICTIONARY");
            initialized = true;
        }
        if (schemes.isEmpty())
            stack->addWidget(note(tr("请先启用并部署含词库资源的方案。")));
        for (auto it = schemes.cbegin(); it != schemes.cend(); ++it) {
            const auto rows = it.value();
            fold(card(), "scheme/" + it.key(), rows.first()["title"].toString(), it.key(),
                 [this, rows](QVBoxLayout *body) {
                     for (const auto &kind : {"DICTIONARY", "REWRITE", "AUXILIARY"}) {
                         Rows targets;
                         for (const auto &target : rows)
                             if (target["kind"] == kind) targets.append(target);
                         if (targets.isEmpty()) continue;
                         if (targets.size() == 1) {
                             targetMenu(body, targets.first());
                             continue;
                         }
                         const auto id = "kind/" + rows.first()["scheme"].toString() + "/" + kind;
                         fold(body, id, kindLabel(kind), tr("%1 项").arg(targets.size()),
                              [this, targets](QVBoxLayout *group) {
                                  for (const auto &target : targets) targetMenu(group, target);
                              });
                     }
                 }, true);
        }
        fold(card(), "library", tr("已导入的资源"), tr("%1 个文件").arg(catalog["assets"].toArray().size()),
             [this](QVBoxLayout *body) {
                 body->addWidget(note(tr("移除挂载会保留文件。删除前请先移除所有挂载，包括已停用的挂载。")));
                 for (auto it = assets.cbegin(); it != assets.cend(); ++it) {
                     const auto kind = it.key();
                     fold(body, "library/" + kind, kindLabel(kind), QString::number(it.value().size()),
                          [this, kind](QVBoxLayout *files) {
                              for (const auto &file : assets.value(kind)) fileRow(files, kind, file);
                          });
                 }
             }, true);
        stack->addStretch();
    }
};
} // namespace

// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "panel-layout.h"
#undef Bool
#undef True
#undef False

#include <QPixmap>
#include <QVariantMap>
#include <QWidget>
#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;

namespace wanxiang::settings {

struct Preview {
    panel::Style style;
    bool compact = false;
    bool embedded = false;
    bool commitPreview = false;
    static Preview fromConfig(const QVariantMap &values);
};

class PanelSample final : public QWidget {
public:
    PanelSample();
    void showPreview(const Preview &preview);
    void showSystem();

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QPixmap image_;
};

struct ThemeOption {
    QString key, label;
};

class ThemeGrid;
class ThemeGallery final : public QWidget {
public:
    explicit ThemeGallery(std::function<void(QString)> apply);
    void load(const QList<ThemeOption> &options, const QVariantMap &values,
              const QString &defaultKey, const std::string &directory);

protected:
    void resizeEvent(QResizeEvent *) override;

private:
    void updateSample();
    void choose(const QString &key);
    void filter(const QString &text);
    void sizeSample();

    ThemeGrid *grid_;
    PanelSample *sample_;
    QLabel *name_, *count_, *empty_;
    QLineEdit *search_;
    QPushButton *horizontal_, *vertical_, *inline_, *separate_;
    QPushButton *apply_, *restore_, *cancel_;
    QString saved_, selected_, default_;
};

} // namespace wanxiang::settings

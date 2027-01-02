// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "desktop.h"
#include <QCheckBox>
#include <QDateTime>
#include <QTimer>
#include <QUrl>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusReply>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QIntValidator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionComboBox>
#include <QStyle>
#include <QVBoxLayout>
#include <QFileInfo>
#include <QSignalBlocker>
#include <QPushButton>
#include <QSpinBox>
#include <QTimeEdit>
#include <QtConcurrentRun>
#include <cstdlib>
#include <functional>

namespace {
class SettingCombo final : public QComboBox {
  public:
    using QComboBox::QComboBox;

  protected:
    void paintEvent(QPaintEvent *event) override {
        QComboBox::paintEvent(event);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const auto area =
            style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxArrow, this);
        const auto center = QPointF(area.center());
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPen stroke(palette().color(QPalette::ButtonText), 1.5);
        stroke.setCapStyle(Qt::RoundCap);
        stroke.setJoinStyle(Qt::RoundJoin);
        painter.setPen(stroke);
        QPainterPath chevron;
        chevron.moveTo(center + QPointF(-4, -2));
        chevron.lineTo(center + QPointF(0, 2));
        chevron.lineTo(center + QPointF(4, -2));
        painter.drawPath(chevron);
    }
};

QJsonObject desktopReply(const QByteArray &bytes) {
    auto value = QJsonDocument::fromJson(bytes);
    if (!value.isObject())
        return {{"error", QObject::tr("无法读取输入法返回的数据")}};
    return value.object();
}
QJsonObject davCall(const QByteArray &root, const char *op, const QJsonObject &params = {}) {
    char *response = WXWebDAV(root.constData(), op,
                              QJsonDocument(params).toJson(QJsonDocument::Compact).constData());
    auto result = desktopReply(response);
    std::free(response);
    return result;
}

class WebDavForm final : public QWidget {
    QCheckBox *enabled = new QCheckBox(tr("启用 WebDAV（普通同步仅同步本地目录）"));
    QComboBox *protocol = new SettingCombo, *mode = new SettingCombo;
    QLineEdit *host = new QLineEdit, *folder = new QLineEdit, *account = new QLineEdit,
              *password = new QLineEdit, *port = new QLineEdit;
    QSpinBox *interval = new QSpinBox;
    QTimeEdit *time = new QTimeEdit;
    QLabel *status = new QLabel;
    QByteArray root;
    std::function<void()> changed, run;
    QLabel *history = new QLabel;
    void refreshSchedule() {
        if (root.isEmpty()) return;
        const auto now = QDateTime::currentSecsSinceEpoch();
        const auto due = WXSyncDeadline(root.constData(), now);
        history->setVisible(due > 0);
        if (!due) return;
        const auto last = WXLastScheduledSync(root.constData());
        const auto date = [](qint64 value) {
            return QDateTime::fromSecsSinceEpoch(value).toString("yyyy-MM-dd HH:mm");
        };
        const auto result = last == 0 ? tr("尚未执行") :
            date(last < 0 ? -last : last) + (last < 0 ? tr("  失败") : tr("  成功"));
        history->setText(tr("上次定时同步  %1\n下次执行  %2").arg(result,
            due <= now ? tr("已到期，等待空闲或任务完成") : date(due)));
    }
    void splitServer() {
        const auto input = host->text().trimmed();
        if (!input.contains("://")) return;
        const QUrl url(input, QUrl::StrictMode);
        if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https") ||
            url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment() ||
            url.path(QUrl::FullyEncoded).contains("%2F", Qt::CaseInsensitive)) return;
        protocol->setCurrentText(url.scheme());
        const auto name = url.host();
        host->setText(name.contains(':') ? "[" + name + "]" : name);
        port->setText(url.port() < 0 ? QString() : QString::number(url.port()));
        auto path = url.path().mid(1);
        if (path.endsWith('/')) path.chop(1);
        if (!path.isEmpty()) folder->setText(path);
    }
    void send(bool test, bool now = false) {
        splitServer();
        auto op = test ? "test" : (!enabled->isChecked() ? "disable" : "save");
        const auto portText = port->text().trimmed();
        bool portValid = false;
        const int portNumber = portText.toInt(&portValid);
        if ((test || enabled->isChecked()) && !portText.isEmpty() &&
            (!portValid || portNumber < 1 || portNumber > 65535)) {
            status->setText(tr("端口应在 1 到 65535 之间"));
            return;
        }
        QJsonObject options{{"scheme", protocol->currentText()},
                            {"host", host->text().trimmed()},
                            {"folder", folder->text().trimmed()},
                            {"account", account->text().trimmed()},
                            {"password", password->text()},
                            {"enabled", enabled->isChecked()},
                            {"mode", mode->currentIndex()},
                            {"minutes", mode->currentIndex() == 2
                                            ? time->time().msecsSinceStartOfDay() / 60000
                                        : mode->currentIndex() == 1 ? interval->value()
                                                                    : 0}};
        if (portValid)
            options["port"] = portNumber;
        auto watcher = new QFutureWatcher<QJsonObject>(this);
        setEnabled(false);
        status->setText(test ? tr("正在测试…") : tr("正在保存…"));
        connect(watcher, &QFutureWatcher<QJsonObject>::finished, this, [this, watcher, test, now, path = root] {
            auto response = watcher->result();
            watcher->deleteLater();
            setEnabled(true);
            if (path != root) return;
            if (response.contains("error")) {
                status->setText(response["error"].toString());
                return;
            }
            status->setText(test ? tr("连接成功") : tr("设置已保存"));
            if (!test) {
                password->clear();
                changed();
                refreshSchedule();
                if (now)
                    run();
            }
        });
        watcher->setFuture(
            QtConcurrent::run([path = root, op, options] { return davCall(path, op, options); }));
    }

  public:
    WebDavForm(std::function<void()> refresh, std::function<void()> sync)
        : changed(std::move(refresh)), run(std::move(sync)) {
        auto box = new QVBoxLayout(this);
        box->setContentsMargins(0, 0, 0, 0);
        box->addWidget(enabled);
        auto form = new QFormLayout;
        protocol->addItems({"https", "http"});
        host->setPlaceholderText(tr("服务器或完整 WebDAV 地址"));
        connect(host, &QLineEdit::editingFinished, this, [this] { splitServer(); });
        port->setValidator(new QIntValidator(1, 65535, port));
        port->setPlaceholderText("443");
        connect(protocol, &QComboBox::currentTextChanged, this, [this](const QString &scheme) {
            port->setPlaceholderText(scheme == "http" ? "80" : "443");
        });
        interval->setButtonSymbols(QAbstractSpinBox::NoButtons);
        time->setButtonSymbols(QAbstractSpinBox::NoButtons);
        folder->setPlaceholderText("home/rime-sync");
        password->setEchoMode(QLineEdit::Password);
        password->setPlaceholderText(tr("留空沿用已保存的密码"));
        auto site = new QHBoxLayout;
        site->addWidget(protocol);
        site->addWidget(host, 1);
        form->addRow(tr("服务器"), site);
        form->addRow(tr("端口"), port);
        form->addRow(tr("远端相对目录"), folder);
        form->addRow(tr("账号"), account);
        form->addRow(tr("密码"), password);
        box->addLayout(form);
        auto row = new QHBoxLayout;
        auto test = new QPushButton(tr("测试连接")), save = new QPushButton(tr("保存")),
             syncNow = new QPushButton(tr("保存并同步"));
        row->addStretch();
        row->addWidget(test);
        row->addWidget(save);
        row->addWidget(syncNow);
        box->addLayout(row);
        status->setWordWrap(true);
        box->addWidget(status);
        auto schedule = new QHBoxLayout;
        schedule->addWidget(new QLabel(tr("定时同步")));
        schedule->addStretch();
        mode->setObjectName("remoteSchedule");
        mode->addItems({tr("关闭"), tr("按间隔"), tr("每天")});
        interval->setRange(15, 1440);
        interval->setValue(60);
        interval->setSuffix(tr(" 分钟"));
        time->setDisplayFormat("HH:mm");
        time->setTime(QTime(9, 0));
        schedule->addWidget(mode);
        schedule->addWidget(interval);
        schedule->addWidget(time);
        box->addLayout(schedule);
        history->setWordWrap(true);
        history->hide();
        box->addWidget(history);
        auto timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this] { if (isVisible()) refreshSchedule(); });
        timer->start(30000);
        auto update = [this, syncNow] {
            mode->setEnabled(enabled->isChecked());
            syncNow->setEnabled(enabled->isChecked());
            interval->setVisible(enabled->isChecked() && mode->currentIndex() == 1);
            time->setVisible(enabled->isChecked() && mode->currentIndex() == 2);
        };
        connect(mode, &QComboBox::currentIndexChanged, this, update);
        connect(enabled, &QCheckBox::toggled, this, update);
        connect(test, &QPushButton::clicked, this, [this] { send(true); });
        connect(save, &QPushButton::clicked, this, [this] { send(false); });
        connect(syncNow, &QPushButton::clicked, this, [this] { send(false, true); });
        update();
    }
    void report(const QString &value) { status->setText(value); }
    void load(const QString &directory) {
        if (root == directory.toUtf8()) {
            refreshSchedule();
            return;
        }
        root = directory.toUtf8();
        // An empty or unreadable profile must not inherit another user's endpoint.
        enabled->setChecked(false);
        protocol->setCurrentIndex(0);
        mode->setCurrentIndex(0);
        interval->setValue(60);
        time->setTime(QTime(9, 0));
        for (auto *field : {host, folder, port, account, password}) field->clear();
        status->clear();
        history->hide();
        refreshSchedule();
        auto value = davCall(root, "load");
        if (value.contains("error")) {
            report(value["error"].toString());
            return;
        }
        const auto portNumber = value["port"].toInt();
        port->setText(portNumber > 0 ? QString::number(portNumber) : QString{});
        if (value.isEmpty())
            return;
        protocol->setCurrentText(value["scheme"].toString());
        host->setText(value["host"].toString());
        folder->setText(value["folder"].toString());
        account->setText(value["account"].toString());
        enabled->setChecked(value["enabled"].toBool());
        mode->setCurrentIndex(value["mode"].toInt());
        auto minutes = value["minutes"].toInt();
        if (mode->currentIndex() == 1)
            interval->setValue(minutes);
        if (mode->currentIndex() == 2)
            time->setTime(QTime(minutes / 60, minutes % 60));
    }
};
} // namespace

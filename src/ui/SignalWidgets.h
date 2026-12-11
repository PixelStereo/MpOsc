#pragma once

#include "Theme.h"

#include <QApplication>
#include <QEvent>
#include <QToolButton>
#include <QTreeWidgetItem>

class PinButton final : public QToolButton {
public:
    PinButton()
    {
        setCheckable(true);
        setFixedSize(26, 24);
        setIconSize(QSize(20, 20));
        setCursor(Qt::PointingHandCursor);
        setObjectName("signalPin");
        refreshIcon();
        connect(this, &QToolButton::toggled, this, [this] { refreshIcon(); });
        refreshIcon();
    }

protected:
    void changeEvent(QEvent *event) override
    {
        QToolButton::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) refreshIcon();
    }

private:
    void refreshIcon()
    {
        const auto color = QApplication::palette().color(isChecked() ? QPalette::HighlightedText : QPalette::ButtonText);
        setIcon(signalPinIcon(isChecked(), color));
    }
};

// A row of a signal (under its family, or alone in the pinned table), sorted by its address
class SignalItem final : public QTreeWidgetItem
{
public:
    SignalItem(QTreeWidget *tree, const QString &address) : QTreeWidgetItem(tree) { init(address); }
    SignalItem(QTreeWidgetItem *family, const QString &address) : QTreeWidgetItem(family) { init(address); }

    bool operator<(const QTreeWidgetItem &other) const override
    {
        return data(0, Qt::UserRole).toString() < other.data(0, Qt::UserRole).toString();
    }

private:
    void init(const QString &address)
    {
        setData(0, Qt::UserRole, address);
        setData(0, Qt::AccessibleTextRole, address);
        setSizeHint(0, QSize(0, 26));
    }
};

// The header of a family of signals (/face, /hands/left…): folds its rows, sorted by name
class FamilyItem final : public QTreeWidgetItem
{
public:
    FamilyItem(QTreeWidget *tree, const QString &family) : QTreeWidgetItem(tree)
    {
        setData(0, Qt::UserRole, family);
        setFlags(flags() & ~Qt::ItemIsSelectable);
        setSizeHint(0, QSize(0, 26));
        QFont bold = font(0);
        bold.setBold(true);
        setFont(0, bold);
    }

    bool operator<(const QTreeWidgetItem &other) const override
    {
        return data(0, Qt::UserRole).toString() < other.data(0, Qt::UserRole).toString();
    }
};

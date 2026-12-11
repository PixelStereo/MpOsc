#pragma once

#include "SignalFilters.h"
#include "Signals.h"
#include <pxs/Devices.h>

#include <QElapsedTimer>
#include <QJsonObject>
#include <QLineEdit>
#include <QMap>
#include <QSettings>
#include <QSet>
#include <QString>
#include <QTreeWidget>
#include <QVariant>
#include <QWidget>
#include <functional>
#include <memory>
#include <utility>

class FamilyItem;
class QCheckBox;
class QToolButton;
class QStackedWidget;
namespace pxs::core::tree {
class Tree;
}
namespace pxs::devices {
class DeviceManagerWindow;
}
namespace pxs::filterview {
class FilterEditor;
class SignalMeter;
}
namespace pxs::devicemanager {
struct Context;
}

// The signal tables (pinned, then the others by family), a chain of filters per signal edited at the right of them, and
// the OSC output of what the chains give.
class SignalPanel : public QWidget {
public:
    explicit SignalPanel(QWidget *parent = nullptr, const QString &deviceName = QStringLiteral("MpOsc"));
    ~SignalPanel() override;

    QString filter() const;
    void setFilter(const QString &text);
    // Rows saved in the settings are created even before a signal first appears.
    void restoreRows(const QSettings &settings);
    void restoreDevices(const QSettings &settings);
    void clear();
    // Opens the Device Manager, or raises it
    void showDevices();
    void clearTracking();
    // Filters and sends the signals of one MediaPipe result; returns the status line to show.
    QString update(const QJsonObject &frame);
    // Told of every signal the panel knows, once its row exists (what the OSCQuery namespace lists)
    void setSignalKnown(std::function<void(const QString &address)> callback);
    void addOscSignalControls(pxs::core::tree::Tree &tree, const QString &address);
    void setSignalControlChanged(std::function<void(const QString &)> callback) { signalControlChanged = std::move(callback); }
    // Told each value a live signal takes (after its filters, a bool, an int or a double as the signal is), whether or not it is sent:
    // what listens to the namespace follows it
    void setSignalFired(std::function<void(const QString &address, const QVariant &value)> callback) { signalFired = std::move(callback); }
    void setLandmarkSelected(std::function<void(std::optional<LandmarkRef>)> callback) { landmarkSelected = std::move(callback); }
    void setLandmarkDrawingChanged(std::function<void(const QSet<QString> &)> callback);
    void restoreLandmarkDrawing(const QSettings &settings);
    // The chain of a signal, as it is now
    FilterChain chainOf(const QString &address) const;
    // The detail of a signal: its chain of filters, with the signal before and after each filter. Hidden until asked (Ctrl+M)
    void setFiltersShown(bool shown);
    void setFiltersAction(QAction *action);
    bool filtersShown() const;
    void selectSignal(const QString &address) { select(address); }
    // Gives a signal a chain of filters (saved), whoever makes it
    void setChainOf(const QString &address, FilterChain chain);

private:
    struct Row {
        QTreeWidgetItem *item = nullptr;
        pxs::filterview::SignalMeter *meter = nullptr;
        QCheckBox *send = nullptr;
        QCheckBox *draw = nullptr;
        QString landmark;
        SignalFilter filter;
        bool pinned = false, sending = false, initialized = false;
        QSet<quint64> sentTo;
        int level = 0;
        QString raw = QStringLiteral("—"), shown = QStringLiteral("—");
    };

    void resizePinnedTable();
    void moveSignal(const QString &address, bool pinned);
    Row makeRow(const QString &address, const QSettings &settings = QSettings());
    void buildItem(const QString &address, Row &row);
    void removeItem(Row &row);
    FamilyItem *familyItem(const QString &family);
    void applyQuery();
    void select(const QString &address);
    void setChain(const QString &address, FilterChain chain, bool save);
    void showBadge(Row &row);
    void updateLandmarkDrawing();
    bool signalSending(const QString &address) const;
    bool signalPinned(const QString &address) const;
    void setSignalSending(const QString &address, bool enabled);
    void setSignalPinned(const QString &address, bool enabled);
    void setLandmarkDrawn(const QString &point, bool enabled);
    void familyMenu(const QString &family, const QPoint &globalPosition);

    void buildDeviceManager();
    void closeDeviceManager();
    void saveDevices();
    void refreshOscOutputs();
    std::pair<int, int> sendOsc(const QString &address, Row &row, double value, bool available);

    pxs::devices::Devices devices;
    // The Device Manager, built when first asked for
    std::unique_ptr<pxs::devicemanager::Context> deviceContext;
    pxs::devices::DeviceManagerWindow *deviceWindow = nullptr;
    QLineEdit *search;
    QToolButton *filtersButton;
    QTreeWidget *table, *pinnedTable;
    QStackedWidget *filterPane;
    pxs::filterview::FilterEditor *editor;
    QMap<QString, Row> rows;
    QMap<QString, FamilyItem *> families;
    QString query, selected;
    QSet<quint64> oscOutputs;
    bool restoringDevices = false;
    QElapsedTimer clock;
    std::function<void(const QString &)> signalKnown;
    std::function<void(const QString &)> signalControlChanged;
    std::function<void(const QString &, const QVariant &)> signalFired;
    std::function<void(std::optional<LandmarkRef>)> landmarkSelected;
    std::function<void(const QSet<QString> &)> landmarkDrawingChanged;
    QSet<QString> hiddenLandmarks;
};

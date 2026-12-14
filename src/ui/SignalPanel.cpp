#include "SignalPanel.h"

#include <pxs/Convert.h>
#include <pxs/core/tree/parameter.h>
#include <pxs/core/tree/model.h>
#include "SignalMeter.h"
#include <pxs/DeviceManagerWindow.h>
#include <pxs/devicemanager/Context.h>
#include <pxs/devicemanager/Manager.h>
#include <pxs/devicemanager/Pages.h>
#include <pxs/devicemanager/RailIcons.h>
#include <QJsonDocument>
#include "HoverHints.h"
#include "SignalWidgets.h"
#include "Signals.h"

#include <QCheckBox>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
QString settingsKey(const QString &address) { return QStringLiteral("signals") + address; }

// The chain of another signal, for this one: what its type has no use for is left out, an inversion is this signal's own
FilterChain adapted(const FilterChain &chain, const QString &address)
{
    const auto offered = filtersOffered(address);
    FilterChain result;
    for (const auto &stage : chain) {
        if (stage.kind == InteractionFilter::Math && stage.name.rfind("Invert", 0) == 0) {
            if (stage.name == "Invert") // the second stage of an integer's inversion is left behind with it
                for (const auto &mine : invertChain(address)) result.push_back(mine);
        } else if (std::find(offered.begin(), offered.end(), stage.kind) != offered.end()) {
            result.push_back(stage);
        }
    }
    return result;
}
}

SignalPanel::SignalPanel(pxs::core::net::Loop &loop, QWidget *parent, const QString &deviceName)
    : QWidget(parent), devices(loop, deviceName)
{
    restoreDevices(QSettings());
    restoreLandmarkDrawing(QSettings());
    connect(&devices, &pxs::devices::Devices::changed, this, [this] {
        if (restoringDevices) return;
        refreshOscOutputs();
        saveDevices();
    });

    connect(&devices, &pxs::devices::Devices::muteChanged, this, [this] {
        if (!restoringDevices) QSettings().setValue("osc/muted", devices.mute().muted(pxs::devices::Kind::Osc));
    });

    auto *controls = new QVBoxLayout(this);
    controls->setContentsMargins(0, 0, 0, 0);
    search = new QLineEdit;
    search->setPlaceholderText("Filter signals by name");
    auto *searchTools = new QHBoxLayout;
    auto *manageDevices = new QPushButton(QStringLiteral("Devices…"));
    searchTools->addWidget(search, 1);
    searchTools->addWidget(manageDevices);
    connect(manageDevices, &QPushButton::clicked, this, &SignalPanel::showDevices);

    auto *signalActions = new QHBoxLayout;
    auto *enableAll = new QPushButton("Send all");
    auto *disableAll = new QPushButton("Send none");
    auto *showAll = new QPushButton("Show all");
    auto *hideAll = new QPushButton("Hide all");
    showAll->setObjectName("showAllLandmarks");
    hideAll->setObjectName("hideAllLandmarks");
    showAll->setToolTip("Check Draw for every landmark with a signal, including undetected landmarks.");
    hideAll->setToolTip("Clear Draw for every landmark with a signal, including undetected landmarks.");
    enableAll->setToolTip("Send all known signals to OSC devices.");
    disableAll->setToolTip("Stop sending all known signals to OSC devices.");
    signalActions->addWidget(enableAll, 1);
    signalActions->addWidget(disableAll, 1);
    signalActions->addSpacing(8);
    signalActions->addWidget(showAll, 1);
    signalActions->addWidget(hideAll, 1);
    connect(enableAll, &QPushButton::clicked, this, [this] {
        for (auto &row : rows) row.send->setChecked(true);
    });
    connect(disableAll, &QPushButton::clicked, this, [this] {
        for (auto &row : rows) row.send->setChecked(false);
    });
    connect(showAll, &QPushButton::clicked, this, [this] { setHiddenLandmarks({}); });
    connect(hideAll, &QPushButton::clicked, this, [this] {
        const auto paths = signalLandmarkPaths();
        setHiddenLandmarks(QSet<QString>(paths.begin(), paths.end()));
    });
    connect(search, &QLineEdit::textChanged, this, [this](const QString &text) {
        query = text;
        applyQuery();
    });
    const auto makeTable = [this](bool pinned) {
        auto *view = new QTreeWidget;
        view->setRootIsDecorated(!pinned);
        view->setSelectionMode(QAbstractItemView::SingleSelection);
        view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        view->setHeaderLabels({"Signal", "Value", "Send", "Draw", "Filters"});
        auto *header = view->header();
        header->setStretchLastSection(false);
        header->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int column : {1, 2, 3, 4}) header->setSectionResizeMode(column, QHeaderView::Fixed);
        header->resizeSection(1, 90);
        header->resizeSection(2, 46);
        header->resizeSection(3, 46);
        header->resizeSection(4, 52);
        header->setSortIndicatorShown(false);
        header->setSectionsClickable(false);
        view->setSortingEnabled(true);
        view->sortItems(0, Qt::AscendingOrder);
        view->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(view, &QTreeWidget::itemSelectionChanged, this, [this, view] {
            const auto items = view->selectedItems();
            auto *other = view == table ? pinnedTable : table;
            if (items.isEmpty()) {
                if (other->selectedItems().isEmpty()) select({});
                return;
            }
            other->clearSelection();
            select(items.first()->data(0, Qt::UserRole).toString());
        });
        connect(view, &QTreeWidget::itemClicked, this, [view](QTreeWidgetItem *item) {
            if (item->childCount() > 0) item->setExpanded(!item->isExpanded()); // a family folds on a click
        });
        connect(view, &QTreeWidget::customContextMenuRequested, this, [this, view](const QPoint &point) {
            auto *item = view->itemAt(point);
            if (!item) return;
            const auto address = item->data(0, Qt::UserRole).toString();
            const auto position = view->viewport()->mapToGlobal(point);
            if (item->childCount() > 0 && view == table)
                familyMenu(address, position);
        });
        return view;
    };
    pinnedTable = makeTable(true);
    table = makeTable(false);
    pinnedTable->hide();
    auto *left = new QWidget;
    left->setMinimumWidth(390);
    auto *tables = new QVBoxLayout(left);
    tables->setContentsMargins(0, 0, 0, 0);
    tables->addLayout(searchTools);
    tables->addLayout(signalActions);
    tables->addWidget(pinnedTable);
    tables->addWidget(table, 1);
    using pxs::filterview::FilterEditor;
    pxs::filterview::setMenuWatcher([](QMenu *menu) { HoverHints::watch(menu); });
    filterPane = new QStackedWidget;
    filterPane->setMinimumWidth(250);
    auto *emptyFilters = new QLabel(QStringLiteral("Select a signal to edit its filters"));
    emptyFilters->setObjectName("emptySignalFilters");
    emptyFilters->setAlignment(Qt::AlignCenter);
    emptyFilters->setForegroundRole(QPalette::PlaceholderText);
    emptyFilters->setWordWrap(true);
    emptyFilters->setMargin(20);
    filterPane->addWidget(emptyFilters);
    editor = new FilterEditor;
    filterPane->addWidget(editor);
    auto *split = new QSplitter(Qt::Horizontal);
    split->setChildrenCollapsible(false);
    split->addWidget(left);
    split->addWidget(filterPane);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    controls->addWidget(split, 1);
    connect(editor, &FilterEditor::chainChanged, this, [this](const FilterChain &chain, bool final) {
        if (!selected.isEmpty()) setChain(selected, chain, final);
    });
    connect(table, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem *item) {
        if (!query.isEmpty()) return;
        QSettings().setValue("window/collapsed" + item->data(0, Qt::UserRole).toString(), false);
    });
    connect(table, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem *item) {
        if (!query.isEmpty()) return;
        QSettings().setValue("window/collapsed" + item->data(0, Qt::UserRole).toString(), true);
    });
    clock.start();
}

QString SignalPanel::filter() const { return search->text(); }
void SignalPanel::setFilter(const QString &text) { search->setText(text); }

FilterChain SignalPanel::chainOf(const QString &address) const
{
    const auto row = rows.constFind(address);
    return row == rows.cend() ? FilterChain{} : row->filter.chain();
}

void SignalPanel::clearTracking()
{
    update({});
    clock.restart();
}

void SignalPanel::clear()
{
    QStringList changed;
    if (signalControlChanged) {
        const QSettings settings;
        for (auto i = rows.cbegin(); i != rows.cend(); ++i) {
            const auto key = settingsKey(i.key());
            if (i->sending != settings.value(key + "/send").toBool()) changed << i.key() + "/send";
            if (i->pinned != settings.value(key + "/pinned").toBool()) changed << i.key() + "/pin";
        }
    }
    rows.clear();
    families.clear();
    selected.clear();
    table->clear();
    pinnedTable->clear();
    select({});
    resizePinnedTable();
    for (const auto &path : changed) signalControlChanged(path);
}

void SignalPanel::restoreRows(const QSettings &settings)
{
    for (const auto &key : settings.allKeys()) {
        if (!key.startsWith("signals/")) continue;
        const auto end = key.lastIndexOf('/');
        if (end <= 7) continue;
        const auto address = key.mid(7, end - 7);
        if (address.startsWith("/body/landmark/")) continue;
        if (!rows.contains(address)) rows.insert(address, makeRow(address, settings));
    }
    applyQuery();
}

void SignalPanel::resizePinnedTable()
{
    const int count = pinnedTable->topLevelItemCount();
    pinnedTable->setVisible(count > 0);
    table->setHeaderHidden(count > 0);
    if (count > 0) {
        const int rowHeight = std::max(26, pinnedTable->visualItemRect(pinnedTable->topLevelItem(0)).height());
        pinnedTable->setFixedHeight(pinnedTable->header()->sizeHint().height() + std::min(count, 6) * rowHeight +
                                    2 * pinnedTable->frameWidth());
    }
}

void SignalPanel::applyQuery()
{
    const QSignalBlocker block(table);
    const QSettings settings;
    for (auto *family : families) family->setHidden(true);
    for (auto i = rows.begin(); i != rows.end(); ++i) {
        const auto address = i.key();
        const bool matches = address.contains(query, Qt::CaseInsensitive) ||
                             bodyLandmarkLabel(address).contains(query, Qt::CaseInsensitive);
        i->item->setHidden(!matches);
        if (!matches) continue;
        for (auto *family = i->item->parent(); family && family->isHidden(); family = family->parent())
            family->setHidden(false);
    }
    for (auto i = families.cbegin(); i != families.cend(); ++i) {
        if (i.value()->isHidden()) continue;
        const auto &path = i.key();
        i.value()->setExpanded(!query.isEmpty() || !settings.value("window/collapsed" + path, path.count('/') > 2).toBool());
    }
}

FamilyItem *SignalPanel::familyItem(const QString &family)
{
    if (auto *item = families.value(family)) return item;
    const auto slash = family.lastIndexOf('/');
    auto *item = slash == 0 ? new FamilyItem(table, family)
                            : new FamilyItem(familyItem(family.left(slash)), family);
    families.insert(family, item);
    item->setText(0, family.mid(slash).toLower());
    item->setToolTip(0, family);
    return item;
}

void SignalPanel::removeItem(Row &row)
{
    if (!row.item) return;
    auto *family = row.item->parent();
    delete row.item;
    row.item = nullptr;
    while (family && family->childCount() == 0) {
        auto *parent = family->parent();
        families.remove(family->data(0, Qt::UserRole).toString());
        delete family;
        family = parent;
    }
}

void SignalPanel::moveSignal(const QString &address, bool pinned)
{
    auto row = rows.find(address);
    if (row == rows.end() || row->pinned == pinned) return;
    const bool wasSelected = selected == address;
    removeItem(*row);
    row->pinned = pinned;
    buildItem(address, *row);
    if (wasSelected) (pinned ? pinnedTable : table)->setCurrentItem(row->item);
    applyQuery();
    resizePinnedTable();
}

void SignalPanel::setSignalKnown(std::function<void(const QString &)> callback)
{
    signalKnown = std::move(callback);
    if (signalKnown)
        for (auto i = rows.cbegin(); i != rows.cend(); ++i) signalKnown(i.key());
}

void SignalPanel::addOscSignalControls(pxs::core::tree::Tree &tree, const QString &address)
{
    using pxs::core::Value;
    using pxs::core::tree::Parameter;

    const auto bind = [&tree](const QString &address, const char *label, bool initial,
                              std::function<bool()> read, std::function<void(bool)> write) {
        const auto path = pxs::convert::toUtf8(address);
        const auto *existing = tree.find(path);
        if (existing && existing->hasValue()) return;
        auto parameter = std::make_unique<Parameter>(path, label, Parameter::Type::Bool);
        parameter->byDefault(Value(initial)).bind([read = std::move(read)] { return Value(read()); },
            [write = std::move(write)](const Value &value) { write(value.truthy()); });
        tree.add(path, std::move(parameter));
    };
    bind(address + "/send", "Send signal", false, [this, address] { return signalSending(address); },
         [this, address](bool enabled) { setSignalSending(address, enabled); });
    bind(address + "/pin", "Pin signal", false, [this, address] { return signalPinned(address); },
         [this, address](bool enabled) { setSignalPinned(address, enabled); });
    if (const auto landmark = landmarkForSignal(address)) {
        const auto point = landmarkPath(*landmark);
        bind(point + "/draw", "Draw landmark", true, [this, point] { return !hiddenLandmarks.contains(point); },
             [this, point](bool enabled) { setLandmarkDrawn(point, enabled); });
    }
}

bool SignalPanel::signalSending(const QString &address) const
{
    const auto row = rows.constFind(address);
    return row == rows.cend() ? QSettings().value(settingsKey(address) + "/send").toBool() : row->sending;
}

bool SignalPanel::signalPinned(const QString &address) const
{
    const auto row = rows.constFind(address);
    return row == rows.cend() ? QSettings().value(settingsKey(address) + "/pinned").toBool() : row->pinned;
}

void SignalPanel::setSignalSending(const QString &address, bool enabled)
{
    if (signalSending(address) == enabled) return;
    QSettings settings;
    const auto key = settingsKey(address) + "/send";
    if (enabled) settings.setValue(key, true);
    else settings.remove(key);
    auto row = rows.find(address);
    if (row != rows.end()) {
        row->sending = enabled;
        const QSignalBlocker block(row->send);
        row->send->setChecked(enabled);
        row->meter->setEnabled(enabled);
        if (!enabled && !row->sentTo.isEmpty()) sendOsc(address, row.value(), 0, false);
    }
    if (signalControlChanged) signalControlChanged(address + "/send");
}

void SignalPanel::setSignalPinned(const QString &address, bool enabled)
{
    if (signalPinned(address) == enabled) return;
    QSettings settings;
    const auto key = settingsKey(address) + "/pinned";
    if (enabled) settings.setValue(key, true);
    else settings.remove(key);
    moveSignal(address, enabled);
    if (signalControlChanged) signalControlChanged(address + "/pin");
}

void SignalPanel::setLandmarkDrawn(const QString &point, bool enabled)
{
    auto hidden = hiddenLandmarks;
    if (enabled) hidden.remove(point);
    else hidden.insert(point);
    setHiddenLandmarks(std::move(hidden));
}

void SignalPanel::setHiddenLandmarks(QSet<QString> hidden)
{
    if (hidden == hiddenLandmarks) return;
    const auto shown = hiddenLandmarks - hidden;
    const auto concealed = hidden - hiddenLandmarks;
    QSettings settings;
    for (const auto &point : shown) settings.remove("draw" + point);
    for (const auto &point : concealed) settings.setValue("draw" + point, false);
    hiddenLandmarks = std::move(hidden);
    updateLandmarkDrawing();
    if (signalControlChanged)
        for (const auto &point : shown | concealed) signalControlChanged(point + "/draw");
}

void SignalPanel::setLandmarkDrawingChanged(std::function<void(const QSet<QString> &)> callback)
{
    landmarkDrawingChanged = std::move(callback);
    if (landmarkDrawingChanged) landmarkDrawingChanged(hiddenLandmarks);
}

void SignalPanel::restoreLandmarkDrawing(const QSettings &settings)
{
    const auto previous = hiddenLandmarks;
    hiddenLandmarks.clear();
    for (const auto &key : settings.allKeys()) {
        if (!key.startsWith("draw/") || settings.value(key).toBool()) continue;
        const auto path = key.mid(4);
        if (landmarkForSignal(path + "/x")) hiddenLandmarks.insert(path);
    }
    updateLandmarkDrawing();
    if (signalControlChanged)
        for (const auto &point : (previous - hiddenLandmarks) | (hiddenLandmarks - previous))
            signalControlChanged(point + "/draw");
}

void SignalPanel::updateLandmarkDrawing()
{
    for (auto &row : rows) {
        if (!row.draw) continue;
        const QSignalBlocker block(row.draw);
        row.draw->setChecked(!hiddenLandmarks.contains(row.landmark));
    }
    if (landmarkDrawingChanged) landmarkDrawingChanged(hiddenLandmarks);
}

void SignalPanel::showBadge(Row &row)
{
    const auto count = row.filter.chain().size();
    row.item->setText(4, count ? QStringLiteral("≋ %1").arg(count) : QString());
    row.item->setTextAlignment(4, Qt::AlignCenter);
    row.item->setToolTip(4, count ? QStringLiteral("%1 filters").arg(count) : QString());
}

// The row of a signal, in the pinned table or under its family
void SignalPanel::buildItem(const QString &address, Row &row)
{
    auto *view = row.pinned ? pinnedTable : table;
    auto *item = row.pinned ? new SignalItem(pinnedTable, address) : new SignalItem(familyItem(address.left(address.lastIndexOf('/'))), address);
    row.item = item;

    auto *nameCell = new QWidget;
    auto *nameLayout = new QHBoxLayout(nameCell);
    nameLayout->setContentsMargins(1, 1, 1, 1);
    nameLayout->setSpacing(4);
    auto *pin = new PinButton;
    pin->setChecked(row.pinned);
    pin->setToolTip(row.pinned ? "Unpin signal" : "Pin signal");
    pin->setAccessibleName(pin->toolTip());
    connect(pin, &QToolButton::toggled, this, [this, address](bool enabled) {
        setSignalPinned(address, enabled);
    }, Qt::QueuedConnection);
    const auto landmarkLabel = bodyLandmarkLabel(address);
    const auto shown = row.pinned ? address.toLower() : address.section('/', -1).toLower();
    auto *name = new QLabel(shown);
    item->setData(0, Qt::AccessibleTextRole, landmarkLabel.isEmpty() ? shown : landmarkLabel);
    name->setToolTip(address);
    name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    name->setAttribute(Qt::WA_TransparentForMouseEvents); // a click on the name selects the row
    nameLayout->addWidget(pin, 0, Qt::AlignVCenter);
    nameLayout->addWidget(name, 1);
    view->setItemWidget(item, 0, nameCell);

    auto *meter = new pxs::filterview::SignalMeter;
    const auto type = signalType(address);
    if (isAngle(address)) {
        const int limit = address.endsWith("/pitch") ? 90 : 180;
        meter->setRange(-limit, limit);
    } else {
        meter->setRange(0, type == SignalType::Int ? 2 : 1000);
    }
    meter->setObjectName("signalValue");
    meter->setFormat(row.shown);
    meter->setValue(row.level);
    view->setItemWidget(item, 1, meter);
    row.meter = meter;

    auto *send = new QCheckBox;
    send->setAccessibleName("Send " + address);
    send->setChecked(row.sending);
    auto *sendCell = new QWidget;
    auto *sendLayout = new QHBoxLayout(sendCell);
    sendLayout->setContentsMargins(0, 0, 0, 0);
    sendLayout->addWidget(send, 0, Qt::AlignCenter);
    view->setItemWidget(item, 2, sendCell);
    row.send = send;
    send->setToolTip(QStringLiteral("Send this signal to all OSC outputs configured in Devices."));
    meter->setEnabled(send->isChecked());
    connect(send, &QCheckBox::toggled, this, [this, address](bool enabled) {
        setSignalSending(address, enabled);
    });
    if (!row.landmark.isEmpty()) {
        auto *draw = new QCheckBox;
        const auto point = row.landmark;
        draw->setAccessibleName(QStringLiteral("Draw ") + address);
        draw->setToolTip(QStringLiteral("Draw %1 in the tracking overlay. All axes share this setting.").arg(point));
        draw->setChecked(!hiddenLandmarks.contains(row.landmark));
        auto *cell = new QWidget;
        auto *layout = new QHBoxLayout(cell);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(draw, 0, Qt::AlignCenter);
        view->setItemWidget(item, 3, cell);
        row.draw = draw;
        connect(draw, &QCheckBox::toggled, this, [this, point](bool enabled) {
            setLandmarkDrawn(point, enabled);
        });
    }
    showBadge(row);
    resizePinnedTable();
}

SignalPanel::Row SignalPanel::makeRow(const QString &address, const QSettings &settings)
{
    if (signalKnown) signalKnown(address);
    const auto key = settingsKey(address);
    Row row;
    if (const auto landmark = landmarkForSignal(address)) row.landmark = landmarkPath(*landmark);
    row.pinned = settings.value(key + "/pinned").toBool();
    row.sending = settings.value(key + "/send").toBool();
    row.filter.setChain(chainFromText(settings.value(key + "/filters").toString()));
    buildItem(address, row);
    return row;
}

void SignalPanel::select(const QString &address)
{
    for (auto &row : rows) row.filter.setTraced(false);
    const auto row = rows.find(address);
    if (landmarkSelected) landmarkSelected(row == rows.end() ? std::nullopt : landmarkForSignal(address));
    if (row == rows.end()) {
        selected.clear();
        filterPane->setCurrentIndex(0);
        editor->clearSignal();
        return;
    }
    selected = address;
    editor->setSignal(filterSignal(address), row->filter.chain());
    filterPane->setCurrentWidget(editor);
    row->filter.setTraced(true);
}

void SignalPanel::setChainOf(const QString &address, FilterChain chain)
{
    setChain(address, std::move(chain), true);
    if (address == selected) editor->setSignal(filterSignal(address), chainOf(address));
}

void SignalPanel::setChain(const QString &address, FilterChain chain, bool save)
{
    auto row = rows.find(address);
    if (row == rows.end()) return;
    row->filter.setChain(std::move(chain));
    showBadge(*row);
    if (!save) return;
    QSettings settings;
    const auto text = chainToText(row->filter.chain());
    if (text.isEmpty()) settings.remove(settingsKey(address) + "/filters");
    else settings.setValue(settingsKey(address) + "/filters", text);
}

// Right-click on a family: a filter for all of its signals, the chain of the selected one for all of them, or none
void SignalPanel::familyMenu(const QString &family, const QPoint &globalPosition)
{
    QStringList members;
    for (auto i = rows.cbegin(); i != rows.cend(); ++i)
        if (i.key().startsWith(family + '/')) members << i.key();
    if (members.isEmpty()) return;
    const auto each = [this, members](const std::function<FilterChain(const QString &, FilterChain)> &change) {
        for (const auto &address : members) {
            setChain(address, change(address, chainOf(address)), true);
            if (address == selected) editor->setSignal(filterSignal(address), chainOf(address));
        }
    };
    QMenu menu;
    auto *add = menu.addMenu(QStringLiteral("Add a filter to the %1 signals of %2/*").arg(members.size()).arg(family));
    add->addAction("Invert", this, [each] {
        each([](const QString &address, FilterChain chain) {
            for (const auto &stage : invertChain(address)) chain.push_back(stage);
            return chain;
        });
    });
    add->addSeparator();
    std::vector<InteractionFilter> kinds;
    for (const auto &address : members)
        for (auto kind : filtersOffered(address))
            if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end()) kinds.push_back(kind);
    pxs::filterview::addFilterActions(add, kinds, [each](InteractionFilter kind) {
        each([kind](const QString &address, FilterChain chain) {
            const auto offered = filtersOffered(address);
            if (std::find(offered.begin(), offered.end(), kind) != offered.end()) chain.push_back(InteractionStage::made(kind));
            return chain;
        });
    });
    auto *copy = menu.addAction(selected.isEmpty() ? QStringLiteral("Give them the chain of the selected signal")
                                                   : QStringLiteral("Give them the chain of %1").arg(selected));
    copy->setEnabled(!selected.isEmpty() && rows.contains(selected));
    connect(copy, &QAction::triggered, this, [this, each, source = chainOf(selected)] {
        each([source](const QString &address, FilterChain) { return adapted(source, address); });
    });
    menu.addAction("Remove their filters", this, [each] {
        each([](const QString &, FilterChain) { return FilterChain{}; });
    });
    menu.exec(globalPosition);
}

// The window goes before the members its pages work with
SignalPanel::~SignalPanel() { closeDeviceManager(); }

void SignalPanel::saveDevices()
{
    if (!restoringDevices)
        QSettings().setValue("devices/registry", QJsonDocument(devices.toJson()).toJson(QJsonDocument::Compact));
}

void SignalPanel::restoreDevices(const QSettings &settings)
{
    closeDeviceManager(); // its undo history is that of the devices as they were
    restoringDevices = true;
    devices.fromJson(QJsonDocument::fromJson(settings.value("devices/registry").toByteArray()).object());
    devices.setMuted(pxs::devices::Kind::Osc, settings.value("osc/muted", false).toBool());
    restoringDevices = false;
    refreshOscOutputs();
}

void SignalPanel::showDevices()
{
    if (!deviceWindow) buildDeviceManager();
    deviceWindow->openWindow();
}

void SignalPanel::closeDeviceManager()
{
    delete deviceWindow;
    deviceWindow = nullptr;
    deviceContext.reset();
}

void SignalPanel::buildDeviceManager()
{
    namespace dm = pxs::devicemanager;
    deviceContext = std::make_unique<dm::Context>(devices, QStringLiteral("MpOsc"));
    auto *manager = new dm::Manager(*deviceContext);
    const int page = manager->addPage({
        QStringLiteral("OSC"), QStringLiteral("Receivers for enabled signals"), dm::railicons::osc,
        new dm::OscPage(*deviceContext), dm::Kind::Osc, QStringLiteral("Nothing is sent to OSC devices."),
        [this] {
            int count = 0;
            for (const auto *device : devices.all()) count += device->kind == dm::Kind::Osc;
            return count;
        },
        [this] {
            for (const auto id : oscOutputs)
                if (devices.online(id)) return true;
            return false;
        }
    });
    manager->showPage(page);
    deviceWindow = new pxs::devices::DeviceManagerWindow(this, manager);
}

void SignalPanel::refreshOscOutputs()
{
    using namespace pxs::devices;
    oscOutputs.clear();
    for (const auto *device : devices.all()) {
        if (device->kind != Kind::Osc) continue;
        const auto &patches = device->patches;
        if (std::any_of(patches.begin(), patches.end(), [](const Patch &patch) { return patch.direction == Direction::Out; }))
            oscOutputs.insert(device->id);
    }
    for (auto &row : rows) row.sentTo.intersect(oscOutputs);
}

std::pair<int, int> SignalPanel::sendOsc(const QString &address, Row &row, double value, bool available)
{
    if (devices.mute().muted(pxs::devices::Kind::Osc)) return {};
    const auto type = signalType(address);
    const auto sample = type == SignalType::Float ? pxs::core::Value(static_cast<float>(value))
                                                  : pxs::convert::toValue(signalValue(type, value));
    const std::vector<pxs::core::Value> args{sample};
    const auto &targets = available ? oscOutputs : row.sentTo;
    int sent = 0, errors = 0;
    QSet<quint64> released;
    for (const auto id : targets) {
        if (devices.sendEvent(id, address, args)) {
            ++sent;
            if (available) row.sentTo.insert(id);
            else released.insert(id);
        } else {
            ++errors;
        }
    }
    row.sentTo.subtract(released);
    return {sent, errors};
}

QString SignalPanel::update(const QJsonObject &frame)
{
    const auto values = signalsFor(frame);
    const double dt = std::clamp(clock.restart() / 1000.0, .001, .5);
    bool added = false;
    for (auto i = values.begin(); i != values.end(); ++i)
        if (!rows.contains(i.key())) {
            rows.insert(i.key(), makeRow(i.key()));
            added = true;
        }
    if (added) applyQuery();
    int deviceWrites = 0, errors = 0;
    bool activeOscSignals = false;
    for (auto i = rows.begin(); i != rows.end(); ++i) {
        const auto &address = i.key();
        const bool available = values.contains(address);
        const auto type = signalType(address);
        const bool angle = isAngle(address);
        double output = 0;
        if (available) {
            const double raw = values.value(address);
            output = i->filter.step(raw, dt);
            i->raw = signalText(type, angle, raw);
            i->shown = signalText(type, angle, signalValue(type, output).toDouble());
            i->level = signalLevel(type, angle, i->meter->minimum(), i->meter->maximum(), raw); // the bar is the signal itself
        } else {
            if (i->initialized) i->filter.reset(); // when it is back, the filters start from its value
            i->raw = i->shown = QStringLiteral("—");
            i->level = i->meter->minimum();
        }
        const bool lost = !available && i->initialized;
        i->initialized = available;
        const bool filtered = !i->filter.chain().empty();
        i->meter->setFormat(filtered ? i->shown : i->raw); // the text is what is sent
        i->meter->setValue(i->level);
        i->meter->setFiltered(filtered && available, available ? signalLevel(type, angle, i->meter->minimum(), i->meter->maximum(), output) : 0);
        if (address == selected && editor->isVisible())
            editor->setTrace(available, available ? values.value(address) : 0.0, i->filter.afterEach());
        if (signalFired && (available || (lost && type == SignalType::Bool)))
            signalFired(address, signalValue(type, output));
        const bool sendValue = available && i->sending;
        activeOscSignals |= sendValue;
        if (!sendValue && i->sentTo.isEmpty()) continue;
        const auto [sent, failed] = sendOsc(address, i.value(), sendValue ? output : 0, sendValue);
        deviceWrites += sent;
        errors += failed;
    }
    QString label = QStringLiteral("%1 live signals").arg(values.size());
    for (const auto &key : frame.keys())
        if (key == "error" || key.endsWith("_error")) label += " · " + frame.value(key).toString();
    if (activeOscSignals && oscOutputs.isEmpty()) label += QStringLiteral(" · No OSC output configured");
    else if (activeOscSignals && devices.mute().muted(pxs::devices::Kind::Osc)) label += QStringLiteral(" · OSC muted");
    if (deviceWrites) label += QStringLiteral(" · %1 OSC sends").arg(deviceWrites);
    if (errors) label += QString(" · %1 send errors").arg(errors);
    return label;
}

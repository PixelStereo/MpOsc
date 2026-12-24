#pragma once

#include <QByteArray>
#include <QComboBox>
#include <QList>
#include <QPair>
#include <QString>

// Lists the cameras there are now (id, name). `wanted` is chosen if it is there, else the one shown stays, else the first.
inline void listCameras(QComboBox *choice, const QList<QPair<QByteArray, QString>> &cameras, const QByteArray &wanted)
{
    const QByteArray shown = choice->currentData().toByteArray();
    choice->clear();
    for (const auto &[id, name] : cameras) choice->addItem(name, id);
    const int asked = choice->findData(wanted);
    const int index = asked >= 0 ? asked : choice->findData(shown);
    if (index >= 0) choice->setCurrentIndex(index);
}

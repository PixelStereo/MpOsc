#pragma once

#include <QImage>
#include <QList>
#include <QString>
#include <memory>

struct SharedSender {
    QString id;
    QString label;
};

class SharedInput {
public:
    virtual ~SharedInput() = default;
    virtual QImage frame() = 0;
};

QList<SharedSender> sharedSenders();
std::unique_ptr<SharedInput> openSharedSender(const QString &id);

bool omtAvailable();
QList<SharedSender> omtSenders();
std::unique_ptr<SharedInput> openOmtSender(const QString &id);

bool ndiAvailable();
QList<SharedSender> ndiSenders();
std::unique_ptr<SharedInput> openNdiSender(const QString &id);

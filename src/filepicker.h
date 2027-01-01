#pragma once

#include <QObject>
#include <QUrl>

// The portal implementation is replaceable by a fake in tests.
// Adapted from Omacut's filepicker.h (MIT, David Heinemeier Hansson).
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    virtual void openAudio() = 0;
    virtual void exportAudio(const QUrl &suggestedUrl) = 0;

signals:
    void openSelected(const QUrl &url);
    void exportSelected(const QUrl &url);
    void failed(const QString &message);
};

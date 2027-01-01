#pragma once

#include "filepicker.h"

// Native Windows open/save dialogs. The class is compiled only on Windows;
// Linux continues to use the XDG portal implementation.
class WinFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit WinFilePicker(QObject *parent = nullptr) : FilePicker(parent) {}

    void openAudio() override;
    void exportAudio(const QUrl &suggestedUrl) override;

private:
    QString m_directory;
};

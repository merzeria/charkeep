#pragma once

#include <QObject>
#include <QUrl>

// Asks the desktop for a file. Behind an interface so tests can answer
// without a desktop, and each platform can ask its own way.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    // A character sheet to add: one PDF.
    virtual void openPdf() = 0;
    // A picture of the character: one JPEG, PNG or WebP.
    virtual void openImage() = 0;
    // A folder to keep the characters in.
    virtual void openFolder() = 0;

signals:
    void openSelected(const QUrl &url);
    void failed(const QString &message);
};

#pragma once

#include "filepicker.h"

// Windows' own file dialog (IFileOpenDialog), called directly so it can
// never fall back to Qt's non-native one. Built only on Windows; Linux uses
// PortalFilePicker.
class WinFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit WinFilePicker(QObject *parent = nullptr) : FilePicker(parent) {}

    void openPdf() override;
    void openImage() override;
    void openFolder() override;

private:
    void show();
    bool m_open = false;
    bool m_image = false;
    bool m_folder = false;
};

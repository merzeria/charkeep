#include "winfilepicker.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QTimer>
#include <QWindow>

// windows.h first: the shell headers build on its types.
#include <windows.h>

#include <shlobj.h>
#include <shobjidl.h>

namespace {

// Releases a COM pointer when it goes out of scope.
template <typename T> struct Com {
    T *p = nullptr;
    ~Com() {
        if (p)
            p->Release();
    }
    T **operator&() { return &p; }
    T *operator->() const { return p; }
};

std::wstring wide(const QString &text) {
    return text.toStdWString();
}

} // namespace

void WinFilePicker::openImage() {
    if (m_open)
        return;
    m_image = true;
    m_folder = false;
    m_open = true;
    QTimer::singleShot(0, this, &WinFilePicker::show);
}

void WinFilePicker::openPdf() {
    if (m_open)
        return;
    m_image = false;
    m_folder = false;
    m_open = true;
    // The dialog runs its own message loop until it closes, so it opens once
    // the key press or click that asked for it has finished.
    QTimer::singleShot(0, this, &WinFilePicker::show);
}

void WinFilePicker::openFolder() {
    if (m_open)
        return;
    m_image = false;
    m_folder = true;
    m_open = true;
    QTimer::singleShot(0, this, &WinFilePicker::show);
}

void WinFilePicker::show() {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool initialized = SUCCEEDED(init);

    QString error;
    QString chosen;
    {
        Com<IFileOpenDialog> dialog;
        HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
        if (FAILED(hr)) {
            error = tr("The desktop's file chooser failed: %1").arg(QString::number(quint32(hr), 16));
        } else {
            const std::wstring name = wide(m_image ? QCoreApplication::translate("PortalFilePicker", "Pictures")
                                                   : QCoreApplication::translate("PortalFilePicker", "Character sheets and shared characters"));
            const COMDLG_FILTERSPEC filter[] = {{name.c_str(), m_image ? L"*.jpg;*.jpeg;*.png;*.webp" : L"*.pdf;*.omasheet"}};
            if (!m_folder) {
                dialog->SetFileTypes(1, filter);
                dialog->SetDefaultExtension(m_image ? L"jpg" : L"pdf");
            }
            const std::wstring title = wide(m_folder ? tr("Choose a folder for your characters")
                                            : m_image ? tr("Choose a picture") : tr("Add a character sheet"));
            const std::wstring add = wide(m_image || m_folder ? tr("Use") : tr("Add"));
            dialog->SetTitle(title.c_str());
            dialog->SetOkButtonLabel(add.c_str());
            DWORD options = 0;
            dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST
                               | (m_folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
            // Sheets arrive by download, so that's where it starts, the first
            // time; afterwards Windows remembers the last folder. A folder
            // for the characters starts at Documents, where OneDrive lives.
            Com<IShellItem> start;
            if (SUCCEEDED(SHGetKnownFolderItem(m_folder ? FOLDERID_Documents : FOLDERID_Downloads, KF_FLAG_DEFAULT,
                                               nullptr, IID_PPV_ARGS(&start))))
                dialog->SetDefaultFolder(start.p);

            QWindow *owner = QGuiApplication::focusWindow();
            if (!owner && !QGuiApplication::topLevelWindows().isEmpty())
                owner = QGuiApplication::topLevelWindows().constFirst();
            hr = dialog->Show(owner ? reinterpret_cast<HWND>(owner->winId()) : nullptr);
            if (SUCCEEDED(hr)) {
                Com<IShellItem> item;
                PWSTR path = nullptr;
                if (SUCCEEDED(dialog->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                    chosen = QString::fromWCharArray(path);
                    CoTaskMemFree(path);
                }
            } else if (hr != HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
                error = tr("The desktop's file chooser failed: %1").arg(QString::number(quint32(hr), 16));
            }
        }
    }
    if (initialized)
        CoUninitialize();
    m_open = false;

    if (!error.isEmpty())
        emit failed(error);
    else if (!chosen.isEmpty())
        emit openSelected(QUrl::fromLocalFile(chosen));
}

#pragma once

#include "directorymodel.h"

#include <QtCore/QObject>
#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtQml/qqmlregistration.h>

namespace omaview {

/// The QML-facing facade: current image, cursor, navigation, error state.
///
/// This class MUST stay in a header. Qt's generated *_qmltyperegistrations.cpp
/// includes the declaring header via __has_include(<omaview.h>); a QML_ELEMENT
/// type defined only in a .cpp fails to register. See ADR-002.
class OmaView : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QString currentPath READ currentPath NOTIFY currentChanged)
    Q_PROPERTY(QString currentName READ currentName NOTIFY currentChanged)
    Q_PROPERTY(QSize sourceSize READ sourceSize NOTIFY currentChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(int count READ count NOTIFY currentChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY currentChanged)
    Q_PROPERTY(bool hasError READ hasError NOTIFY currentChanged)
    Q_PROPERTY(QString windowTitle READ windowTitle NOTIFY currentChanged)
    Q_PROPERTY(QString imageSource READ imageSource NOTIFY currentChanged)
    Q_PROPERTY(bool wrap READ wrap WRITE setWrap NOTIFY wrapChanged)
    Q_PROPERTY(QStringList supportedExtensions READ supportedExtensions CONSTANT)

public:
    explicit OmaView(QObject* parent = nullptr);

    /// Open a file or a directory. Populates the sibling list either way.
    Q_INVOKABLE bool open(const QString& path);

    /// Open an explicit ordered list, as produced by piping paths in.
    /// Order is the caller's; no natural sort is applied.
    Q_INVOKABLE bool openList(const QStringList& paths);

    Q_INVOKABLE bool next();
    Q_INVOKABLE bool previous();
    Q_INVOKABLE bool first();
    Q_INVOKABLE bool last();
    Q_INVOKABLE bool setIndex(int index);

    /// URL for the C++ image provider. Empty while there is no valid current
    /// image. A property, not an invokable: QML must re-read it on every
    /// currentChanged, and a function call in a binding would not re-evaluate.
    QString imageSource() const;

    QString currentPath() const { return m_model.currentPath(); }
    QString currentName() const;
    QSize sourceSize() const { return m_sourceSize; }
    int currentIndex() const { return m_model.currentIndex(); }
    int count() const { return m_model.count(); }
    QString errorString() const { return m_errorString; }
    bool hasError() const { return !m_errorString.isEmpty(); }
    QString windowTitle() const;
    bool wrap() const { return m_wrap; }
    void setWrap(bool wrap);
    QStringList supportedExtensions() const;

signals:
    void currentChanged();
    void wrapChanged();

private:
    /// Re-probe dimensions and decodability for the cursor position. Header-only
    /// read, no pixel decode.
    void refreshCurrent();

    DirectoryModel m_model;
    QSize m_sourceSize;
    QString m_errorString;
    bool m_wrap = true;
};

} // namespace omaview

#pragma once

#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtCore/QStringList>

namespace omaview {

/// The ordered list of images sitting beside the file being viewed, and a
/// cursor into it. Plain C++: no QML, no Quickshell.
///
/// Membership is decided by file extension against QImageReader's runtime
/// format list. That is a PREFILTER only -- a listed file can still fail to
/// decode, because extensions lie (3 AVIF-as-.png files in a 294-image corpus,
/// docs/environment.md E3) and because the AVIF decoder may not be installed
/// (E4). Navigation must survive a member that will not open.
class DirectoryModel {
public:
    /// Populate from the directory containing `path` and select `path`.
    /// If `path` is itself a directory, select its first entry.
    /// Returns false when the directory holds no candidate images.
    bool load(const QString& path);

    /// Populate from an explicit, already-ordered list of paths (a piped file
    /// list). Unreadable entries are kept: navigation must still reach them so
    /// the error state can explain why they will not open.
    bool loadList(const QStringList& paths);

    void clear();

    const QStringList& entries() const { return m_entries; }
    int count() const { return m_entries.size(); }
    int currentIndex() const { return m_index; }
    QString currentPath() const;
    QString directory() const { return m_directory; }

    /// Move the cursor. `wrap` controls behaviour at the ends.
    /// Returns true when the cursor actually moved.
    bool next(bool wrap);
    bool previous(bool wrap);
    bool first();
    bool last();
    bool setIndex(int index);

    /// Case-insensitive, numeric-aware ordering: img2.jpg before img10.jpg.
    /// Locale-independent by construction -- see naturalCompare().
    static void naturalSort(QStringList& fileNames);

    /// Three-way natural comparison. Returns <0, 0 or >0.
    ///
    /// Hand-rolled rather than QCollator::setNumericMode(true), which depends on
    /// ICU and the process locale and SILENTLY degrades to a plain byte
    /// comparison when no locale is configured -- under LC_ALL=C, in a minimal
    /// container, or from a systemd unit. Navigation order is user-visible and
    /// must not depend on the environment. See ADR-007.
    static int naturalCompare(const QString& a, const QString& b);

private:
    QStringList m_entries; ///< absolute paths, natural-sorted
    QString m_directory;
    int m_index = -1;
};

} // namespace omaview

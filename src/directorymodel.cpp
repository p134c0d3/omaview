#include "directorymodel.h"
#include "decoder.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>

namespace omaview {

int DirectoryModel::naturalCompare(const QString& a, const QString& b) {
    qsizetype i = 0;
    qsizetype j = 0;

    while (i < a.size() && j < b.size()) {
        const QChar ca = a.at(i);
        const QChar cb = b.at(j);

        if (ca.isDigit() && cb.isDigit()) {
            // Compare digit runs numerically. Leading zeros are skipped, so
            // "img007" and "img7" compare equal here and the exact tie-break at
            // the end gives them a stable order.
            qsizetype si = i;
            qsizetype sj = j;
            while (si < a.size() && a.at(si) == QLatin1Char('0'))
                ++si;
            while (sj < b.size() && b.at(sj) == QLatin1Char('0'))
                ++sj;

            qsizetype ei = si;
            qsizetype ej = sj;
            while (ei < a.size() && a.at(ei).isDigit())
                ++ei;
            while (ej < b.size() && b.at(ej).isDigit())
                ++ej;

            // More significant digits means a larger number.
            if (ei - si != ej - sj)
                return ei - si < ej - sj ? -1 : 1;

            for (qsizetype k = 0; k < ei - si; ++k) {
                if (a.at(si + k) != b.at(sj + k))
                    return a.at(si + k) < b.at(sj + k) ? -1 : 1;
            }

            i = ei;
            j = ej;
            continue;
        }

        const QChar fa = ca.toCaseFolded();
        const QChar fb = cb.toCaseFolded();
        if (fa != fb)
            return fa < fb ? -1 : 1;

        ++i;
        ++j;
    }

    if (i < a.size())
        return 1;
    if (j < b.size())
        return -1;

    // Equal ignoring case and leading zeros: fall back to an exact comparison so
    // the ordering is a total order and sorting is reproducible.
    return QString::compare(a, b, Qt::CaseSensitive);
}

void DirectoryModel::naturalSort(QStringList& fileNames) {
    std::sort(fileNames.begin(), fileNames.end(),
              [](const QString& a, const QString& b) { return naturalCompare(a, b) < 0; });
}

void DirectoryModel::clear() {
    m_entries.clear();
    m_directory.clear();
    m_index = -1;
}

bool DirectoryModel::load(const QString& path) {
    clear();

    const QFileInfo info(path);
    const QString target = info.absoluteFilePath();
    const QDir dir = info.isDir() ? QDir(target) : info.absoluteDir();
    m_directory = dir.absolutePath();

    QStringList filters;
    const QStringList extensions = Decoder::supportedExtensions();
    filters.reserve(extensions.size());
    for (const QString& extension : extensions)
        filters.append(QStringLiteral("*.") + extension);

    QStringList names = dir.entryList(filters, QDir::Files | QDir::Readable);
    naturalSort(names);

    m_entries.reserve(names.size());
    for (const QString& name : names)
        m_entries.append(dir.absoluteFilePath(name));

    if (m_entries.isEmpty())
        return false;

    m_index = info.isDir() ? 0 : m_entries.indexOf(target);
    if (m_index < 0) {
        // The requested file did not survive the extension prefilter -- it was
        // opened explicitly, so honour that and put it at the cursor anyway.
        m_entries.append(target);
        naturalSort(m_entries);
        m_index = m_entries.indexOf(target);
    }
    return true;
}

bool DirectoryModel::loadList(const QStringList& paths) {
    clear();
    for (const QString& path : paths) {
        const QString trimmed = path.trimmed();
        if (!trimmed.isEmpty())
            m_entries.append(QFileInfo(trimmed).absoluteFilePath());
    }
    if (m_entries.isEmpty())
        return false;
    m_directory = QFileInfo(m_entries.first()).absolutePath();
    m_index = 0;
    return true;
}

QString DirectoryModel::currentPath() const {
    if (m_index < 0 || m_index >= m_entries.size())
        return QString();
    return m_entries.at(m_index);
}

bool DirectoryModel::setIndex(int index) {
    if (index < 0 || index >= m_entries.size() || index == m_index)
        return false;
    m_index = index;
    return true;
}

bool DirectoryModel::next(bool wrap) {
    if (m_entries.isEmpty())
        return false;
    if (m_index + 1 < m_entries.size())
        return setIndex(m_index + 1);
    return wrap && setIndex(0);
}

bool DirectoryModel::previous(bool wrap) {
    if (m_entries.isEmpty())
        return false;
    if (m_index > 0)
        return setIndex(m_index - 1);
    return wrap && setIndex(m_entries.size() - 1);
}

bool DirectoryModel::first() {
    return setIndex(0);
}

bool DirectoryModel::last() {
    return setIndex(m_entries.size() - 1);
}

} // namespace omaview

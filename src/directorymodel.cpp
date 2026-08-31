#include "directorymodel.h"
#include "decoder.h"

#include <QtCore/QCollator>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>

namespace omaview {

void DirectoryModel::naturalSort(QStringList& fileNames) {
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(fileNames.begin(), fileNames.end(), [&collator](const QString& a, const QString& b) {
        return collator.compare(a, b) < 0;
    });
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

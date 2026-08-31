#include "imageprovider.h"

#include <QtCore/QLoggingCategory>
#include <QtQml/QQmlEngine>
#include <QtQml/qqmlextensionplugin.h>

Q_LOGGING_CATEGORY(lcOmaView, "omaview")

/// Entry point when the module is imported.
///
/// Quickshell ships no headers, no CMake config and no shared library
/// (`pacman -Ql quickshell` lists 123 files, none linkable), so OmaView cannot
/// link against it. It does not need to: Quickshell runs a stock QQmlEngine,
/// and that engine loads out-of-tree C++ QML modules off QML_IMPORT_PATH and
/// hands us the engine here. That is the whole architecture.
/// See docs/omaview-spec.md section 2.2.
///
/// CLASS_NAME/NO_GENERATE_PLUGIN_SOURCE in CMakeLists.txt exist so this class
/// is the only plugin class in the target. See ADR-003.
class OmaViewPlugin : public QQmlEngineExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlEngineExtensionInterface_iid)

public:
    void initializeEngine(QQmlEngine* engine, const char* uri) override {
        Q_UNUSED(uri);
        engine->addImageProvider(QStringLiteral("omaview"), new omaview::ImageProvider);
        qCInfo(lcOmaView) << "image provider registered into host QML engine";
    }
};

#include "plugin.moc"

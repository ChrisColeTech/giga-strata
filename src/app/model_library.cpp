#include "model_library.h"

#include "mlx_runtime.h"
#include "model_config_store.h"
#include "model_files.h"
#include "model_scanner.h"
#include "settings_store.h"

#include "common/model_names.h"
#include "gguf/local_model_source.h"
#include "gguf/shard_cache.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJSValue>
#include <QtConcurrent/QtConcurrentRun>

#include <optional>
#include <utility>

namespace {

// One scan reads every header in the folders; a scan-local cache lets the draft and projector
// searches reuse them, and is dropped with the scan so idle memory stays small.
constexpr int SCAN_CACHE_CAPACITY = 64;

QString translated(const char *text) {
    return QCoreApplication::translate("ModelLibrary", text);
}

// Shown on every MLX row when the app has no MLX engine to ask (docs/08 section 3).
QString missingEngineReason(const QString &detail) {
    return translated("No MLX engine to run it: %1 Rebuild with scripts/build-mlx-runtime.sh, or choose an MLX "
                      "Python in Settings > Server.")
        .arg(detail);
}

} // namespace

ModelLibrary::ModelLibrary(SettingsStore &settings, ModelConfigStore &configs, QString usageDirectory,
                           ShellActions shell, MlxRuntime *mlx, QObject *parent)
    : QObject(parent), m_settings(settings), m_configs(configs), m_usageDirectory(std::move(usageDirectory)),
      m_shell(std::move(shell)), m_mlx(mlx) {
    m_proxy.setSourceModel(&m_table);
    m_proxy.setSortRole(ModelTableModel::NameRole);
    m_proxy.sort(0, Qt::AscendingOrder);
    connect(&m_watcher, &QFutureWatcher<QVector<ModelEntry>>::finished, this, &ModelLibrary::applyScan);
    connect(&m_settings, &SettingsStore::changed, this, &ModelLibrary::onSettingChanged);
    rescan();
}

ModelLibrary::~ModelLibrary() {
    m_watcher.waitForFinished();
}

void ModelLibrary::provide(ModelLibrary *instance) {
    Q_ASSERT(!s_instance);
    s_instance = instance;
}

ModelLibrary *ModelLibrary::create(QQmlEngine *, QJSEngine *) {
    Q_ASSERT_X(s_instance, "ModelLibrary::create", "main.cpp must call ModelLibrary::provide() before loading QML");
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QStringList ModelLibrary::folders() const {
    return m_settings.modelFolders();
}

QStringList ModelLibrary::activeFilters() const {
    QStringList roles;
    const QHash<int, QByteArray> names = m_table.roleNames();
    for (const int role : m_proxy.filteredRoles()) {
        roles.append(QString::fromUtf8(names.value(role)));
    }
    roles.sort();
    return roles;
}

namespace {

// Folder identity follows the file system: Windows and macOS (APFS default) ignore case, Linux
// file systems do not, so /models/A and /models/a are two folders there.
#ifdef Q_OS_LINUX
constexpr Qt::CaseSensitivity FOLDER_CASE = Qt::CaseSensitive;
#else
constexpr Qt::CaseSensitivity FOLDER_CASE = Qt::CaseInsensitive;
#endif

} // namespace

void ModelLibrary::addFolder(const QUrl &folder) {
    const QString path = QDir::toNativeSeparators(QDir::cleanPath(folder.toLocalFile()));
    QStringList current = folders();
    if (path.isEmpty() || current.contains(path, FOLDER_CASE)) {
        return;
    }
    current.append(path);
    m_settings.setModelFolders(current);
    m_settings.commitModelFolders();
}

void ModelLibrary::removeFolder(const QString &folder) {
    QStringList current = folders();
    current.removeIf([&folder](const QString &path) { return path.compare(folder, FOLDER_CASE) == 0; });
    m_settings.setModelFolders(current);
    m_settings.commitModelFolders();
}

void ModelLibrary::rescan() {
    if (m_watcher.isRunning()) {
        m_isRescanPending = true;
        return;
    }
    const QStringList scanned = folders();
    const QString usageDirectory = m_usageDirectory;
    MlxRuntime *mlx = m_mlx;
    const QString python = mlx ? mlx->pythonFor(m_settings.mlxPython()) : QString();
    m_watcher.setFuture(QtConcurrent::run([scanned, usageDirectory, mlx, python] {
        ShardCache cache(SCAN_CACHE_CAPACITY);
        MlxCatalog catalog;
        std::optional<MlxSupport> support;
        if (mlx) {
            const auto table = mlx->supportFor(python);
            support = table.ok() ? std::optional<MlxSupport>(table.value()) : std::nullopt;
            catalog = {true, support ? &*support : nullptr,
                       table.ok() ? QString() : missingEngineReason(table.error())};
        }
        return ModelScanner::scan(LocalModelSource(&cache), scanned, usageDirectory, catalog);
    }));
    emit isScanningChanged();
}

void ModelLibrary::sortBy(const QString &role, bool isAscending) {
    const int number = m_table.roleFor(role);
    if (number >= 0) {
        m_proxy.setSortRole(number);
        m_proxy.sort(0, isAscending ? Qt::AscendingOrder : Qt::DescendingOrder);
    }
}

QStringList ModelLibrary::filterValues(const QString &role) const {
    const int number = m_table.roleFor(role);
    QStringList values;
    for (int row = 0; number >= 0 && row < m_table.rowCount(); ++row) {
        const QString value = m_table.index(row).data(number).toString();
        if (!values.contains(value)) {
            values.append(value);
        }
    }
    values.sort(Qt::CaseInsensitive);
    return values;
}

void ModelLibrary::setFilter(const QString &role, const QVariant &value) {
    const int number = m_table.roleFor(role);
    if (number >= 0) {
        // A JS array from QML arrives wrapped as a QJSValue; the proxy needs the plain list.
        const QVariant plain = value.typeId() == qMetaTypeId<QJSValue>() ? value.value<QJSValue>().toVariant() : value;
        m_proxy.setRoleFilter(number, plain);
        emit activeFiltersChanged();
    }
}

void ModelLibrary::clearFilters() {
    m_proxy.clearRoleFilters();
    emit activeFiltersChanged();
}

void ModelLibrary::revealInExplorer(const QString &path) {
    const QString native = QDir::toNativeSeparators(path);
#ifdef Q_OS_WIN
    const bool isShown = m_shell.startDetached(QStringLiteral("explorer.exe"),
                                               {QStringLiteral("/select,\"%1\"").arg(native)});
#elif defined(Q_OS_MACOS)
    const bool isShown = m_shell.startDetached(QStringLiteral("open"), {QStringLiteral("-R"), native});
#else
    // The freedesktop FileManager1 interface selects the file in Nautilus, Dolphin, Nemo, Thunar
    // and Caja; without a session bus (or dbus-send) fall back to opening the folder.
    const QString item = QStringLiteral("array:string:") + QUrl::fromLocalFile(native).toString(QUrl::FullyEncoded);
    const bool isShown =
        m_shell.startDetached(QStringLiteral("dbus-send"),
                              {QStringLiteral("--session"), QStringLiteral("--dest=org.freedesktop.FileManager1"),
                               QStringLiteral("--type=method_call"), QStringLiteral("/org/freedesktop/FileManager1"),
                               QStringLiteral("org.freedesktop.FileManager1.ShowItems"), item,
                               QStringLiteral("string:")})
        || m_shell.openUrl(QUrl::fromLocalFile(QFileInfo(native).absolutePath()));
#endif
    if (!isShown) {
        emit errorOccurred(translated("Could not open the file browser at %1.").arg(native));
    }
}

QString ModelLibrary::identifier(const QString &path) const {
    return ModelNames::modelStem(path);
}

void ModelLibrary::copyIdentifier(const QString &path) {
    QGuiApplication::clipboard()->setText(identifier(path));
}

void ModelLibrary::openConfigFile(const QString &path) {
    if (!m_configs.ensureFile(path)) {
        return;  // the store already said why
    }
    const QString config = m_configs.configPath(path);
    if (!m_shell.openUrl(QUrl::fromLocalFile(config))) {
        emit errorOccurred(translated("Could not open %1. Set a default program for .json files.").arg(config));
    }
}

void ModelLibrary::deleteModel(const QString &path) {
    const Result<void> removed = ModelFiles::remove(path);
    if (!removed.ok()) {
        emit errorOccurred(removed.error());
        return;
    }
    if (!m_configs.remove(path)) {
        emit errorOccurred(translated("The model files were deleted, but its settings file %1 could not be.")
                               .arg(m_configs.configPath(path)));
    }
    if (m_table.removePath(path)) {
        emit modelCountChanged();
    }
    emit modelDeleted(path);
}

void ModelLibrary::onSettingChanged(const QString &key) {
    if (key == SettingsStore::KEY_MODEL_FOLDERS || key == SettingsStore::KEY_MLX_PYTHON) {
        emit foldersChanged();
        rescan();
    }
}

void ModelLibrary::applyScan() {
    m_table.setEntries(m_watcher.result());
    emit isScanningChanged();
    emit modelCountChanged();
    if (m_isRescanPending) {
        m_isRescanPending = false;
        rescan();
    }
}

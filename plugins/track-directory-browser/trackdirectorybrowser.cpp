// SPDX-License-Identifier: GPL-3.0-or-later

#include "dirproxymodel.h"
#include "dirtree.h"

#include <core/engine/audioloader.h>
#include <core/player/playercontroller.h>
#include <core/playlist/playlist.h>
#include <core/playlist/playlisthandler.h>
#include <core/plugins/coreplugin.h>
#include <core/plugins/plugin.h>
#include <core/track.h>
#include <gui/fywidget.h>
#include <gui/playlist/playlistinteractor.h>
#include <gui/plugins/guiplugin.h>
#include <gui/widgetprovider.h>
#include <utils/fileutils.h>
#include <utils/utils.h>

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace Fooyin::TrackDirectory {
namespace {
constexpr auto WidgetKey = "TrackDirectoryBrowser"_L1;
}

class Browser : public FyWidget
{
    Q_OBJECT

public:
    Browser(std::shared_ptr<AudioLoader> audioLoader, PlaylistInteractor* playlists)
        : FyWidget{nullptr}
        , m_audioLoader{std::move(audioLoader)}
        , m_playlists{playlists}
        , m_extensions{Utils::extensionsToWildcards(m_audioLoader->supportedFileExtensions())}
        , m_files{new DirFileModel(this)}
        , m_model{new DirProxyModel(true, m_audioLoader.get(), this)}
        , m_tree{new DirTree(this)}
        , m_location{new QLineEdit(this)}
        , m_controls{new QWidget(this)}
    {
        setFeature(Search);
        m_files->setNameFilters(m_extensions);
        m_files->setNameFilterDisables(false);
        m_files->setReadOnly(true);
        m_model->setSourceModel(m_files);
        m_tree->setModel(m_model);
        m_tree->initialiseHeader();
        m_tree->setRestoreSortEnabled(true);
        m_tree->sortByColumn(DirFileModel::TrackNumberColumn, Qt::AscendingOrder);

        auto* tools = new QHBoxLayout(m_controls);
        tools->setContentsMargins({});
        m_up = addButton(tools, "go-up"_L1, tr("Go up"), [this] { goUp(); });
        m_back = addButton(tools, "go-previous"_L1, tr("Go back"), [this] { goHistory(-1); });
        m_forward = addButton(tools, "go-next"_L1, tr("Go forward"), [this] { goHistory(1); });
        tools->addWidget(m_location, 1);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins({});
        layout->addWidget(m_controls);
        layout->addWidget(m_tree, 1);

        QObject::connect(m_location, &QLineEdit::returnPressed, this, [this] {
            navigate(m_location->text());
            m_location->setText(m_files->rootPath());
        });
        QObject::connect(m_tree, &DirTree::backClicked, this, [this] { goHistory(-1); });
        QObject::connect(m_tree, &DirTree::forwardClicked, this, [this] { goHistory(1); });
        QObject::connect(m_tree, &QTreeView::doubleClicked, this, &Browser::activate);
        QObject::connect(m_files, &QAbstractItemModel::layoutChanged, this, &Browser::refreshList);
        QObject::connect(m_files, &QFileSystemModel::directoryLoaded, this, [this](const QString& path) {
            if(path == m_files->rootPath()) {
                refreshList();
            }
        });
        m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
        QObject::connect(m_tree, &QWidget::customContextMenuRequested, this, &Browser::showMenu);

        auto* player = m_playlists->playerController();
        m_model->setPlayState(player->playState());
        QObject::connect(player, &PlayerController::playStateChanged, m_model, &DirProxyModel::setPlayState);
        QObject::connect(player, &PlayerController::playlistTrackChanged, this, [this](const PlaylistTrack& track) {
            m_model->setPlayingPath(track.playlistId == m_playlistId ? track.track.filepath() : QString{});
        });

        updateFilters();
        navigate(QDir::homePath());
    }

    QString name() const override { return tr("Track Directory Browser"); }
    QString layoutName() const override { return WidgetKey; }

    void searchEvent(const SearchRequest& request) override { m_model->setSearchText(request.text); }

    void saveLayoutData(QJsonObject& data) override
    {
        data["RootPath"_L1] = m_files->rootPath();
        data["Mode"_L1] = m_list ? 1 : 0;
        data["HeaderState"_L1] = QString::fromLatin1(m_tree->saveHeaderState().toBase64());
        data["ShowHeader"_L1] = m_tree->showHeader();
        data["ShowControls"_L1] = !m_up->isHidden();
        data["ShowLocation"_L1] = !m_location->isHidden();
        data["ShowHidden"_L1] = m_showHidden;
        data["ShowSymLinks"_L1] = m_showLinks;
        data["ShowIcons"_L1] = m_showIcons;
        data["IndentList"_L1] = m_indentList;
        data["StartupPath"_L1] = m_startupPath;
    }

    void loadLayoutData(const QJsonObject& data) override
    {
        m_showHidden = data.value("ShowHidden"_L1).toBool();
        m_showLinks = data.value("ShowSymLinks"_L1).toBool();
        m_showIcons = data.value("ShowIcons"_L1).toBool(true);
        m_indentList = data.value("IndentList"_L1).toBool(true);
        m_startupPath = data.value("StartupPath"_L1).toString();
        updateFilters();
        m_model->setIconsEnabled(m_showIcons);
        m_tree->setShowHeader(data.value("ShowHeader"_L1).toBool(true));
        const bool showControls = data.value("ShowControls"_L1).toBool(true);
        const bool showLocation = data.value("ShowLocation"_L1).toBool(true);
        m_up->setVisible(showControls);
        m_back->setVisible(showControls);
        m_forward->setVisible(showControls);
        m_location->setVisible(showLocation);
        m_controls->setVisible(showControls || showLocation);
        setListMode(data.value("Mode"_L1).toInt(1) == 1);
        const QString root = m_startupPath.isEmpty() ? data.value("RootPath"_L1).toString() : m_startupPath;
        m_history.clear();
        m_historyIndex = -1;
        navigate(QFileInfo{root}.isDir() && !root.isEmpty() ? root : QDir::homePath());
        if(data.contains("HeaderState"_L1)) {
            m_tree->restoreHeaderState(QByteArray::fromBase64(data.value("HeaderState"_L1).toString().toLatin1()));
        }
    }

private:
    QToolButton* addButton(QHBoxLayout* layout, QLatin1StringView icon, const QString& label,
                           const std::function<void()>& action)
    {
        auto* button = new QToolButton(m_controls);
        button->setIcon(QIcon::fromTheme(icon));
        button->setToolTip(label);
        button->setAccessibleName(label);
        QObject::connect(button, &QToolButton::clicked, this, action);
        layout->addWidget(button);
        return button;
    }

    void updateFilters()
    {
        auto filters = QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot;
        if(m_showHidden) {
            filters |= QDir::Hidden;
        }
        if(!m_showLinks) {
            filters |= QDir::NoSymLinks;
        }
        m_files->setFilter(filters);
    }

    void refreshList()
    {
        if(m_list) {
            m_model->reset(m_files->index(m_files->rootPath()));
        }
    }

    void setListMode(bool list)
    {
        m_list = list;
        m_model->setFlat(list);
        if(list && !m_indentList) {
            m_tree->setIndentation(0);
        }
        else {
            m_tree->resetIndentation();
        }
        const auto root = m_files->index(m_files->rootPath());
        m_tree->setRootIndex(list ? QModelIndex{} : m_model->mapFromSource(root));
        refreshList();
    }

    void navigate(const QString& path)
    {
        const QFileInfo folder{path};
        if(!folder.isDir()) {
            return;
        }
        const QString directory = folder.absoluteFilePath();
        if(m_historyIndex < 0 || m_history.at(m_historyIndex) != directory) {
            m_history = m_history.mid(0, m_historyIndex + 1);
            m_history.append(directory);
            m_historyIndex = static_cast<int>(m_history.size()) - 1;
        }
        openDirectory(directory);
    }

    void goUp()
    {
        QDir directory{m_files->rootPath()};
        if(directory.cdUp()) {
            navigate(directory.absolutePath());
        }
    }

    void goHistory(int offset)
    {
        const int index = m_historyIndex + offset;
        if(index >= 0 && index < m_history.size() && QFileInfo{m_history.at(index)}.isDir()) {
            m_historyIndex = index;
            openDirectory(m_history.at(index));
        }
    }

    void openDirectory(const QString& path)
    {
        const auto root = m_files->setRootPath(path);
        m_tree->setRootIndex(m_list ? QModelIndex{} : m_model->mapFromSource(root));
        refreshList();
        m_location->setText(path);
        m_up->setEnabled(!QDir(path).isRoot());
        m_back->setEnabled(m_historyIndex > 0);
        m_forward->setEnabled(m_historyIndex + 1 < m_history.size());
    }

    void activate(const QModelIndex& index)
    {
        const QString path = index.siblingAtColumn(0).data(QFileSystemModel::FilePathRole).toString();
        if(path.isEmpty()) {
            if(m_list && index.row() == 0) {
                goUp();
            }
        }
        else if(QFileInfo{path}.isDir()) {
            if(m_list) {
                navigate(path);
            }
        }
        else {
            playFrom(path);
        }
    }

    void playFrom(const QString& path)
    {
        const QFileInfo selection{path};
        const QDir directory = selection.isDir() ? QDir{path} : selection.absoluteDir();
        auto files = Utils::File::getUrlsInDir(directory, m_extensions);
        m_model->sortFilesForPlayback(files);
        if(files.empty()) {
            return;
        }

        TrackList tracks;
        tracks.reserve(files.size());
        int start = 0;
        for(const auto& file : files) {
            if(file.toLocalFile() == path) {
                start = static_cast<int>(tracks.size());
            }
            tracks.emplace_back(file.toLocalFile());
        }

        auto* handler = m_playlists->handler();
        auto* playlist = handler->playlistById(m_playlistId);
        if(!playlist) {
            playlist = handler->createTempPlaylist(tr("Track Directory Browser"));
        }
        if(playlist) {
            m_playlistId = playlist->id();
            handler->replacePlaylistTracks(m_playlistId, tracks);
            playlist->changeCurrentIndex(start);
            m_playlists->playerController()->startPlayback(playlist);
        }
    }

    void showMenu(const QPoint& position)
    {
        const auto index = m_tree->indexAt(position).siblingAtColumn(0);
        const QString path = index.data(QFileSystemModel::FilePathRole).toString();
        QMenu menu{m_tree};
        if(!path.isEmpty()) {
            menu.addAction(tr("Play"), this, [this, path] { playFrom(path); });
            if(QFileInfo{path}.isDir()) {
                menu.addAction(tr("Open folder"), this, [this, path] { navigate(path); });
            }
            menu.addSeparator();
        }
        menu.addAction(tr("Go up"), this, [this] { goUp(); });
        menu.addAction(m_list ? tr("Switch to tree view") : tr("Switch to list view"),
                       this, [this] { setListMode(!m_list); });
        menu.addAction(m_showHidden ? tr("Hide hidden files") : tr("Show hidden files"), this, [this] {
            m_showHidden = !m_showHidden;
            updateFilters();
        });
        menu.exec(m_tree->viewport()->mapToGlobal(position));
    }

    std::shared_ptr<AudioLoader> m_audioLoader;
    PlaylistInteractor* m_playlists;
    QStringList m_extensions;
    DirFileModel* m_files;
    DirProxyModel* m_model;
    DirTree* m_tree;
    QLineEdit* m_location;
    QWidget* m_controls;
    QToolButton* m_up{};
    QToolButton* m_back{};
    QToolButton* m_forward{};
    QStringList m_history;
    int m_historyIndex{-1};
    UId m_playlistId;
    QString m_startupPath;
    bool m_list{true};
    bool m_showHidden{false};
    bool m_showLinks{false};
    bool m_showIcons{true};
    bool m_indentList{true};
};

class TrackDirectoryPlugin : public QObject, public Plugin, public CorePlugin, public GuiPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOOYIN_PLUGIN_IID FILE "trackdirectorybrowser.json")
    Q_INTERFACES(Fooyin::Plugin Fooyin::CorePlugin Fooyin::GuiPlugin)

public:
    void initialise(const CorePluginContext& context) override { m_audioLoader = context.audioLoader; }

    void initialise(const GuiPluginContext& context) override
    {
        context.widgetProvider->registerWidget(
            WidgetKey, [loader = m_audioLoader, playlists = context.playlistInteractor] {
                return new Browser(loader, playlists);
            }, tr("Track Directory Browser"));
    }

private:
    std::shared_ptr<AudioLoader> m_audioLoader;
};
} // namespace Fooyin::TrackDirectory

#include "trackdirectorybrowser.moc"

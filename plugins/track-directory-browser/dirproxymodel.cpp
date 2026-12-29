/*
 * Fooyin
 * Copyright © 2024, Luke Taylor <luket@pm.me>
 *
 * Fooyin is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Fooyin is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Fooyin.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "dirproxymodel.h"

#include <core/engine/audioloader.h>
#include <core/track.h>
#include <gui/guiconstants.h>
#include <gui/guiutils.h>
#include <gui/iconloader.h>
#include <gui/widgets/autoheaderview.h>
#include <utils/modelutils.h>
#include <utils/utils.h>

#include <QAbstractFileIconProvider>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QPixmap>
#include <QUrl>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin::TrackDirectory {
int DirFileModel::columnCount(const QModelIndex& parent) const
{
    return QFileSystemModel::columnCount(parent) + 1;
}

QModelIndex DirFileModel::index(int row, int column, const QModelIndex& parent) const
{
    if(column == TrackNumberColumn) {
        const QModelIndex name = QFileSystemModel::index(row, 0, parent);
        return name.isValid() ? createIndex(row, column, name.internalPointer()) : QModelIndex{};
    }
    return QFileSystemModel::index(row, column, parent);
}

QModelIndex DirFileModel::sibling(int row, int column, const QModelIndex& index) const
{
    if(column == TrackNumberColumn && index.isValid()) {
        return this->index(row, column, index.parent());
    }
    return QFileSystemModel::sibling(row, column, index);
}

DirProxyModel::DirProxyModel(bool flat, const AudioLoader* audioLoader, QObject* parent)
    : QSortFilterProxyModel{parent}
    , m_audioLoader{audioLoader}
    , m_flat{flat}
    , m_playingState{Player::PlayState::Stopped}
    , m_showIcons{true}
    , m_columnAlignments{Qt::AlignLeft, Qt::AlignRight, Qt::AlignLeft, Qt::AlignLeft, Qt::AlignRight}
{
    setRecursiveFilteringEnabled(true);
}

void DirProxyModel::reset(const QModelIndex& root)
{
    if(!sourceModel()) {
        return;
    }

    beginResetModel();

    m_sourceRoot = root;
    m_nodes.clear();

    QDir path{root.data(QFileSystemModel::FilePathRole).toString()};
    m_rootPath = path.absolutePath();
    m_goUpPath = path.cdUp() ? path.absolutePath() : QString{};

    if(m_flat) {
        populate();
    }

    endResetModel();
}

void DirProxyModel::resetPalette()
{
    Utils::recursiveDataChanged(this, {}, {Qt::BackgroundRole});
}

void DirProxyModel::setSourceModel(QAbstractItemModel* model)
{
    if(model == sourceModel()) {
        return;
    }

    if(sourceModel()) {
        disconnect(sourceModel(), nullptr, this, nullptr);
    }

    if(auto* fileModel = qobject_cast<QFileSystemModel*>(model)) {
        m_iconProvider = fileModel->iconProvider();
    }

    // We only need to handle rowsRemoved as layoutChanged is emitted from the sourceModel
    // for all other changes, which resets this model
    QObject::connect(model, &QAbstractItemModel::rowsRemoved, this, &DirProxyModel::sourceRowsRemoved);

    QSortFilterProxyModel::setSourceModel(model);
}

Qt::ItemFlags DirProxyModel::flags(const QModelIndex& index) const
{
    if(!m_flat) {
        return QSortFilterProxyModel::flags(index);
    }

    if(!index.isValid()) {
        return Qt::NoItemFlags;
    }

    if(canGoUp() && index.row() <= 0) {
        return sourceModel()->flags(m_sourceRoot);
    }

    return sourceModel()->flags(mapToSource(index));
}

QVariant DirProxyModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if(role == Qt::TextAlignmentRole) {
        return Qt::AlignCenter;
    }

    if(role == AutoHeaderView::SectionAlignment) {
        return columnAlignment(section).toInt();
    }

    if(orientation == Qt::Horizontal && section == DirFileModel::TrackNumberColumn && role == Qt::DisplayRole) {
        return tr("Track #");
    }

    return sourceModel()->headerData(section, orientation, role);
}

bool DirProxyModel::setHeaderData(int section, Qt::Orientation orientation, const QVariant& value, int role)
{
    if(role != AutoHeaderView::SectionAlignment || section < 0
       || std::cmp_greater_equal(section, m_columnAlignments.size())) {
        return QSortFilterProxyModel::setHeaderData(section, orientation, value, role);
    }

    m_columnAlignments.at(section) = value.value<Qt::Alignment>();
    Q_EMIT headerDataChanged(orientation, section, section);
    Utils::recursiveDataChanged(this, {}, {Qt::TextAlignmentRole});
    return true;
}

QVariant DirProxyModel::data(const QModelIndex& proxyIndex, int role) const
{
    if(!proxyIndex.isValid()) {
        return {};
    }

    if(!m_showIcons && role == Qt::DecorationRole) {
        return {};
    }

    if(role == Qt::ToolTipRole) {
        role = Qt::DisplayRole;
    }

    const bool trackColumn = proxyIndex.column() == DirFileModel::TrackNumberColumn;
    const QModelIndex sourceIndex = mapToSource(trackColumn ? proxyIndex.siblingAtColumn(0) : proxyIndex);
    const QString sourcePath = sourceIndex.data(QFileSystemModel::FilePathRole).toString();

    if(m_flat) {
        if(canGoUp() && proxyIndex.row() == 0 && proxyIndex.column() == 0) {
            if(role == Qt::DisplayRole) {
                return u"…"_s;
            }
            if(role == QFileSystemModel::FilePathRole) {
                return {};
            }
            if(role == Qt::TextAlignmentRole) {
                return Qt::AlignBottom;
            }
            if(m_iconProvider && m_showIcons && role == Qt::DecorationRole) {
                return m_iconProvider->icon(QAbstractFileIconProvider::IconType::Folder);
            }
        }
    }

    if(role == Qt::TextAlignmentRole) {
        return QVariant::fromValue(Qt::AlignVCenter | columnAlignment(proxyIndex.column()));
    }

    const bool isPlayingTrack = m_playingState != Player::PlayState::Stopped && !m_playingTrackPath.isEmpty()
                             && sourcePath == m_playingTrackPath;
    const bool isPlayingCell  = isPlayingTrack && proxyIndex.column() == 0;

    if(role == IsPlaying) {
        return isPlayingCell;
    }

    if(isPlayingTrack) {
        if(role == Qt::BackgroundRole) {
            return QVariant::fromValue(m_playingBrush ? *m_playingBrush : BrushSource{Gui::defaultPlayingRowColour()});
        }
        if(role == Qt::FontRole && m_playingFont) {
            return *m_playingFont;
        }
        if(role == Qt::DecorationRole && isPlayingCell) {
            switch(m_playingState) {
                case Player::PlayState::Playing:
                    return Gui::pixmapFromTheme(Constants::Icons::Play);
                case Player::PlayState::Paused:
                    return Gui::pixmapFromTheme(Constants::Icons::Pause);
                case Player::PlayState::Stopped:
                    break;
            }
        }
    }

    if(trackColumn) {
        if(role == Qt::DisplayRole && !sourcePath.isEmpty()) {
            const int number = trackNumber(QFileInfo{sourcePath});
            return number > 0 ? QVariant{number} : QVariant{};
        }
        return role == Qt::DecorationRole ? QVariant{} : sourceIndex.data(role);
    }

    return sourceIndex.data(role);
}

Qt::Alignment DirProxyModel::columnAlignment(int column) const
{
    if(column < 0 || std::cmp_greater_equal(column, m_columnAlignments.size())) {
        return Qt::AlignLeft;
    }
    return m_columnAlignments.at(column);
}

QModelIndex DirProxyModel::parent(const QModelIndex& child) const
{
    if(m_flat) {
        return {};
    }

    return QSortFilterProxyModel::parent(child);
}

QModelIndex DirProxyModel::sibling(int row, int column, const QModelIndex& index) const
{
    if(!m_flat) {
        return QSortFilterProxyModel::sibling(row, column, index);
    }

    if(!index.isValid()) {
        return {};
    }

    return this->index(row, column);
}

bool DirProxyModel::hasChildren(const QModelIndex& parent) const
{
    if(m_flat) {
        return !parent.isValid();
    }

    return QSortFilterProxyModel::hasChildren(parent);
}

QModelIndex DirProxyModel::index(int row, int column, const QModelIndex& parent) const
{
    if(!m_flat) {
        return QSortFilterProxyModel::index(row, column, parent);
    }

    if(!hasIndex(row, column, parent)) {
        return {};
    }

    if(canGoUp() && row == 0) {
        return createIndex(row, column, nullptr);
    }

    return createIndex(row, column, m_nodes.at(row).get());
}

int DirProxyModel::rowCount(const QModelIndex& index) const
{
    if(!m_flat) {
        return QSortFilterProxyModel::rowCount(index);
    }

    return index.isValid() ? 0 : nodeCount();
}

int DirProxyModel::columnCount(const QModelIndex& index) const
{
    if(m_flat && index.isValid()) {
        return 0;
    }

    const QModelIndex sourceParent = m_flat ? QModelIndex{m_sourceRoot} : mapToSource(index);
    return sourceModel()->columnCount(sourceParent);
}

QModelIndex DirProxyModel::mapFromSource(const QModelIndex& index) const
{
    if(!m_flat) {
        return QSortFilterProxyModel::mapFromSource(index);
    }

    if(!index.isValid() || m_nodes.empty()) {
        return {};
    }

    const QModelIndex firstColumnIndex = index.siblingAtColumn(0);
    const auto indexIt                 = std::ranges::find_if(
        m_nodes, [&firstColumnIndex](const auto& node) { return node->sourceIndex == firstColumnIndex; });
    if(indexIt != m_nodes.cend()) {
        const auto row = static_cast<int>(std::distance(m_nodes.begin(), indexIt));
        return createIndex(row, index.column(), indexIt->get());
    }

    return {};
}

QModelIndex DirProxyModel::mapToSource(const QModelIndex& index) const
{
    if(!m_flat) {
        return QSortFilterProxyModel::mapToSource(index);
    }

    if(!index.isValid() || m_nodes.empty()) {
        return {};
    }

    if(auto* node = static_cast<DirNode*>(index.internalPointer())) {
        return QModelIndex{node->sourceIndex}.siblingAtColumn(index.column());
    }

    return {};
}

void DirProxyModel::sort(int column, Qt::SortOrder order)
{
    const bool wasTrackSort = m_sortColumn == DirFileModel::TrackNumberColumn;
    const bool changed = column != m_sortColumn || order != m_sortOrder;
    m_sortColumn = column;
    m_sortOrder = order;

    if(column == DirFileModel::TrackNumberColumn) {
        if(m_flat) {
            if(changed) {
                reset(m_sourceRoot);
            }
        }
        else {
            QSortFilterProxyModel::sort(column, order);
        }
        return;
    }

    if(!m_flat) {
        QSortFilterProxyModel::sort(-1);
    }
    sourceModel()->sort(column, order);
    if(m_flat && wasTrackSort) {
        reset(m_sourceRoot);
    }
}

void DirProxyModel::sortFilesForPlayback(QList<QUrl>& files) const
{
    if(m_sortColumn == DirFileModel::TrackNumberColumn) {
        std::ranges::stable_sort(files, [this](const QUrl& left, const QUrl& right) {
            return trackNumberLess(QFileInfo{left.toLocalFile()}, QFileInfo{right.toLocalFile()});
        });
    }
}

int DirProxyModel::trackNumber(const QFileInfo& file) const
{
    if(!file.isFile()) {
        return 0;
    }

    const QString path = file.absoluteFilePath();
    const QDateTime modified = file.lastModified();
    const qint64 size = file.size();
    const auto cached = m_trackNumbers.constFind(path);
    if(cached != m_trackNumbers.cend() && cached->modified == modified && cached->size == size) {
        return cached->value;
    }

    Track track{path};
    const int number = m_audioLoader->readTrackMetadata(track) ? track.trackNumber().toInt() : 0;
    m_trackNumbers.insert(path, {modified, size, number});
    return number;
}

bool DirProxyModel::trackNumberLess(const QFileInfo& left, const QFileInfo& right) const
{
    if(left.isDir() != right.isDir()) {
        return left.isDir();
    }

    const int leftNumber = trackNumber(left);
    const int rightNumber = trackNumber(right);
    if(leftNumber != rightNumber) {
        if(leftNumber <= 0 || rightNumber <= 0) {
            return leftNumber > 0;
        }
        return m_sortOrder == Qt::AscendingOrder ? leftNumber < rightNumber : leftNumber > rightNumber;
    }
    const int nameOrder = QString::compare(left.fileName(), right.fileName(), Qt::CaseInsensitive);
    return nameOrder == 0 ? left.fileName() < right.fileName() : nameOrder < 0;
}

bool DirProxyModel::lessThan(const QModelIndex& left, const QModelIndex& right) const
{
    if(m_sortColumn != DirFileModel::TrackNumberColumn) {
        return QSortFilterProxyModel::lessThan(left, right);
    }
    const QFileInfo leftFile{left.siblingAtColumn(0).data(QFileSystemModel::FilePathRole).toString()};
    const QFileInfo rightFile{right.siblingAtColumn(0).data(QFileSystemModel::FilePathRole).toString()};
    return m_sortOrder == Qt::AscendingOrder ? trackNumberLess(leftFile, rightFile)
                                             : trackNumberLess(rightFile, leftFile);
}

bool DirProxyModel::canGoUp() const
{
    return !m_goUpPath.isEmpty();
}

void DirProxyModel::setFlat(bool isFlat)
{
    if(isFlat && !m_flat) {
        QSortFilterProxyModel::sort(-1);
    }
    m_flat = isFlat;

    if(!m_flat && m_sortColumn == DirFileModel::TrackNumberColumn) {
        QSortFilterProxyModel::sort(m_sortColumn, m_sortOrder);
    }

    if(auto* fileModel = qobject_cast<QFileSystemModel*>(sourceModel())) {
        reset(fileModel->index(fileModel->rootPath()));
    }
}

void DirProxyModel::setIconsEnabled(bool enabled)
{
    m_showIcons = enabled;
    Utils::recursiveDataChanged(this, {});
}

void DirProxyModel::setPlayingRowStyle(const QString& font, const std::optional<BrushSource>& brush)
{
    QFont playingFont;
    m_playingFont  = !font.isEmpty() && playingFont.fromString(font) ? std::optional{playingFont} : std::nullopt;
    m_playingBrush = brush;
    Utils::recursiveDataChanged(this, {}, {Qt::BackgroundRole, Qt::FontRole});
}

void DirProxyModel::setPlayState(Player::PlayState state)
{
    m_playingState = state;
    Utils::recursiveDataChanged(this, {}, {Qt::BackgroundRole, Qt::DecorationRole, Qt::FontRole, IsPlaying});
}

void DirProxyModel::setPlayingPath(const QString& path)
{
    if(std::exchange(m_playingTrackPath, path) == path) {
        return;
    }

    Utils::recursiveDataChanged(this, {}, {Qt::BackgroundRole, Qt::DecorationRole, Qt::FontRole, IsPlaying});
}

void DirProxyModel::setSearchText(const QString& text)
{
    if(std::exchange(m_searchText, text) == text) {
        return;
    }

    if(m_flat) {
        reset(m_sourceRoot);
    }
    else {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        invalidateRowsFilter();
#endif
    }
}

bool DirProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    if(m_flat || m_searchText.isEmpty()) {
        return QSortFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
    }

    return matchesSearch(sourceModel()->index(sourceRow, 0, sourceParent));
}

bool DirProxyModel::matchesSearch(const QModelIndex& sourceIndex) const
{
    if(m_searchText.isEmpty()) {
        return true;
    }

    const QString path = sourceIndex.data(QFileSystemModel::FilePathRole).toString();
    const QString name = path.isEmpty() ? sourceIndex.data(Qt::DisplayRole).toString() : QFileInfo{path}.fileName();
    return name.contains(m_searchText, Qt::CaseInsensitive);
}

void DirProxyModel::populate()
{
    m_nodes.clear();

    if(canGoUp()) {
        m_nodes.emplace_back(std::make_unique<DirNode>(QModelIndex{}));
    }

    const int rowCount = sourceModel()->rowCount(m_sourceRoot);

    if(rowCount <= 0) {
        return;
    }

    const int last = rowCount - 1;

    m_nodes.reserve(m_nodes.size() + rowCount);

    for(int row{0}; row <= last; ++row) {
        const QModelIndex sourceIndex = sourceModel()->index(row, 0, m_sourceRoot);
        if(matchesSearch(sourceIndex)) {
            m_nodes.emplace_back(std::make_unique<DirNode>(sourceIndex));
        }
    }

    if(m_sortColumn == DirFileModel::TrackNumberColumn) {
        const auto first = m_nodes.begin() + (canGoUp() ? 1 : 0);
        std::stable_sort(first, m_nodes.end(), [this](const auto& left, const auto& right) {
            return trackNumberLess(QFileInfo{left->sourceIndex.data(QFileSystemModel::FilePathRole).toString()},
                                   QFileInfo{right->sourceIndex.data(QFileSystemModel::FilePathRole).toString()});
        });
    }
}

int DirProxyModel::nodeCount() const
{
    return static_cast<int>(m_nodes.size());
}

void DirProxyModel::sourceRowsRemoved(const QModelIndex& parent, int first, int last)
{
    if(m_flat && (!m_searchText.isEmpty() || m_sortColumn == DirFileModel::TrackNumberColumn)) {
        reset(m_sourceRoot);
        return;
    }

    const QString path = parent.data(QFileSystemModel::FilePathRole).toString();
    if(path != m_rootPath) {
        return;
    }

    const int firstRow = first + (canGoUp() ? 1 : 0);
    const int lastRow  = last + (canGoUp() ? 1 : 0);

    if(firstRow < 0 || std::cmp_greater_equal(firstRow, m_nodes.size())) {
        return;
    }

    if(lastRow < 0 || std::cmp_greater_equal(lastRow, m_nodes.size())) {
        return;
    }

    beginRemoveRows({}, firstRow, lastRow);
    m_nodes.erase(m_nodes.begin() + firstRow, std::next(m_nodes.begin() + lastRow));
    endRemoveRows();
}
} // namespace Fooyin::TrackDirectory

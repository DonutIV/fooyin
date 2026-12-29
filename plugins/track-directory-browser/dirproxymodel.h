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

#pragma once

#include <core/player/playerdefs.h>
#include <gui/brushsource.h>

#include <QColor>
#include <QDateTime>
#include <QFileSystemModel>
#include <QFont>
#include <QHash>
#include <QSortFilterProxyModel>
#include <QString>

#include <array>
#include <optional>

class QAbstractFileIconProvider;
class QDir;
class QUrl;

namespace Fooyin {
class AudioLoader;
}

namespace Fooyin::TrackDirectory {

class DirFileModel : public QFileSystemModel
{
public:
    static constexpr int TrackNumberColumn{4};

    using QFileSystemModel::QFileSystemModel;
    using QFileSystemModel::index;

    [[nodiscard]] int columnCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    [[nodiscard]] QModelIndex sibling(int row, int column, const QModelIndex& index) const override;
};

struct DirNode
{
    QPersistentModelIndex sourceIndex;

    explicit DirNode(const QModelIndex& index)
        : sourceIndex{index}
    { }
};

class DirProxyModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    enum Role
    {
        IsPlaying = Qt::UserRole + 1000,
    };

    explicit DirProxyModel(bool flat, const AudioLoader* audioLoader, QObject* parent = nullptr);

    void reset(const QModelIndex& root);
    void resetPalette();

    void setSourceModel(QAbstractItemModel* model) override;

    [[nodiscard]] Qt::ItemFlags flags(const QModelIndex& index) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    bool setHeaderData(int section, Qt::Orientation orientation, const QVariant& value, int role) override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QModelIndex parent(const QModelIndex& index) const override;
    [[nodiscard]] QModelIndex sibling(int row, int column, const QModelIndex& index) const override;
    [[nodiscard]] bool hasChildren(const QModelIndex& parent) const override;
    [[nodiscard]] QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    [[nodiscard]] int rowCount(const QModelIndex& index) const override;
    [[nodiscard]] int columnCount(const QModelIndex& index) const override;
    [[nodiscard]] QModelIndex mapFromSource(const QModelIndex& index) const override;
    [[nodiscard]] QModelIndex mapToSource(const QModelIndex& index) const override;
    void sort(int column, Qt::SortOrder order) override;
    void sortFilesForPlayback(QList<QUrl>& files) const;

    [[nodiscard]] bool canGoUp() const;

    void setFlat(bool isFlat);
    void setIconsEnabled(bool enabled);
    void setPlayingRowStyle(const QString& font, const std::optional<BrushSource>& brush);
    void setPlayState(Player::PlayState state);
    void setPlayingPath(const QString& path);
    void setSearchText(const QString& text);

protected:
    [[nodiscard]] bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;
    [[nodiscard]] bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;

private:
    struct TrackNumber
    {
        QDateTime modified;
        qint64 size;
        int value;
    };

    [[nodiscard]] int trackNumber(const QFileInfo& file) const;
    [[nodiscard]] bool trackNumberLess(const QFileInfo& left, const QFileInfo& right) const;
    [[nodiscard]] Qt::Alignment columnAlignment(int column) const;
    [[nodiscard]] bool matchesSearch(const QModelIndex& sourceIndex) const;
    void populate();
    [[nodiscard]] int nodeCount() const;
    void sourceRowsRemoved(const QModelIndex& parent, int first, int last);

    QAbstractFileIconProvider* m_iconProvider;
    const AudioLoader* m_audioLoader;
    bool m_flat;
    int m_sortColumn{0};
    Qt::SortOrder m_sortOrder{Qt::AscendingOrder};
    mutable QHash<QString, TrackNumber> m_trackNumbers;
    QString m_rootPath;
    QString m_goUpPath;

    QPersistentModelIndex m_sourceRoot;
    std::vector<std::unique_ptr<DirNode>> m_nodes;

    Player::PlayState m_playingState;
    QString m_playingTrackPath;
    QString m_searchText;

    bool m_showIcons;
    std::optional<BrushSource> m_playingBrush;
    std::optional<QFont> m_playingFont;
    std::array<Qt::Alignment, 5> m_columnAlignments;
};
} // namespace Fooyin::TrackDirectory

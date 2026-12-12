#pragma once

#include "caption-plan.hpp" // CC_OFF

#include <QList>
#include <QPair>
#include <QSortFilterProxyModel>
#include <QString>

class QStandardItemModel;

// The CC button's list: Off, As spoken, the languages CC can show (some
// with letters dropped), then, under a heading (`laterHeading`), the ones
// it can't: chosen too, for a link with every language. Item data is the
// code ("__off__" for Off, "" for As spoken); every row but Off and the
// heading is a choice (ui::CheckedRole, false here). Returns the
// heading's row, or -1 when there is none.
int fill_cc_languages(QStandardItemModel *model, const QList<QPair<QString, QString>> &languages,
		      const QString &offLabel, const QString &asSpokenLabel, const QString &laterHeading);
// The roles fill_cc_languages sets (as ui.hpp has them).
constexpr int CC_CHECKED_ROLE = Qt::UserRole + 2, CC_SECTION_ROLE = Qt::UserRole + 3;

// The rows a person can choose: what type-ahead offers (disabled rows and
// separators left out).
class EnabledRows : public QSortFilterProxyModel {
public:
	using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
	bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
};

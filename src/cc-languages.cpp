#include "cc-languages.hpp"

#include "cc608.hpp"

#include <QStandardItemModel>

int fill_cc_languages(QStandardItemModel *model, const QList<QPair<QString, QString>> &languages,
		      const QString &offLabel, const QString &asSpokenLabel, const QString &laterHeading)
{
	model->clear();
	auto add = [model](const QString &name, const QString &code, bool choice) {
		auto *item = new QStandardItem(name);
		item->setData(code, Qt::UserRole);
		if (choice)
			item->setData(false, CC_CHECKED_ROLE);
		model->appendRow(item);
	};
	add(offLabel, QString::fromLatin1(CC_OFF), false);
	add(asSpokenLabel, QString(), true);
	QList<QPair<QString, QString>> cannot;
	for (const auto &[name, code] : languages) {
		if (cc_support(code) == CcSupport::None)
			cannot << qMakePair(name, code);
		else
			add(name, code, true);
	}
	if (cannot.isEmpty())
		return -1;
	const int heading = model->rowCount();
	auto *head = new QStandardItem(laterHeading);
	head->setData(true, CC_SECTION_ROLE);
	head->setFlags(Qt::NoItemFlags);
	model->appendRow(head);
	for (const auto &[name, code] : cannot)
		add(name, code, true);
	return heading;
}

bool EnabledRows::filterAcceptsRow(int row, const QModelIndex &parent) const
{
	const QModelIndex i = sourceModel()->index(row, 0, parent);
	return (sourceModel()->flags(i) & Qt::ItemIsEnabled) && !sourceModel()->data(i).toString().isEmpty();
}

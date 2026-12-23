// The CC button's list (src/cc-languages.cpp): languages CC can't show are
// listed last, under a heading, and can be chosen too. Run with tests/run.sh.
#include "../src/cc-languages.hpp"

#include <QStandardItemModel>
#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

static bool enabled(QStandardItemModel &m, int row)
{
	return m.item(row)->flags() & Qt::ItemIsEnabled;
}

int main()
{
	QStandardItemModel m;
	const QList<QPair<QString, QString>> langs = {{"English", "en"}, {"Japanese", "ja"}, {"Polish", "pl"},
						      {"Russian", "ru"},  {"German", "de"},   {"Klingon", "tlh"}};
	const int head = fill_cc_languages(&m, langs, "Off", "As spoken", "Not in closed captions");
	check("Off first, then As spoken", m.item(0)->text() == "Off" && m.item(0)->data(Qt::UserRole).toString() == CC_OFF &&
						   m.item(1)->text() == "As spoken" && m.item(1)->data(Qt::UserRole).toString().isEmpty());
	QStringList order;
	for (int r = 0; r < m.rowCount(); r++)
		order << m.item(r)->text();
	check("CC's languages first, in their order; a heading; the rest last",
	      order == QStringList({"Off", "As spoken", "English", "Polish", "German", "Klingon", "Not in closed captions",
				    "Japanese", "Russian"}));
	check("the heading's row", head == 6 && m.item(6)->data(CC_SECTION_ROLE).toBool());
	check("the heading can't be chosen", !enabled(m, 6));
	check("Japanese and Russian can be chosen now", enabled(m, 7) && enabled(m, 8));
	check("every language is a tick-box, unticked",
	      m.item(1)->data(CC_CHECKED_ROLE) == QVariant(false) && m.item(3)->data(CC_CHECKED_ROLE) == QVariant(false) &&
		      m.item(8)->data(CC_CHECKED_ROLE) == QVariant(false));
	check("Off is not a tick-box (it chooses and closes)", !m.item(0)->data(CC_CHECKED_ROLE).isValid());

	EnabledRows proxy;
	proxy.setSourceModel(&m);
	QStringList offered;
	for (int r = 0; r < proxy.rowCount(); r++)
		offered << proxy.index(r, 0).data().toString();
	check("type-ahead offers every language, not the heading",
	      offered == QStringList({"Off", "As spoken", "English", "Polish", "German", "Klingon", "Japanese", "Russian"}));

	QStandardItemModel none;
	check("no language CC can't show: no heading",
	      fill_cc_languages(&none, {{"English", "en"}}, "Off", "As spoken", "x") == -1);

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}

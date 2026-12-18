// The saved workspaces (saved-workspaces.cpp), QtCore only: kept and
// updated on each sign-in, switched between with what belongs to each,
// removed, signed out of, and read back. Run with tests/run.sh.
#include "../src/saved-workspaces.hpp"

#include <cstdio>

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

// Signed in to workspace `id` with `key`, its own stream key, broadcast
// and metadata.
static void sign_in(Settings &s, const QString &id, const QString &name, const QString &key, bool personal = false)
{
	s.saved = saved_list(s);
	if (!saved_switch(s, id))
		saved_clear(s);
	s.apiKey = key;
	s.account = "Ana";
	s.viaConnect = true;
	s.workspace.id = id;
	s.workspace.name = name;
	s.workspace.personal = personal;
	s.streamKeyId = "stream-" + id;
	s.broadcastId = "broadcast-" + id;
	s.metadata = "{\"" + id + "\":[]}";
}

static QStringList ids(const QList<SavedWorkspace> &list)
{
	QStringList out;
	for (const SavedWorkspace &w : list)
		out << w.workspace.id;
	return out;
}

int main()
{
	Settings s;
	check("signed out: none saved", saved_list(s).isEmpty());

	s.apiKey = "k-old";
	check("a key whose workspace was never named: none saved", saved_list(s).isEmpty());

	sign_in(s, "w-b", "Beta", "k-b");
	check("first sign-in: saved", ids(saved_list(s)) == QStringList{"w-b"});
	sign_in(s, "w-a", "Alpha", "k-a");
	sign_in(s, "w-p", "Ana", "k-p", true);
	check("personal first, then by name", ids(saved_list(s)) == (QStringList{"w-p", "w-a", "w-b"}));
	check("in use: the last signed in to", s.workspace.id == "w-p" && s.apiKey == "k-p");

	s.transcriptionId = "t-p";
	check("switch to a saved one", saved_switch(s, "w-b"));
	check("its key and state are back",
	      s.apiKey == "k-b" && s.streamKeyId == "stream-w-b" && s.broadcastId == "broadcast-w-b" &&
		      s.metadata == "{\"w-b\":[]}" && s.transcriptionId.isEmpty());
	const SavedWorkspace *p = saved_find(saved_list(s), "w-p");
	check("the one left keeps its state", p && p->transcriptionId == "t-p" && p->apiKey == "k-p");
	check("switch to an unknown one: nothing changes", !saved_switch(s, "w-x") && s.workspace.id == "w-b");

	// The same workspace signed in to again: one entry, the new key.
	sign_in(s, "w-a", "Alpha", "k-a2");
	check("signed in again: updated, not doubled",
	      saved_list(s).size() == 3 && saved_find(saved_list(s), "w-a")->apiKey == "k-a2");

	SavedWorkspace gone;
	check("the one in use cannot be removed", !saved_forget(s, "w-a"));
	check("another one removed", saved_forget(s, "w-b", &gone) && gone.apiKey == "k-b");
	check("removed from the list", ids(saved_list(s)) == (QStringList{"w-p", "w-a"}));

	const QString json = saved_to_json(saved_list(s));
	Settings r;
	r.saved = saved_from_json(json);
	check("read back", ids(saved_list(r)) == (QStringList{"w-p", "w-a"}) &&
				   saved_find(r.saved, "w-p")->transcriptionId == "t-p" &&
				   saved_find(r.saved, "w-a")->metadata == "{\"w-a\":[]}");
	check("an entry without a key is dropped",
	      saved_from_json(R"([{"id":"w1","name":"x"},{"id":"w2","apiKey":"k"}])").size() == 1);
	check("an older entry counts as Connect", saved_from_json(R"([{"id":"w1","apiKey":"k"}])")[0].viaConnect);

	check("signed out of the one in use: the next one", saved_leave(s) && s.workspace.id == "w-p" && s.apiKey == "k-p");
	check("the one left is gone", ids(saved_list(s)) == QStringList{"w-p"});
	check("the last one signed out of: none left", !saved_leave(s) && s.saved.isEmpty());

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}

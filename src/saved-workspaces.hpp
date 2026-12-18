#pragma once

#include "settings.hpp"

// The workspaces this OBS has signed in to, as the iPhone app keeps them:
// each with its key and what the plugin keeps for that workspace alone (its
// stream key, transcription, broadcast and metadata). Switching puts a saved
// one in use as it was left; nothing is revoked until it is signed out of
// or removed. QtCore only (tests/saved-workspaces-test.cpp).

// The workspace in use, as an entry.
SavedWorkspace saved_current(const Settings &s);
// Puts `w` in use: the fields of `s` that belong to a workspace become its.
void saved_restore(Settings &s, const SavedWorkspace &w);
// The fields of `s` that belong to a workspace, emptied: for a workspace
// signed in to for the first time.
void saved_clear(Settings &s);
// The list with the workspace in use as it is now (added when new): the
// personal workspace first, then by name. A key whose workspace VocalStack
// never named has no entry.
QList<SavedWorkspace> saved_list(const Settings &s);
// The saved workspace `id`, or null.
const SavedWorkspace *saved_find(const QList<SavedWorkspace> &list, const QString &id);
// Puts the saved workspace `id` in use, the one in use kept as it is now.
// False, and nothing changed, when there is no such entry.
bool saved_switch(Settings &s, const QString &id);
// Takes `id` out of the list (never the one in use); `gone` gets it, to
// revoke its key. False when there was none.
bool saved_forget(Settings &s, const QString &id, SavedWorkspace *gone = nullptr);
// The workspace in use is signed out of: taken out of the list, and the
// first one left put in use (true). False when none is left; the fields of
// `s` are then the old workspace's still, for signedOut().
bool saved_leave(Settings &s);

QString saved_to_json(const QList<SavedWorkspace> &list);
QList<SavedWorkspace> saved_from_json(const QString &json);

#pragma once

#include <QList>
#include <QPair>
#include <QString>

// The interface in OBS's language.
//
// Every string is written in English where it is used (tr("Start captions"),
// counted("1 hour", "%n hours", n)) and looked up, by that English text, in
// data/translations/<OBS locale>.json: a table of English text to its
// translation, or, for a string that counts something, to one text per
// plural form of the language (src/plural.hpp):
//
//     "Start captions": "Начать субтитры",
//     "%n hours": { "one": "%n час", "few": "%n часа", "many": "%n часов" }
//
// A word that is two in some languages says which it is, tr("Name", "of a
// transcript"), and is "Name|of a transcript" in the files.
//
// A string the file has not shows in English. In an English OBS no file is
// read and nothing here is installed. tests/translations/check.py holds the
// files to the source; tests/translations/english.json has a note on every
// string for whoever translates it.
//
// The few texts OBS asks the plugin for by key (the dock's title, the
// hotkeys, the sources' properties) are in data/locale/<OBS locale>.ini, as
// for any OBS plugin.

// When the plugin loads, before anything is built: `locale` is OBS's own
// (obs_get_locale(): "ru-RU", "pt-BR", "zh-TW"), `dataFolder` the plugin's
// data folder. A locale with no file of its own takes its language's
// ("fil-PH" reads tl-PH.json), or English.
void install_translations(const QString &locale, const QString &dataFolder);
// When the plugin unloads: nothing of it may stay with the application.
void remove_translations();
// The locale whose file is in use ("ru-RU"); empty in English.
QString translations_locale();

// Whether the interface's language is written right to left (Arabic,
// Hebrew, Persian, Urdu), whichever way OBS lays its window out.
bool reads_right_to_left();
// Whether the interface's script joins its letters (Arabic, Persian, Urdu;
// Hindi, Marathi, Nepali and Bengali, under their headline): space set
// between letters, as the small headings have, would pull them apart.
bool letters_join();
// The space between a heading's letters: `px`, or none where they join.
double letter_space(double px);

// A heading's words before a font draws them in capitals, in the three
// languages whose capitals Qt's own upper-casing gets wrong: Turkish and
// Azerbaijani (i is İ, ı is I) and Greek (capitals take no accent). They
// come back in capitals, written right; any other language's as they are.
QString for_capitals(const QString &text);

// A language's name as VocalStack lists it ("Spanish"), in the interface's
// language.
QString language_name(const QString &english);
// (name, code) pairs by name, as the interface's language orders its
// alphabet (Árabe before Búlgaro); in English as they always were.
void sort_by_name(QList<QPair<QString, QString>> &languages);

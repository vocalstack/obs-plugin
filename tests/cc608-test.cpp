// CC's characters and languages (src/cc608.cpp), checked against OBS's own
// libcaption encoder. Run with tests/run.sh.
#include "../src/cc608.hpp"

#include <QList>
#include <QString>
#include <cstdint>
#include <cstdio>

extern "C" uint16_t _eia608_from_utf8(const char *s);

static int failures = 0;
static void check(const char *what, bool ok)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

static bool whole(const char *utf8)
{
	return cc608_dropped_share(QString::fromUtf8(utf8)) == 0.0;
}

int main()
{
	// The table is libcaption's, code point for code point (all of the BMP).
	int differ = 0;
	for (char32_t cp = 0x20; cp < 0xFFFE; cp++) {
		if (cp >= 0xD800 && cp < 0xE000)
			continue;
		const QByteArray utf8 = QString::fromUcs4(&cp, 1).toUtf8();
		const bool lib = _eia608_from_utf8(utf8.constData()) != 0;
		if (lib != cc608_encodable(cp)) {
			if (differ++ < 5)
				std::printf("     U+%04X: libcaption %d, ours %d\n", unsigned(cp), lib, cc608_encodable(cp));
		}
	}
	check("the table matches libcaption for every BMP character", differ == 0);

	// Every language called Full keeps its letters.
	struct Sample {
		const char *code, *text;
	} full[] = {{"en", "The quick brown fox jumps over the lazy dog"},
		    {"es", "¿Qué pasó? ¡Él añadió más jamón y pingüino!"},
		    {"fr", "À l'école, où est le garçon? Très bien, ça marche. Noël, maïs"},
		    {"de", "Fünf große Äpfel, Öl und Übermut, süß"},
		    {"it", "Più perché così città è già lì però"},
		    {"pt", "Não, ação, coração, você, avó, à tarde, pôr"},
		    {"nl", "Één reünie, ruïne, café"},
		    {"sv", "Åsa äter rökt ål på ön"},
		    {"fi", "Hyvää päivää, öljy ja äiti"},
		    {"ga", "Dia duit, conas atá tú? Tá mé go maith, é ó ú í"},
		    {"af", "Hy sê nee, môre is ook 'n dag, wêreld, reën"},
		    {"id", "Selamat pagi, apa kabar"},
		    {"sq", "Mirëdita, si jeni? Çdo ditë është e bukur"},
		    {"la", "Gallia est omnis divisa in partes tres"},
		    {"lb", "Moien, wéi geet et? Ech sinn ënnerwee, Mëttwoch, Kéis, Bréiwer"},
		    {"br", "Demat, penaos emañ ar bed? Ur c'hêr, ar mor, ar c'hoad, tud, gêr, ùn, Leün"},
		    {"ht", "Bonjou, kijan ou ye? Mwen la, mèsi, frè, pòt, bò"},
		    {"mg", "Manao ahoana ianao? Tsara ô, mandrosoa, Antananarivo, tôkony, àry"},
		    {"sn", "Mhoro, makadii? Ndiripo, ndatenda"}};
	for (const Sample &s : full) {
		char what[80];
		std::snprintf(what, sizeof what, "%s is Full and keeps every letter", s.code);
		check(what, cc_support(s.code) == CcSupport::Full && whole(s.text));
	}

	// Partial: real letters drop.
	Sample partial[] = {{"pl", "Dzień dobry, jak się masz w Łodzi"},
			    {"cs", "Příliš žluťoučký kůň"},
			    {"sk", "Ďateľ, ľad, ŕ"},
			    {"tr", "Şişli'de ığdır"},
			    {"ro", "Șapte țări"},
			    {"hu", "Árvíztűrő tükörfúrógép"},
			    {"vi", "Tiếng Việt"},
			    {"is", "Þetta er ð"},
			    {"lt", "Ąžuolas"},
			    {"lv", "Ģimene, ķēde"},
			    {"et", "Šokolaad, žürii"},
			    {"da", "Æble og rødgrød"},
			    {"no", "Blåbær"},
			    {"ca", "Col·lecció"}};
	for (const Sample &s : partial) {
		char what[80];
		std::snprintf(what, sizeof what, "%s is Partial and drops some letters", s.code);
		const double d = cc608_dropped_share(QString::fromUtf8(s.text));
		check(what, cc_support(s.code) == CcSupport::Partial && d > 0.0 && d < 0.5);
	}

	// None: nearly everything drops.
	Sample none[] = {{"ja", "こんにちは世界"},    {"zh", "你好世界"},       {"ko", "안녕하세요"},
			 {"ru", "Привет, мир"},        {"uk", "Привіт, світ"},   {"ar", "مرحبا بالعالم"},
			 {"he", "שלום עולם"},          {"hi", "नमस्ते दुनिया"},       {"th", "สวัสดีชาวโลก"},
			 {"el", "Γειά σου κόσμε"}};
	for (const Sample &s : none) {
		char what[80];
		std::snprintf(what, sizeof what, "%s is None and CC drops most of it", s.code);
		check(what, cc_support(s.code) == CcSupport::None &&
				    cc608_dropped_share(QString::fromUtf8(s.text)) > 0.8);
	}

	check("region subtags: pt-BR is Full", cc_support("pt-BR") == CcSupport::Full);
	check("region subtags: zh-Hans is None", cc_support("zh-Hans") == CcSupport::None);
	check("region subtags: en_GB is Full", cc_support("en_GB") == CcSupport::Full);
	check("case: JA is None", cc_support("JA") == CcSupport::None);
	check("unknown code may drop letters", cc_support("xx") == CcSupport::Partial);
	check("empty code may drop letters", cc_support("") == CcSupport::Partial);
	check("empty text drops nothing", cc608_dropped_share(QString()) == 0.0);
	check("spaces are not counted", cc608_dropped_share(QStringLiteral("   ")) == 0.0);
	check("half dropped", cc608_dropped_share(QString::fromUtf8("ab日本")) == 0.5);
	// What CC would show of a caption in a script it has no letters for is
	// not a caption: it is not sent.
	check("Russian is unreadable", cc608_unreadable(QString::fromUtf8("Около 5 градусов ниже нуля.")));
	check("Japanese is unreadable", cc608_unreadable(QString::fromUtf8("今日は 9:15 に出発します。")));
	check("English is readable", !cc608_unreadable(QStringLiteral("The ferry leaves at 9:15.")));
	check("Polish with a few dropped letters is readable",
	      !cc608_unreadable(QString::fromUtf8("Prom odpływa o dziewiątej piętnaście, proszę się nie spóźnić.")));
	check("half dropped is still sent", !cc608_unreadable(QString::fromUtf8("ab日本")));
	check("a blank is readable", !cc608_unreadable(QStringLiteral(" ")));
	check("mostly another script is unreadable", cc608_unreadable(QString::fromUtf8("Привет, John")));
	// Figures do not make a caption readable: its letters decide.
	check("Russian with many figures is unreadable",
	      cc608_unreadable(QString::fromUtf8("Счёт 3:2, 45 минута, 2024 год, 100%")));
	check("figures alone are readable", !cc608_unreadable(QStringLiteral("3:2, 45, 2024, 100%")));
	check("English with figures is readable", !cc608_unreadable(QStringLiteral("The score is 3:2 after 45 minutes.")));
	check("a few foreign letters among English are readable",
	      !cc608_unreadable(QString::fromUtf8("He said привет and then left the room.")));

	// What is sent: every character is one CC has, or OBS cuts the row there.
	struct Sent {
		const char *code, *text, *sent;
	} sent[] = {{"pl", "Dzień dobry, jak się masz w Łodzi?", "Dzien dobry, jak sie masz w Lodzi?"},
		    {"cs", "Dobrý večer, vítejte, příliš žluťoučký kůň", "Dobry vecer, vítejte, prílis zlutoucky kun"},
		    {"sk", "Ďateľ, ľad, ŕ", "Datel, lad, r"},
		    {"tr", "Günaydın arkadaşlar, İğdır", "Günaydin arkadaslar, Igdir"},
		    {"ro", "Șapte țări, ştiu", "Sapte tari, stiu"},
		    {"hu", "Árvíztűrő tükörfúrógép", "Árvízturo tükörfúrógép"},
		    {"vi", "Tiếng Việt, mọi người đều", "Tiêng Viêt, moi nguòi dêu"},
		    {"is", "Þetta er það, góðan daginn, æ", "Thetta er thad, gódan daginn, ae"},
		    {"lt", "Ąžuolas ėjo", "Azuolas ejo"},
		    {"lv", "Ģimene, ķēde", "Gimene, kede"},
		    {"et", "Šokolaad, žürii", "Sokolaad, zürii"},
		    {"hr", "Čaša, đak, ćevapi, žega", "Casa, dak, cevapi, zega"},
		    {"az", "Hər şey yaxşıdır", "Her sey yaxsidir"},
		    {"da", "Det er lige begyndt, vær med", "Det er lige begyndt, vaer med"},
		    {"no", "Blåbær", "Blåbaer"},
		    {"ca", "Una col·lecció", "Una col.lecció"},
		    {"cy", "Dŵr a tŷ", "Dwr a ty"},
		    {"fr", "Merci, ma sœur arrive", "Merci, ma soeur arrive"},
		    {"en", "See you later… and – 20 €", "See you later... and - 20 EUR"},
		    {"es", "¿Qué pasó? Mañana", "¿Qué pasó? Mañana"},
		    {"de", "„Schöne Grüße“", "\"Schöne Grüße“"},
		    {"mixed", "He said привет and left 👋 now", "He said  and left  now"}};
	for (const Sent &s : sent) {
		char what[80];
		std::snprintf(what, sizeof what, "%s: letters CC lacks go as the nearest it has", s.code);
		const QString got = cc608_text(QString::fromUtf8(s.text));
		check(what, got == QString::fromUtf8(s.sent) && cc608_dropped_share(got) == 0.0);
		if (got != QString::fromUtf8(s.sent))
			std::printf("     %s\n", got.toUtf8().constData());
	}
	int unsendable = 0, changedOnes = 0;
	for (char32_t cp = 0x20; cp < 0xFFFE; cp++) {
		if (cp >= 0xD800 && cp < 0xE000)
			continue;
		const QString one = QString::fromUcs4(&cp, 1);
		const QString got = cc608_text(one);
		for (char32_t c : got.toUcs4())
			unsendable += _eia608_from_utf8(QString::fromUcs4(&c, 1).toUtf8().constData()) == 0;
		changedOnes += cc608_encodable(cp) && got != one;
	}
	check("nothing sent is a character libcaption has none for", unsendable == 0);
	check("a character CC has is sent as it is", changedOnes == 0);
	int lost = 0;
	for (char32_t cp = 0x00C0; cp < 0x0180; cp++)
		lost += cc608_text(QString::fromUcs4(&cp, 1)).isEmpty();
	check("every European Latin letter arrives as something", lost == 0);

	// The live check: most of the last few captions dropped.
	CcDropWatch w;
	check("starts not dropping", !w.dropping());
	check("German lines: not dropping", !w.add(QString::fromUtf8("Der Karpfen beißt jetzt richtig gut")) && !w.dropping());
	check("one Japanese line among German: not yet", !w.add(QString::fromUtf8("こんにちは")) && !w.dropping());
	w.add(QString::fromUtf8("今日はいい天気ですね"));
	check("German still outweighs it: not yet", !w.dropping());
	bool changed = false;
	for (int i = 0; i < 2 && !changed; i++)
		changed = w.add(QString::fromUtf8("配信を見てくれてありがとう"));
	check("most characters of the last lines dropped: dropping", changed && w.dropping());
	for (int i = 0; i < 4; i++)
		w.add(QString::fromUtf8("Back to English words here"));
	check("English again: stops", !w.dropping());
	w.reset();
	check("short noise is not enough", !w.add(QString::fromUtf8("日本")) && !w.dropping());
	check("empty lines are ignored", !w.add(QStringLiteral("   ")));
	CcDropWatch p;
	for (int i = 0; i < 5; i++)
		p.add(QString::fromUtf8("Dzień dobry, jak się masz"));
	check("Polish (a few letters): not dropping", !p.dropping());

	std::printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}

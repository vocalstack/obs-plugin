#include "silence.hpp"

#include "counted.hpp"

#include <QCoreApplication>
#include <QtMath>

static QString tr(const char *text)
{
	return QCoreApplication::translate("Silence", text);
}

QString silence_span(double seconds)
{
	const int s = qMax(1, int(qCeil(seconds)));
	if (s <= 60)
		return tr("%1 s").arg(s);
	if (s % 3600 == 0)
		return counted("1 hour", "%n hours", s / 3600);
	return tr("%1 min").arg((s + 59) / 60);
}

QString Silence::onFrame(const QJsonObject &f)
{
	if (f.value("maxSilenceS").isDouble())
		limitS = f.value("maxSilenceS").toInt();
	if (f.value("type").toString() != "recording.silence")
		return QString();
	const double silent = f.value("silentS").toDouble();
	if (f.value("endsInS").isDouble()) {
		// It will end, not pause: the limit is how long it was silent plus
		// what is left, when no frame said it.
		const double ends = f.value("endsInS").toDouble();
		if (limitS <= 0)
			limitS = int(qRound((silent + ends) / 60.0) * 60);
		return tr("No speech: ends in %1.").arg(silence_span(ends));
	}
	return tr("No speech for %1. Pausing in %2.").arg(silence_span(silent), silence_span(f.value("pausesInS").toDouble()));
}

QString Silence::endedText() const
{
	if (limitS > 0)
		return tr("Stopped: no speech for %1.").arg(silence_span(limitS));
	return tr("Stopped: no speech for a long time.");
}

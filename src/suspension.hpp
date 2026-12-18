#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QUrl>

// Why VocalStack suspended the account, from its 403 "suspended" body:
// { code, message, data: { details: { reason, reasonText, suspendedAt,
// contact } } }. An older body has no details: only the message.
struct Suspension {
	// The API's message; empty when it gave none.
	QString message;
	// The reason's code (adult_content, payment_dispute, other…) and its
	// plain words; empty when the suspension has no code.
	QString reason, reasonText;

	static QString supportEmail() { return QStringLiteral("support@vocalstack.com"); }

	static Suspension from(const QJsonDocument &body)
	{
		const QJsonObject o = body.object();
		const QJsonObject d = o.value("data").toObject().value("details").toObject();
		Suspension s;
		s.message = o.value("message").toString().trimmed();
		s.reason = d.value("reason").toString().trimmed();
		s.reasonText = d.value("reasonText").toString().trimmed();
		return s;
	}

	QString subject() const
	{
		return reason.isEmpty() ? QStringLiteral("Suspended account review")
					: QStringLiteral("Suspended account review (%1)").arg(reason);
	}

	// The email to support: who asks (the account, the workspace when it
	// is not the personal one) and the reason's code, each when known.
	QString mailBody(const QString &account, const QString &workspace) const
	{
		QString b = QStringLiteral("Please review the suspension of my VocalStack account.\n\n");
		if (!account.trimmed().isEmpty())
			b += QStringLiteral("Account: %1\n").arg(account.trimmed());
		if (!workspace.trimmed().isEmpty())
			b += QStringLiteral("Workspace: %1\n").arg(workspace.trimmed());
		if (!reason.isEmpty())
			b += QStringLiteral("Reason code: %1\n").arg(reason);
		return b;
	}

	QUrl mailto(const QString &account, const QString &workspace) const
	{
		return QUrl(QStringLiteral("mailto:") + supportEmail() + QStringLiteral("?subject=") +
				    QString::fromLatin1(QUrl::toPercentEncoding(subject())) + QStringLiteral("&body=") +
				    QString::fromLatin1(QUrl::toPercentEncoding(mailBody(account, workspace))),
			    QUrl::StrictMode);
	}
};

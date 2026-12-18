#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPair>
#include <QTimer>
#include <QUrl>

#include <curl/curl.h>

class QSocketNotifier;

// A WebSocket client (RFC 6455) for the caption feed. libcurl makes the
// connection (TLS included, see net.hpp); OBS ships no QtWebSockets. Text frames in, text frames
// out, pings answered and sent; no extensions.
class WebSocket : public QObject {
	Q_OBJECT

public:
	explicit WebSocket(QObject *parent = nullptr);
	~WebSocket() override;

	// `wss://` or `ws://`; `headers` ride the opening handshake.
	void open(const QUrl &url, const QList<QPair<QByteArray, QByteArray>> &headers);
	void close();
	void sendText(const QString &text);
	bool isOpen() const { return state == State::Open; }
	// The HTTP status the server refused the last handshake with (401: the
	// key no longer works); 0 when it was not refused.
	int refusedStatus() const { return refused; }

signals:
	void opened();
	void textMessage(const QString &text);
	// The socket is gone; `reason` says why when it was not close().
	// `code`: the server's close code when it closed the socket, else 0.
	void closed(const QString &reason, int code);

private:
	enum class State { Closed, Handshake, Open };

	void onConnected();
	void onReadyRead();
	void write(const QByteArray &data);
	void flush();
	void disconnected();
	// Drops the connection without a word.
	void teardown();
	void readFrames();
	void sendFrame(quint8 opcode, const QByteArray &payload);
	void fail(const QString &reason, int code = 0);

	CURL *easy = nullptr;
	QSocketNotifier *readable = nullptr, *writable = nullptr;
	QByteArray outgoing;
	QTimer ping;
	State state = State::Closed;
	QUrl url;
	QList<QPair<QByteArray, QByteArray>> headers;
	QByteArray accept, buffer, message;
	bool closing = false;
	int refused = 0;
};

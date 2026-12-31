#pragma once
//
// SimbadClient — which SIMBAD server to use this session, with failover.
//
// A lookup opens a SIMBAD page in the browser, so a dead server used to show
// as a browser error with no way back. The servers known here are the main
// site and its official mirrors (listed on https://cds.unistra.fr/); all
// answer the same URLs. The main server is probed ONCE per session; if it
// does not answer, the mirrors are asked together and the first that answers
// is kept until the app quits — no probing after that.
//
// The client holds no interface text: it reports what happened through
// signals and the window words the messages.
//
#include <QByteArray>
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>

class QNetworkAccessManager;

namespace astro {

class SimbadClient : public QObject {
    Q_OBJECT
public:
    explicit SimbadClient(QObject* parent = nullptr);

    // `then` receives the index of the server to use, or -1 when none
    // answers. Immediate once a server has been chosen; otherwise the
    // servers are probed first (probing(), then settled()).
    void withServer(std::function<void(int)> then);

    // The server list: index 0 is the main site, the rest are mirrors.
    static int serverCount();
    static const char* host(int ix);     // "" when ix is out of range
    static const char* label(int ix);    // "" when ix is out of range

    // Pure pieces, exposed for tests (no network involved).
    // Coordinate (cone) query page around a position, on server ix.
    static QUrl coneUrl(int ix, double raDeg, double decDeg, double radiusArcmin);
    // Up = a 200 that is the service, not a maintenance notice served in its
    // place (the 2026 outage answered 404 "Page unavailable"). `head` is the
    // start of the reply body.
    static bool answerIsUp(bool networkOk, int httpStatus, const QByteArray& head);

signals:
    void probing();                         // a probe round starts
    void settled(int ix);                   // its outcome: the server kept, or -1
    void diagnostic(const QString& line);   // one line per probe and per outcome

protected:
    // Ask server ix whether it is up: then(ix) if so, then(-1) if not.
    // Virtual so that tests can stand in for the network.
    virtual void probe(int ix, std::function<void(int)> then);

private:
    QNetworkAccessManager* m_net = nullptr;   // created on the first probe
    int m_ix = -1;                            // server kept for the session; -1 = not chosen yet
};

} // namespace astro

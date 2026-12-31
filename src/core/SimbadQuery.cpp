#include "core/SimbadQuery.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <memory>

namespace astro {

namespace {
struct SimbadServer { const char* host; const char* label; };
const SimbadServer kServers[] = {
    { "simbad.cds.unistra.fr",  "CDS Strasbourg" },
    { "simbad.cfa.harvard.edu", "CfA Harvard" },
    { "simbad.idia.ac.za",      "IDIA South Africa" },
};
constexpr int kCount = int(sizeof kServers / sizeof kServers[0]);
} // namespace

SimbadClient::SimbadClient(QObject* parent) : QObject(parent) {}

int SimbadClient::serverCount() { return kCount; }

const char* SimbadClient::host(int ix) {
    return ix >= 0 && ix < kCount ? kServers[ix].host : "";
}

const char* SimbadClient::label(int ix) {
    return ix >= 0 && ix < kCount ? kServers[ix].label : "";
}

QUrl SimbadClient::coneUrl(int ix, double raDeg, double decDeg, double radiusArcmin) {
    QUrl url(QStringLiteral("https://%1/simbad/sim-coo").arg(QLatin1String(host(ix))));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("Coord"), QStringLiteral("%1 %2")
        .arg(raDeg, 0, 'f', 6).arg(decDeg, 0, 'f', 6));
    q.addQueryItem(QStringLiteral("Radius"), QString::number(radiusArcmin, 'f', 2));
    q.addQueryItem(QStringLiteral("Radius.unit"), QStringLiteral("arcmin"));
    url.setQuery(q);
    return url;
}

bool SimbadClient::answerIsUp(bool networkOk, int httpStatus, const QByteArray& head) {
    return networkOk && httpStatus == 200 && !head.contains("Page unavailable");
}

void SimbadClient::probe(int ix, std::function<void(int)> then) {
    if (ix < 0 || ix >= kCount) { then(-1); return; }
    if (!m_net) m_net = new QNetworkAccessManager(this);
    QNetworkRequest req{ QUrl(QStringLiteral("https://%1/simbad/")
                                  .arg(QLatin1String(kServers[ix].host))) };
    req.setTransferTimeout(8000);
    QNetworkReply* r = m_net->get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, ix, then] {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool netOk = r->error() == QNetworkReply::NoError;
        const bool ok = answerIsUp(netOk, status, r->read(4096));
        emit diagnostic(QStringLiteral("simbad probe %1: HTTP %2, %3%4")
            .arg(QLatin1String(kServers[ix].host)).arg(status)
            .arg(netOk ? QStringLiteral("no error") : r->errorString(),
                 ok ? QStringLiteral(" -> up") : QStringLiteral(" -> down")));
        then(ok ? ix : -1);
    });
}

void SimbadClient::withServer(std::function<void(int)> then) {
    if (m_ix >= 0) { then(m_ix); return; }
    emit probing();
    auto settle = [this, then](int ix) {
        if (ix >= 0) m_ix = ix;                    // kept until the app quits
        emit settled(ix);
        emit diagnostic(QStringLiteral("simbad server: %1")
            .arg(ix < 0 ? QStringLiteral("none") : QLatin1String(kServers[ix].host)));
        then(ix);
    };
    // The main site first, alone: when it answers, nothing else is asked.
    // When it does not, the mirrors are asked TOGETHER and the first to
    // answer wins — a mirror that hangs must not make the user wait out its
    // timeout before a healthy one is considered.
    probe(0, [this, settle](int ix) {
        if (ix == 0) { settle(0); return; }
        auto decided = std::make_shared<bool>(false);
        auto pending = std::make_shared<int>(kCount - 1);
        if (*pending <= 0) { settle(-1); return; }
        for (int m = 1; m < kCount; ++m)
            probe(m, [settle, decided, pending](int got) {
                --*pending;
                if (*decided) return;
                if (got >= 0) { *decided = true; settle(got); }
                else if (*pending == 0) { *decided = true; settle(-1); }
            });
    });
}

} // namespace astro

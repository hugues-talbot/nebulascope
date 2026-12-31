// SimbadQuery tests — the pure pieces (URL, the "is it up" rule, the server
// list) and the failover logic, with the probe replaced by a scripted one.
// No network is ever touched in CI.
#include "nstest.h"
#include "core/SimbadQuery.h"
#include <QStringList>
#include <QUrlQuery>
#include <set>
#include <utility>
#include <vector>

using namespace astro;

namespace {

// Stands in for the network: servers in `up` answer, the others do not.
// With `hold` set, answers wait until release() so that a test chooses the
// order in which the servers reply.
class ScriptedSimbad : public SimbadClient {
public:
    std::set<int> up;
    bool hold = false;
    std::vector<int> asked;                                    // every probe, in order
    std::vector<std::pair<int, std::function<void(int)>>> held;

    void release(int ix) {
        for (size_t i = 0; i < held.size(); ++i)
            if (held[i].first == ix) {
                auto then = held[i].second;
                held.erase(held.begin() + long(i));
                then(up.count(ix) ? ix : -1);
                return;
            }
    }

protected:
    void probe(int ix, std::function<void(int)> then) override {
        asked.push_back(ix);
        if (hold) held.push_back({ix, then});
        else then(up.count(ix) ? ix : -1);
    }
};

// What the window would see: "probing", "settled N", in order.
QStringList* record(ScriptedSimbad& s) {
    auto* log = new QStringList;
    QObject::connect(&s, &SimbadClient::probing, &s, [log] { log->append(QStringLiteral("probing")); });
    QObject::connect(&s, &SimbadClient::settled, &s, [log](int ix) {
        log->append(QStringLiteral("settled %1").arg(ix)); });
    return log;
}

} // namespace

NS_TEST(simbad_server_list) {
    NS_CHECK(SimbadClient::serverCount() == 3);
    NS_CHECK(QLatin1String(SimbadClient::host(0)) == QLatin1String("simbad.cds.unistra.fr"));
    NS_CHECK(QLatin1String(SimbadClient::label(0)) == QLatin1String("CDS Strasbourg"));
    NS_CHECK(QLatin1String(SimbadClient::host(-1)) == QLatin1String(""));
    NS_CHECK(QLatin1String(SimbadClient::label(SimbadClient::serverCount())) == QLatin1String(""));
}

NS_TEST(simbad_cone_url) {
    const QUrl u = SimbadClient::coneUrl(1, 83.8220833, -5.3911111, 2.0);
    NS_CHECK(u.scheme() == QLatin1String("https"));
    NS_CHECK(u.host() == QLatin1String("simbad.cfa.harvard.edu"));
    NS_CHECK(u.path() == QLatin1String("/simbad/sim-coo"));
    const QUrlQuery q(u);
    NS_CHECK(q.queryItemValue(QStringLiteral("Coord"), QUrl::FullyDecoded)
             == QLatin1String("83.822083 -5.391111"));
    NS_CHECK(q.queryItemValue(QStringLiteral("Radius")) == QLatin1String("2.00"));
    NS_CHECK(q.queryItemValue(QStringLiteral("Radius.unit")) == QLatin1String("arcmin"));
}

NS_TEST(simbad_answer_is_up) {
    NS_CHECK(SimbadClient::answerIsUp(true, 200, "<html>SIMBAD Astronomical Database"));
    NS_CHECK(!SimbadClient::answerIsUp(false, 200, "<html>"));             // transport error
    NS_CHECK(!SimbadClient::answerIsUp(true, 404, "Page unavailable"));    // the 2026 outage
    NS_CHECK(!SimbadClient::answerIsUp(true, 200, "<h1>Page unavailable</h1>"));
    NS_CHECK(!SimbadClient::answerIsUp(true, 503, ""));
}

NS_TEST(simbad_main_up_asks_nothing_else) {
    ScriptedSimbad s;
    s.up = {0, 1, 2};
    QStringList* log = record(s);
    int got = -9, calls = 0;
    s.withServer([&](int ix) { got = ix; ++calls; });
    NS_CHECK(got == 0 && calls == 1);
    NS_CHECK(s.asked == std::vector<int>({0}));
    NS_CHECK(*log == QStringList({QStringLiteral("probing"), QStringLiteral("settled 0")}));
    delete log;
}

NS_TEST(simbad_choice_kept_for_the_session) {
    ScriptedSimbad s;
    s.up = {0};
    int got = -9;
    s.withServer([&](int ix) { got = ix; });
    QStringList* log = record(s);
    s.up.clear();                                  // the server dies later: not asked again
    got = -9;
    s.withServer([&](int ix) { got = ix; });
    NS_CHECK(got == 0);
    NS_CHECK(s.asked == std::vector<int>({0}));
    NS_CHECK(log->isEmpty());                      // no message for a kept choice
    delete log;
}

NS_TEST(simbad_mirror_when_main_is_down) {
    ScriptedSimbad s;
    s.up = {2};
    QStringList* log = record(s);
    int got = -9, calls = 0;
    s.withServer([&](int ix) { got = ix; ++calls; });
    NS_CHECK(got == 2 && calls == 1);
    NS_CHECK(s.asked == std::vector<int>({0, 1, 2}));
    NS_CHECK(*log == QStringList({QStringLiteral("probing"), QStringLiteral("settled 2")}));
    delete log;
}

NS_TEST(simbad_first_mirror_to_answer_wins) {
    // Both mirrors are up; the second one replies first. It is kept, and the
    // late reply of the other changes nothing.
    ScriptedSimbad s;
    s.up = {1, 2};
    s.hold = true;
    QStringList* log = record(s);
    int got = -9, calls = 0;
    s.withServer([&](int ix) { got = ix; ++calls; });
    NS_CHECK(calls == 0);
    s.release(0);                                  // main site: down
    NS_CHECK(calls == 0);                          // mirrors asked together, none has replied
    NS_CHECK(s.asked == std::vector<int>({0, 1, 2}));
    s.release(2);
    NS_CHECK(got == 2 && calls == 1);
    s.release(1);
    NS_CHECK(got == 2 && calls == 1);
    NS_CHECK(*log == QStringList({QStringLiteral("probing"), QStringLiteral("settled 2")}));
    delete log;
}

NS_TEST(simbad_slow_dead_mirror_does_not_block) {
    // One mirror is dead and replies last (its timeout): the healthy one is
    // used as soon as it answers.
    ScriptedSimbad s;
    s.up = {1};
    s.hold = true;
    int got = -9, calls = 0;
    s.withServer([&](int ix) { got = ix; ++calls; });
    s.release(0);
    s.release(1);
    NS_CHECK(got == 1 && calls == 1);
    s.release(2);
    NS_CHECK(got == 1 && calls == 1);
}

NS_TEST(simbad_none_answers_and_is_asked_again) {
    ScriptedSimbad s;
    QStringList* log = record(s);
    int got = -9, calls = 0;
    s.withServer([&](int ix) { got = ix; ++calls; });
    NS_CHECK(got == -1 && calls == 1);
    NS_CHECK(*log == QStringList({QStringLiteral("probing"), QStringLiteral("settled -1")}));
    // A failure is not kept: the next lookup probes again and can succeed.
    s.up = {0};
    s.withServer([&](int ix) { got = ix; ++calls; });
    NS_CHECK(got == 0 && calls == 2);
    NS_CHECK(s.asked == std::vector<int>({0, 1, 2, 0}));
    delete log;
}

NS_TEST(simbad_diagnostic_names_the_outcome) {
    ScriptedSimbad s;
    s.up = {1};
    QStringList lines;
    QObject::connect(&s, &SimbadClient::diagnostic, &s, [&](const QString& l) { lines.append(l); });
    s.withServer([](int) {});
    NS_CHECK(lines == QStringList({QStringLiteral("simbad server: simbad.cfa.harvard.edu")}));
    ScriptedSimbad none;
    lines.clear();
    QObject::connect(&none, &SimbadClient::diagnostic, &none, [&](const QString& l) { lines.append(l); });
    none.withServer([](int) {});
    NS_CHECK(lines == QStringList({QStringLiteral("simbad server: none")}));
}
int main() { return nstest::runAll(); }

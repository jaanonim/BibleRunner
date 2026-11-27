#include <cstring>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include <QByteArray>
#include <QCoreApplication>
#include <QEventLoop>
#include <QHash>
#include <QIODevice>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrl>

import biblerunner.api;

namespace
{
    constexpr char APP_KEY[] = "test-app-key";

    // true when the tested code quit() the loop itself, false on timeout
    bool waitForEventLoop(QEventLoop &loop, int timeoutMs)
    {
        QTimer watchdog;
        watchdog.setSingleShot(true);
        watchdog.setInterval(timeoutMs);
        QObject::connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);
        watchdog.start();

        loop.exec();

        return watchdog.isActive();
    }

    // fabricated reply: a prepared status and body, no networking
    class StubReply final : public QNetworkReply
    {
    public:
        StubReply(QNetworkAccessManager::Operation op, const QNetworkRequest &request, int status,
                  QByteArray body, QObject *parent)
            : QNetworkReply(parent), body(std::move(body))
        {
            setUrl(request.url());
            setOperation(op);
            open(QIODevice::ReadOnly);
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
            setHeader(QNetworkRequest::ContentLengthHeader, body.size());
            // HTTP errors surface as transport errors, like with a real manager
            if (status != 200 && status != 204)
            {
                setError(QNetworkReply::UnknownContentError,
                         QStringLiteral("server replied: HTTP %1").arg(status));
            }
        }

        void finish() { Q_EMIT finished(); }

        void abort() final {}

    private:
        qint64 readData(char *data, qint64 maxSize) final
        {
            if (offset >= body.size())
            {
                return 0;
            }
            const qint64 count = qMin<qint64>(maxSize, body.size() - offset);
            std::memcpy(data, body.constData() + offset, static_cast<std::size_t>(count));
            offset += count;
            return count;
        }

        QByteArray body;
        qint64 offset = 0;
    };

    // hands out fabricated replies, records every request
    class StubNetwork final : public QNetworkAccessManager
    {
    public:
        struct RecordedRequest
        {
            QUrl url;
            QHash<QByteArray, QByteArray> headers; // lower case name -> value
        };

        // responses in queue order; a drained queue repeats the empty 200
        explicit StubNetwork(std::vector<std::pair<int, QByteArray>> responses = {},
                             QObject *parent = nullptr)
            : QNetworkAccessManager(parent), responses(std::move(responses))
        {
        }

        const RecordedRequest &request(int index) const { return requests.at(index); }
        int requestCount() const { return static_cast<int>(requests.size()); }

    protected:
        QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *) final
        {
            RecordedRequest &recorded = requests.emplace_back();
            recorded.url = request.url();
            for (const QByteArray &name : request.rawHeaderList())
            {
                recorded.headers.insert(name.toLower(), request.rawHeader(name));
            }

            const auto [status, body] = nextResponse();
            auto *reply = new StubReply(op, request, status, body, this);
            // queue finished() so it fires after the fetch connected
            QTimer::singleShot(0, reply, &StubReply::finish);
            return reply;
        }

    private:
        std::pair<int, QByteArray> nextResponse()
        {
            if (next < responses.size())
            {
                return responses[next++];
            }
            return {200, {}};
        }

        std::vector<std::pair<int, QByteArray>> responses;
        std::size_t next = 0;
        std::vector<RecordedRequest> requests;
    };

    // nullopt: done callback never fired within the timeout
    std::optional<LanguagesResult> runLanguages(StubNetwork &network)
    {
        QObject guard;
        QEventLoop loop;
        std::optional<LanguagesResult> result;
        fetchLanguages(&network, QLatin1String(APP_KEY), &guard,
                       [&result, &loop](LanguagesResult done)
                       {
                           result.emplace(std::move(done));
                           loop.quit();
                       });

        if (!waitForEventLoop(loop, 5000))
        {
            return std::nullopt;
        }
        return std::move(*result);
    }

    // nullopt: done callback never fired (cancelled walk)
    std::optional<BiblesResult> runBibles(StubNetwork &network,
                                          const std::function<bool()> &cancelled = [] { return false; },
                                          int timeoutMs = 5000)
    {
        QObject guard;
        QEventLoop loop;
        std::optional<BiblesResult> result;
        fetchBibles(&network, QLatin1String(APP_KEY), &guard, cancelled,
                    [&result, &loop](BiblesResult done)
                    {
                        result.emplace(std::move(done));
                        loop.quit();
                    });

        if (!waitForEventLoop(loop, timeoutMs))
        {
            return std::nullopt;
        }
        return std::move(*result);
    }
} // namespace

class ApiTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // QCoreApplication for QNetworkAccessManager and KConfig is provided by
    // QTEST_GUILESS_MAIN; the runtime dir only has to exist
    void initTestCase()
    {
        QVERIFY(tempDir.isValid());
        qputenv("XDG_RUNTIME_DIR", tempDir.path().toUtf8());
    }

    void languagesParsedFromResponse();
    void languagesHttpErrorReportsError();
    void biblesWalkFollowsPageTokens();
    void biblesSinglePageWithoutToken();
    void biblesCancelledWalkReportsNothing();
    void bibles204ReportsSuccessWithoutEntries();
    void biblesHttpErrorReportsError();
    void biblesNonJsonResponseReportsError();

private:
    QTemporaryDir tempDir;
};

void ApiTest::languagesParsedFromResponse()
{
    StubNetwork network({{200, QByteArrayLiteral(
                                       "{\"data\":["
                                       "{\"id\":\"eng\",\"localized_name\":\"English\"},"
                                       "{\"id\":\"deu\",\"localized_name\":\"German\"},"
                                       "{\"id\":\"frr\"}" // no name: kept with an empty name
                                       "]}")}});

    const std::optional<LanguagesResult> result = runLanguages(network);

    QVERIFY(result.has_value());
    QVERIFY(result->error.isEmpty());
    QCOMPARE(result->languages.size(), qsizetype(3));
    QCOMPARE(result->languages.value(QLatin1String("eng")).toString(), QStringLiteral("English"));
    QCOMPARE(result->languages.value(QLatin1String("deu")).toString(), QStringLiteral("German"));
    QCOMPARE(result->languages.value(QLatin1String("frr")).toString(), QString());

    // the request carries the API path, the app key and the JSON headers
    const StubNetwork::RecordedRequest &hit = network.request(0);
    QCOMPARE(hit.url.path(), QStringLiteral("/v1/languages"));
    QCOMPARE(hit.headers.value(QByteArrayLiteral("x-yvp-app-key")), QByteArray(APP_KEY));
    QCOMPARE(hit.headers.value(QByteArrayLiteral("accept")).toLower(),
             QByteArrayLiteral("application/json"));
    QCOMPARE(hit.headers.value(QByteArrayLiteral("accept-language")), QByteArrayLiteral("en"));
}

void ApiTest::languagesHttpErrorReportsError()
{
    StubNetwork network({{500, {}}});

    const std::optional<LanguagesResult> result = runLanguages(network);

    QVERIFY(result.has_value());
    QVERIFY(!result->error.isEmpty());
    QVERIFY(result->languages.isEmpty());
}

void ApiTest::biblesWalkFollowsPageTokens()
{
    StubNetwork network({
        {200, QByteArrayLiteral("{\"data\":["
                                "{\"id\":2095,\"title\":\"King Jim\",\"abbreviation\":\"KJ\",\"language_tag\":\"en\"},"
                                "{\"id\":\"3040\",\"title\":\"Some Standard Bible\",\"abbreviation\":\"SSB\",\"language_tag\":\"en\"}"
                                "],\"next_page_token\":\"cursor-2\"}")},
        {200, QByteArrayLiteral("{\"data\":["
                                "{\"id\":\"3012\",\"title\":\"Open Friendly Bible\",\"abbreviation\":\"OFB\",\"language_tag\":\"de\"}"
                                "]}")},
    });

    const std::optional<BiblesResult> result = runBibles(network);

    QVERIFY(result.has_value());
    QVERIFY(result->error.isEmpty());
    QCOMPARE(result->bibles.size(), qsizetype(3));
    // a JSON number id turns into its string form
    QCOMPARE(result->bibles[0].id, QStringLiteral("2095"));
    QCOMPARE(result->bibles[0].title, QStringLiteral("King Jim"));
    QCOMPARE(result->bibles[0].abbreviation, QStringLiteral("KJ"));
    QCOMPARE(result->bibles[0].languageTag, QStringLiteral("en"));
    QCOMPARE(result->bibles[1].id, QStringLiteral("3040"));
    QCOMPARE(result->bibles[2].id, QStringLiteral("3012"));

    // two pages, the second one requested via the page token
    QCOMPARE(network.requestCount(), 2);
    QCOMPARE(network.request(0).url.path(), QStringLiteral("/v1/bibles"));
    QVERIFY(network.request(1).url.query().contains(QLatin1String("page_token=cursor-2")));
}

void ApiTest::biblesSinglePageWithoutToken()
{
    StubNetwork network({{200, QByteArrayLiteral("{\"data\":[{\"id\":\"3040\"}]}")}});

    const std::optional<BiblesResult> result = runBibles(network);

    QVERIFY(result.has_value());
    QVERIFY(result->error.isEmpty());
    QCOMPARE(result->bibles.size(), qsizetype(1));
    QCOMPARE(result->bibles[0].id, QStringLiteral("3040"));
    QCOMPARE(network.requestCount(), 1);
    QCOMPARE(network.request(0).url.path(), QStringLiteral("/v1/bibles"));
}

void ApiTest::biblesCancelledWalkReportsNothing()
{
    StubNetwork network({{200, QByteArrayLiteral("{\"data\":[]}")}});

    // superseded generation: the walk stops silently, done never fires
    const std::optional<BiblesResult> result = runBibles(network, [] { return true; }, 1000);

    QVERIFY(!result.has_value());
    QCOMPARE(network.requestCount(), 1);
}

void ApiTest::bibles204ReportsSuccessWithoutEntries()
{
    StubNetwork network({{204, {}}});

    const std::optional<BiblesResult> result = runBibles(network);

    QVERIFY(result.has_value());
    QVERIFY(result->error.isEmpty());
    QVERIFY(result->bibles.isEmpty());
}

void ApiTest::biblesHttpErrorReportsError()
{
    StubNetwork network({{500, {}}});

    const std::optional<BiblesResult> result = runBibles(network);

    QVERIFY(result.has_value());
    QVERIFY(!result->error.isEmpty());
    QVERIFY(result->bibles.isEmpty());
}

void ApiTest::biblesNonJsonResponseReportsError()
{
    StubNetwork network({{200, QByteArrayLiteral("plain text, no json")}});

    const std::optional<BiblesResult> result = runBibles(network);

    QVERIFY(result.has_value());
    QVERIFY(result->error.contains(QLatin1String("unexpected")));
    QVERIFY(result->bibles.isEmpty());
}

QTEST_GUILESS_MAIN(ApiTest)

#include "test_api.moc"

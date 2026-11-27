#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>
#include <optional>

import biblerunner.cache;

#include "modules/catalog.h"

namespace
{
    CatalogCache sampleCatalog()
    {
        CatalogCache cache;
        cache.languages.insert(QLatin1String("eng"), QStringLiteral("English"));
        cache.languages.insert(QLatin1String("deu"), QStringLiteral("German"));
        cache.bibles.append(BibleEntry{QLatin1String("2095"), QStringLiteral("King James Version"),
                                       QLatin1String("KJV"), QLatin1String("eng")});
        cache.bibles.append(BibleEntry{QLatin1String("3040"), QStringLiteral("Open Friendly Bible"),
                                       QLatin1String("OFB"), QLatin1String("deu")});
        cache.fetchedAt = QDateTime::currentSecsSinceEpoch();
        return cache;
    }
} // namespace

class CacheTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // per-case XDG cache dir; QStandardPaths re-reads the env on every call,
    // so the fixture path and catalogCachePath() stay in sync
    void init()
    {
        tempDir = std::make_unique<QTemporaryDir>();
        QVERIFY(tempDir->isValid());
        qputenv("XDG_CACHE_HOME", tempDir->path().toUtf8());
    }

    void cleanup() { tempDir.reset(); }

    void emptyWithoutCacheFile();
    void writeThenReadRoundtrip();
    void readIgnoresIdlessEntries();
    void readToleratesCorruptOrUnusableFile();
    void stalenessRules();

private:
    QString catalogPath() const
    {
        return QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
               + QLatin1String("/biblerunner/catalog.json");
    }

    std::unique_ptr<QTemporaryDir> tempDir;
};

void CacheTest::emptyWithoutCacheFile()
{
    const CatalogCache cache = readCatalogCache();
    QVERIFY(cache.bibles.isEmpty());
    QVERIFY(cache.languages.isEmpty());
    QCOMPARE(cache.fetchedAt, qint64(0));
    QVERIFY(catalogCacheStale(cache));
}

void CacheTest::writeThenReadRoundtrip()
{
    const CatalogCache written = sampleCatalog();
    writeCatalogCache(written);
    QVERIFY(QFile::exists(catalogPath()));

    const CatalogCache cache = readCatalogCache();
    QCOMPARE(cache.bibles.size(), written.bibles.size());
    for (qsizetype i = 0; i < written.bibles.size(); ++i)
    {
        QCOMPARE(cache.bibles[i].id, written.bibles[i].id);
        QCOMPARE(cache.bibles[i].title, written.bibles[i].title);
        QCOMPARE(cache.bibles[i].abbreviation, written.bibles[i].abbreviation);
        QCOMPARE(cache.bibles[i].languageTag, written.bibles[i].languageTag);
    }
    QCOMPARE(cache.languages.size(), qsizetype(2));
    QCOMPARE(cache.languages.value(QLatin1String("eng")).toString(), QStringLiteral("English"));
    QCOMPARE(cache.languages.value(QLatin1String("deu")).toString(), QStringLiteral("German"));
    QCOMPARE(cache.fetchedAt, written.fetchedAt);
    // fresh timestamp from the sample: not stale
    QVERIFY(!catalogCacheStale(cache));
}

void CacheTest::readIgnoresIdlessEntries()
{
    CatalogCache written = sampleCatalog();
    written.bibles.prepend(BibleEntry{ {}, QStringLiteral("no id"), {}, {} });

    writeCatalogCache(written);

    const CatalogCache cache = readCatalogCache();
    QCOMPARE(cache.bibles.size(), qsizetype(2));
    QCOMPARE(cache.bibles[0].id, QStringLiteral("2095"));
}

void CacheTest::readToleratesCorruptOrUnusableFile()
{
    QVERIFY(QDir().mkpath(QFileInfo(catalogPath()).path()));
    {
        QFile file(catalogPath());
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("* not json *");
    }

    CatalogCache cache = readCatalogCache();
    QVERIFY(cache.bibles.isEmpty());
    QCOMPARE(cache.fetchedAt, qint64(0));

    // json, but without the bibles array
    {
        QFile file(catalogPath());
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("{\"fetched_at\": 123}");
    }

    cache = readCatalogCache();
    QVERIFY(cache.bibles.isEmpty());
    QCOMPARE(cache.fetchedAt, qint64(0));
}

void CacheTest::stalenessRules()
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    constexpr qint64 day = 24 * 3600;

    CatalogCache cache = sampleCatalog();

    // month old: stale
    cache.fetchedAt = now - (30 * day + 60);
    QVERIFY(catalogCacheStale(cache));

    // a day before the threshold: fresh
    cache.fetchedAt = now - (29 * day);
    QVERIFY(!catalogCacheStale(cache));

    // never fetched: stale, even with bibles
    cache.fetchedAt = 0;
    QVERIFY(catalogCacheStale(cache));

    // no bibles: stale, even when fresh
    cache.fetchedAt = now;
    cache.bibles.clear();
    QVERIFY(catalogCacheStale(cache));
}

QTEST_GUILESS_MAIN(CacheTest)

#include "test_cache.moc"

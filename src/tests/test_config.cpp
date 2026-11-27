#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

import biblerunner.config;

class ConfigTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // per-case XDG config dir; KSharedConfig caches by path, so a fresh
    // directory also gives a fresh krunnerrc
    void init()
    {
        tempDir = std::make_unique<QTemporaryDir>();
        QVERIFY(tempDir->isValid());
        qputenv("XDG_CONFIG_HOME", tempDir->path().toUtf8());
    }

    void cleanup() { tempDir.reset(); }

    void isConfiguredMatrix();
    void loadUnconfiguredDefaults();
    void saveThenLoadRoundtrip();
    void saveOverwritesPreviousValues();
    void emptyBibleIdKeepsKey();

private:
    QString rcPath() const
    {
        return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
               + QLatin1String("/krunnerrc");
    }

    std::unique_ptr<QTemporaryDir> tempDir;
};

void ConfigTest::isConfiguredMatrix()
{
    Config config;
    QVERIFY(!config.isConfigured());

    config.appKey = QStringLiteral("key-1");
    QVERIFY(!config.isConfigured());

    config.bibleId = QStringLiteral("2095");
    QVERIFY(config.isConfigured());
}

void ConfigTest::loadUnconfiguredDefaults()
{
    const Config config = loadConfig();
    QVERIFY(config.appKey.isEmpty());
    QVERIFY(config.bibleId.isEmpty());
    QVERIFY(!config.isConfigured());
}

void ConfigTest::saveThenLoadRoundtrip()
{
    Config written;
    written.appKey = QStringLiteral("key-from-test");
    written.bibleId = QStringLiteral("2076");
    saveConfig(written);

    // the entries land in the runner's own config group file
    QVERIFY(QFile::exists(rcPath()));

    const Config config = loadConfig();
    QCOMPARE(config.appKey, QStringLiteral("key-from-test"));
    QCOMPARE(config.bibleId, QStringLiteral("2076"));
    QVERIFY(config.isConfigured());
}

void ConfigTest::saveOverwritesPreviousValues()
{
    Config written;
    written.appKey = QStringLiteral("first-key");
    written.bibleId = QStringLiteral("2095");
    saveConfig(written);

    written.appKey = QStringLiteral("second-key");
    written.bibleId = QStringLiteral("3000");
    saveConfig(written);

    const Config config = loadConfig();
    QCOMPARE(config.appKey, QStringLiteral("second-key"));
    QCOMPARE(config.bibleId, QStringLiteral("3000"));
}

void ConfigTest::emptyBibleIdKeepsKey()
{
    Config written;
    written.appKey = QStringLiteral("key-only");
    written.bibleId = QString();
    saveConfig(written);

    const Config config = loadConfig();
    QCOMPARE(config.appKey, QStringLiteral("key-only"));
    QVERIFY(config.bibleId.isEmpty());
    QVERIFY(!config.isConfigured());
}

QTEST_GUILESS_MAIN(ConfigTest)

#include "test_config.moc"

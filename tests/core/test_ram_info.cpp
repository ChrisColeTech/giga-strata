#include "hardware/ram_info.h"

#include <QtTest>

class TestRamInfo : public QObject {
    Q_OBJECT

private slots:
    void freeIsPositiveAndWithinTotal() {
        const std::optional<qint64> freeBytes = RamInfo::freeBytes();
        const std::optional<qint64> totalBytes = RamInfo::totalBytes();
        QVERIFY(freeBytes.has_value());
        QVERIFY(totalBytes.has_value());
        QVERIFY(*freeBytes > 0);
        QVERIFY(*freeBytes <= *totalBytes);
    }

    // The Linux reader's parser, exercised on every host with a captured /proc/meminfo.
    void meminfoFieldsAreKibibytes() {
        const QByteArray meminfo = "MemTotal:       65536000 kB\n"
                                   "MemFree:         1024000 kB\n"
                                   "MemAvailable:   32768000 kB\n"
                                   "Buffers:           12345 kB\n";
        QCOMPARE(RamInfo::meminfoBytes(meminfo, "MemTotal"), std::optional<qint64>(qint64(65536000) * 1024));
        QCOMPARE(RamInfo::meminfoBytes(meminfo, "MemAvailable"), std::optional<qint64>(qint64(32768000) * 1024));
        // A key that is a prefix of another must not match it ("Mem" vs "MemFree").
        QCOMPARE(RamInfo::meminfoBytes(meminfo, "Mem"), std::nullopt);
        QCOMPARE(RamInfo::meminfoBytes(meminfo, "SwapTotal"), std::nullopt);
        QCOMPARE(RamInfo::meminfoBytes("MemTotal: lots kB\n", "MemTotal"), std::nullopt);
    }
};

QTEST_APPLESS_MAIN(TestRamInfo)
#include "test_ram_info.moc"

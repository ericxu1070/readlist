#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "goal.h"
#include "library.h"
#include "metadata.h"
#include "paperlist.h"
#include "theme.h"
#include "translator.h"

namespace {
void write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(contents);
}
QString read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}
Paper paper(const QString &id, const QString &title) {
    Paper p;
    p.url = "https://arxiv.org/abs/" + id;
    p.title = title;
    return p;
}
// Plain literals throughout: moc misreads multi-line raw strings and then
// skips the test class.
const char *kNote =
    "---\n"
    "created: 2026-11-08\n"
    "tags:\n"
    "  - reading-list\n"
    "status: active\n"
    "---\n"
    "\n"
    "# Reading List\n"
    "\n"
    "Order is priority.\n"
    "\n"
    "---\n"
    "\n"
    "## Queue\n"
    "\n"
    "- [ ] [SHAC: Accelerated \\[Policy\\] Learning](https://arxiv.org/abs/2204.07137) · added 2026-11-01\n"
    "- [ ] https://arxiv.org/pdf/2311.07222v2\n"
    "- [x] [Ticked in Obsidian](https://arxiv.org/abs/2503.06623)\n"
    "A stray thought typed by hand.\n"
    "\n"
    "---\n"
    "\n"
    "## Read\n"
    "\n"
    "- [x] [Old](https://example.com/post) · added 2026-10-01 · read 2026-10-02 · great\n"
    "\n"
    "---\n"
    "\n"
    "## Notes\n"
    "\n"
    "Kept as is.\n";
} // namespace

class ReadlistTests : public QObject {
    Q_OBJECT

private slots:
    // The backend would otherwise start saving real PDFs from arXiv.
    void initTestCase() { qputenv("READLIST_NO_DOWNLOAD", "1"); }

    void keepsSavedPdfs() {
        const PaperList list = PaperList::parse(
            "## Queue\n\n- [ ] [A paper](https://arxiv.org/abs/2204.07137) · added 2026-11-08 · [[A paper (2204.07137).pdf|PDF]] · note\n");
        QCOMPARE(list.queue.size(), 1);
        QCOMPARE(list.queue[0].pdf, QString("A paper (2204.07137).pdf"));
        QCOMPARE(list.queue[0].extra, QStringList{"note"});
        QVERIFY(list.serialize().contains("· added 2026-11-08 · [[A paper (2204.07137).pdf|PDF]] · note\n"));

        QCOMPARE(Library::fileName(paper("2204.07137", "Why [x]: a/b · c?")), QString("Why x a b c (2204.07137).pdf"));
        QCOMPARE(Library::fileName(paper("hep-th/9901001", "")), QString("hep-th_9901001.pdf"));

        QTemporaryDir dir;
        Paper p = paper("2204.07137", "A paper");
        QCOMPARE(Library::openUrl(p, dir.path()), QString("https://arxiv.org/pdf/2204.07137"));
        p.pdf = "A paper (2204.07137).pdf";
        QCOMPARE(Library::openUrl(p, dir.path()), QString("https://arxiv.org/pdf/2204.07137")); // not on this device
        write(dir.filePath(p.pdf), "%PDF-1.4");
        QCOMPARE(Library::openUrl(p, dir.path()), QUrl::fromLocalFile(dir.filePath(p.pdf)).toString(QUrl::FullyEncoded));

        Paper page;
        page.url = "https://missing.csail.mit.edu/";
        QVERIFY(Library::source(page).isEmpty());
        page.url = "https://example.com/paper.PDF";
        QCOMPARE(Library::source(page), page.url);
    }

    void downloaderKeepsAGivenFile() {
        QTemporaryDir dir;
        const QString pdf = dir.filePath("in.pdf"), html = dir.filePath("in.html");
        write(pdf, "%PDF-1.7 body");
        write(html, "<html></html>");
        Downloader downloader(dir.filePath("papers"));
        const Paper a = paper("2204.07137", "First"), b = paper("2311.07222", "Second");
        const auto results = downloader.downloadBlocking({{a, pdf}, {b, html}}, 5000);
        QCOMPARE(results.value(a.key()), QString());
        QCOMPARE(read(dir.filePath("papers/First (2204.07137).pdf")), QString("%PDF-1.7 body"));
        QCOMPARE(results.value(b.key()), QString("the link did not return a PDF"));
        QVERIFY(!QFile::exists(dir.filePath("papers/Second (2311.07222).pdf")));
    }

    void canonicalisesArxivForms() {
        const QString abs = "https://arxiv.org/abs/2204.07137";
        QCOMPARE(PaperList::canonicalUrl("2204.07137"), abs);
        QCOMPARE(PaperList::canonicalUrl(" arXiv:2204.07137v3 "), abs);
        QCOMPARE(PaperList::canonicalUrl("https://arxiv.org/pdf/2204.07137v1.pdf"), abs);
        QCOMPARE(PaperList::canonicalUrl("http://www.arxiv.org/abs/2204.07137"), abs);
        QCOMPARE(PaperList::canonicalUrl("arxiv.org/abs/2204.07137"), abs);
        QCOMPARE(PaperList::canonicalUrl("https://arxiv.org/html/2204.07137v1"), abs);
        QCOMPARE(PaperList::canonicalUrl("hep-th/9901001v2"), QString("https://arxiv.org/abs/hep-th/9901001"));
        QCOMPARE(PaperList::canonicalUrl("https://example.com/a"), QString("https://example.com/a"));
        QVERIFY(PaperList::canonicalUrl("not a link").isEmpty());
        QVERIFY(PaperList::canonicalUrl("1234").isEmpty());
        QCOMPARE(paper("2204.07137", "x").openUrl(), QString("https://arxiv.org/pdf/2204.07137"));
        const QString pdf("file:///home/me/papers/A%20paper%20%28Nature%202026%29.pdf");
        QCOMPARE(PaperList::canonicalUrl("/home/me/papers/A paper (Nature 2026).pdf"), pdf);
        QCOMPARE(PaperList::canonicalUrl("file:///home/me/papers/A paper (Nature 2026).pdf"), pdf);
        QCOMPARE(PaperList::canonicalUrl(pdf), pdf);
        QCOMPARE(PaperList::canonicalUrl("~/x.pdf"), QUrl::fromLocalFile(QDir::homePath() + "/x.pdf").toString());
        Paper local;
        local.url = pdf;
        QCOMPARE(local.openUrl(), pdf);
    }

    void parsesAndKeepsHandEdits() {
        PaperList list = PaperList::parse(kNote);
        QCOMPARE(list.queue.size(), 3);
        QCOMPARE(list.queue[0].title, QString("SHAC: Accelerated [Policy] Learning"));
        QCOMPARE(list.queue[0].added, QDate(2026, 11, 1));
        QVERIFY(list.queue[1].needsTitle());
        QCOMPARE(list.queue[1].key(), QString("2311.07222"));
        QCOMPARE(list.queueLoose, QStringList{"A stray thought typed by hand."});
        QCOMPARE(list.done.size(), 1);
        QCOMPARE(list.done[0].extra, QStringList{"great"});

        QVERIFY(list.normalize(QDate(2026, 11, 8)));
        QCOMPARE(list.queue.size(), 2);
        QCOMPARE(list.done[0].key(), QString("2503.06623"));
        QCOMPARE(list.done[0].read, QDate(2026, 11, 8));

        const QString out = list.serialize();
        QVERIFY(out.startsWith("---\ncreated: 2026-11-08\n"));
        QVERIFY(out.contains("Order is priority.\n\n---\n\n## Queue\n\n- [ ] [SHAC: Accelerated \\[Policy\\] Learning]"));
        QVERIFY(out.contains("- [ ] https://arxiv.org/abs/2311.07222\n"));
        QVERIFY(out.contains("A stray thought typed by hand."));
        QVERIFY(out.contains("· read 2026-10-02 · great"));
        QVERIFY(out.contains("## Notes\n\nKept as is.\n"));
        // Serializing is stable: a second round trip changes nothing.
        QCOMPARE(PaperList::parse(out).serialize(), out);
    }

    void frontmatterOnlyPreambleKeepsItsClosingRule() {
        PaperList list = PaperList::parse("---\ntags:\n  - a\n---\n");
        list.add(paper("2204.07137", "A"), true);
        const QString out = list.serialize();
        QVERIFY(out.startsWith("---\ntags:\n  - a\n---\n\n## Queue\n"));
        QCOMPARE(PaperList::parse(out).serialize(), out);
    }

    // An add whose title is still being fetched is saved as "url · added …"; it must read back.
    void untitledAddSurvivesARoundTrip() {
        PaperList list;
        Paper p;
        p.url = "https://arxiv.org/abs/1706.03762";
        p.added = QDate(2026, 11, 9);
        list.add(p, true);
        const QString out = list.serialize();
        QVERIFY(out.contains("- [ ] https://arxiv.org/abs/1706.03762 · added 2026-11-09\n"));
        const PaperList back = PaperList::parse(out);
        QCOMPARE(back.queue.size(), 1);
        QCOMPARE(back.queue[0].key(), QString("1706.03762"));
        QCOMPARE(back.queue[0].added, QDate(2026, 11, 9));
        QVERIFY(back.queue[0].needsTitle());
        QCOMPARE(back.serialize(), out);
    }

    // A leftover untitled copy made the app refetch its title forever.
    void dropsDuplicateCopies() {
        PaperList list = PaperList::parse(
            "## Queue\n\n- [ ] [JEPA](https://arxiv.org/abs/2610.39302) · added 2026-11-09\n"
            "- [ ] [B](https://arxiv.org/abs/2222.22222)\n"
            "- [ ] https://arxiv.org/abs/2610.39302 · added 2026-11-09\n\n"
            "## Read\n\n- [x] [B again](https://arxiv.org/abs/2222.22222) · read 2026-11-01\n");
        QVERIFY(list.normalize());
        QCOMPARE(list.queue.size(), 2);
        QCOMPARE(list.queue[0].title, QString("JEPA"));
        QCOMPARE(list.queue[1].title, QString("B"));
        QVERIFY(list.done.isEmpty());
        QVERIFY(!list.normalize());
    }

    void editsTheQueue() {
        PaperList list;
        for (const auto &[id, t] : {std::pair{"1111.11111", "A"}, {"2222.22222", "B"}, {"3333.33333", "C"}})
            QVERIFY(list.add(paper(id, t), false).isEmpty());
        QVERIFY(!list.add(paper("2222.22222", "dup"), true).isEmpty());
        QVERIFY(list.move("3333.33333", "top").isEmpty());
        QCOMPARE(list.queue[0].title, QString("C"));
        QVERIFY(list.move("3333.33333", "down").isEmpty());
        QCOMPARE(list.queue[1].title, QString("C"));
        QVERIFY(list.move("1111.11111", "bottom").isEmpty());
        QCOMPARE(list.queue[2].title, QString("A"));
        QVERIFY(list.move("https://arxiv.org/pdf/1111.11111v2", "1").isEmpty());
        QCOMPARE(list.queue[0].title, QString("A"));
        QVERIFY(list.move("1111.11111", "up").isEmpty()); // already first: a no-op
        QVERIFY(list.markRead("2222.22222", QDate(2026, 1, 2)).isEmpty());
        QCOMPARE(list.done[0].read, QDate(2026, 1, 2));
        QVERIFY(!list.add(paper("2222.22222", "again"), true).isEmpty());
        QVERIFY(list.markUnread("2222.22222").isEmpty());
        QCOMPARE(list.queue[0].title, QString("B"));
        QVERIFY(list.remove("2222.22222").isEmpty());
        QCOMPARE(list.queue.size(), 2);
        QVERIFY(!list.remove("2222.22222").isEmpty());
    }

    void parsesArxivFeed() {
        const QByteArray xml = "<?xml version=\"1.0\"?>\n"
            "<feed xmlns=\"http://www.w3.org/2005/Atom\">\n"
            "  <entry>\n"
            "    <id>http://arxiv.org/abs/2204.07137v1</id>\n"
            "    <published>2022-04-14T17:59:00Z</published>\n"
            "    <title>Accelerated Policy Learning\n"
            "      with Parallel Differentiable Simulation</title>\n"
            "    <summary>  Deep RL can   be slow.\n"
            "    </summary>\n"
            "    <author><name>Jie Xu</name></author>\n"
            "    <author><name>Miles Macklin</name></author>\n"
            "  </entry>\n"
            "  <entry><id>http://arxiv.org/api/errors#x</id><title>Error</title></entry>\n"
            "</feed>";
        const auto infos = MetadataStore::parseArxivFeed(xml);
        QCOMPARE(infos.size(), 1);
        QCOMPARE(infos[0].key, QString("2204.07137"));
        QCOMPARE(infos[0].title, QString("Accelerated Policy Learning with Parallel Differentiable Simulation"));
        QCOMPARE(infos[0].abstract, QString("Deep RL can be slow."));
        QCOMPARE(infos[0].authors, (QStringList{"Jie Xu", "Miles Macklin"}));
        QCOMPARE(infos[0].published, QString("2022-04-14"));
    }

    void parsesPageMeta() {
        const auto info = MetadataStore::parseHtml(
            "<html><head><title>ignored</title><meta content=\"Fast &amp; Small | Blog\" property=\"og:title\">\n"
            "               <meta name=\"description\" content=\"A post.\"></head></html>", "https://example.com/p");
        QCOMPARE(info.title, QString("Fast & Small"));
        QCOMPARE(info.abstract, QString("A post."));
        QVERIFY(info.isValid());
    }

    void cachesMetadata() {
        QTemporaryDir dir;
        {
            MetadataStore store(dir.path());
            PaperInfo info;
            info.key = "2204.07137";
            info.title = "T";
            info.abstract = "A";
            info.authors = {"X Y"};
            store.store(info);
        }
        MetadataStore again(dir.path());
        QVERIFY(again.has("2204.07137"));
        QCOMPARE(again.cached("2204.07137").abstract, QString("A"));
        QVERIFY(!again.has("https://example.com/x"));
    }

    void backendEditsTheNoteAndUndoes() {
        QTemporaryDir dir;
        const QString note = dir.filePath("list.md");
        write(note, "# Reading List\n\n## Queue\n\n- [ ] [A](https://arxiv.org/abs/1111.11111)\n"
                    "- [ ] [B](https://arxiv.org/abs/2222.22222)\n\n## Read\n\n");
        // Pre-cached, so the backend never touches the network.
        MetadataStore cache(dir.filePath("cache"));
        for (const auto &[id, t] : {std::pair{"1111.11111", "A"}, {"2222.22222", "B"}, {"3333.33333", "C"}}) {
            PaperInfo info;
            info.key = id;
            info.title = t;
            info.abstract = "abstract";
            cache.store(info);
        }

        Backend backend(note, dir.filePath("cache"));
        QStringList opened;
        backend.launcher = [&](const QString &url) { opened << url; return true; };
        QCOMPARE(backend.queue().size(), 2);

        backend.move("2222.22222", "top");
        QCOMPARE(backend.queue()[0].toMap()["title"].toString(), QString("B"));
        backend.markRead("1111.11111");
        QCOMPARE(backend.done().size(), 1);
        QVERIFY(read(note).contains("- [x] [A](https://arxiv.org/abs/1111.11111)"));

        backend.add("arXiv:3333.33333v2");
        QCOMPARE(backend.queue()[0].toMap()["title"].toString(), QString("C"));
        QVERIFY(read(note).contains("- [ ] [C](https://arxiv.org/abs/3333.33333) · added "));

        backend.undo();
        QCOMPARE(backend.queue().size(), 1);
        backend.redo();
        QCOMPARE(backend.queue().size(), 2);

        QVERIFY(backend.openPaper("3333.33333"));
        QCOMPARE(opened, QStringList{"https://arxiv.org/pdf/3333.33333"});
        QCOMPARE(backend.info("3333.33333")["abstract"].toString(), QString("abstract"));

        // An outside edit (Obsidian, Syncthing, an agent) shows up live.
        QString text = read(note);
        text.replace("- [ ] [B]", "- [x] [B]");
        write(note, text.toUtf8());
        QTRY_COMPARE(backend.queue().size(), 1);
        QCOMPARE(backend.done().size(), 2);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsColors() {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        write(dir.path() + "/theme/colors.toml", "accent = \"#112233\"\nbackground = \"#000001\"\nforeground = '#fafafa'\n");
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
        QCOMPARE(theme.background(), QString("#000001"));
        QCOMPARE(theme.foreground(), QString("#fafafa"));
    }

    void themeFollowsHyprlandRounding() {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json"), command = dir.filePath("hyprctl");
        write(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n");
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        write(response, "{\"int\":0}");
        Theme theme(dir.path(), nullptr, command);
        QCOMPARE(theme.radius(), 0);
        write(response, "{\"int\":6}");
        QTRY_COMPARE(theme.radius(), 6);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }
    void goalSpreadsTheQueueOverTheDaysLeft() {
        PaperList list;
        for (int i = 0; i < 10; ++i)
            list.queue << paper(QStringLiteral("2000.%1").arg(i, 5, 10, QChar('0')), "Q");
        const QDate today(2026, 12, 23);
        for (const QDate &read : {today, today, today.addDays(-1), today.addDays(-5)}) {
            Paper p = paper("1000.00001", "D");
            p.read = read;
            list.done << p;
        }
        Goal goal{QDate(2026, 12, 25), QDate(2026, 12, 22)};
        DayPlan d = goal.plan(list, today);
        // 10 queued + 2 read today over 3 days: 4 today, 2 of them still queued.
        QCOMPARE(d.daysLeft, 3);
        QCOMPARE(d.target, 4);
        QCOMPARE(d.readToday, 2);
        QCOMPARE(d.queuedToday, 2);
        QCOMPARE(d.doneSinceStart, 3);
        QCOMPARE(d.remaining, 10);

        // Past the deadline everything left is due today.
        d = goal.plan(list, QDate(2026, 12, 30));
        QCOMPARE(d.daysLeft, 1);
        QCOMPARE(d.queuedToday, 10);

        // Reading ahead never shows a target below what was read.
        list.queue.clear();
        d = goal.plan(list, today);
        QCOMPARE(d.target, 2);
        QCOMPARE(d.queuedToday, 0);

        QVERIFY(!Goal().isValid());
        QCOMPARE(Goal().plan(list, today).target, 0);
    }

    void goalRoundTripsAndDrivesTheTodayList() {
        QTemporaryDir dir;
        const QString goalPath = dir.filePath("goal");
        const Goal goal{QDate::currentDate().addDays(1), QDate::currentDate()};
        QCOMPARE(goal.save(goalPath), QString());
        const Goal loaded = Goal::load(goalPath);
        QCOMPARE(loaded.deadline, goal.deadline);
        QCOMPARE(loaded.start, goal.start);

        qputenv("READLIST_GOAL", goalPath.toUtf8());
        const QString note = dir.filePath("list.md");
        write(note, "## Queue\n\n"
                    "- [ ] [A](https://arxiv.org/abs/1111.11111)\n"
                    "- [ ] [B](https://arxiv.org/abs/2222.22222)\n"
                    "- [ ] [C](https://arxiv.org/abs/3333.33333)\n"
                    "- [ ] [D](https://arxiv.org/abs/4444.44444)\n");
        Backend backend(note, dir.filePath("cache"));
        // 4 papers over 2 days: A and B today.
        QCOMPARE(backend.plan()["active"].toBool(), true);
        QCOMPARE(backend.plan()["target"].toInt(), 2);
        QCOMPARE(backend.today().size(), 2);
        QCOMPARE(backend.today()[1].toMap()["pos"].toInt(), 1);

        backend.markRead("1111.11111");
        QCOMPARE(backend.plan()["target"].toInt(), 2);
        QCOMPARE(backend.plan()["readToday"].toInt(), 1);
        QCOMPARE(backend.today().size(), 2);
        QCOMPARE(backend.today()[0].toMap()["title"].toString(), QString("B"));
        QCOMPARE(backend.today()[1].toMap()["doneToday"].toBool(), true);

        QCOMPARE(Goal::clear(goalPath), QString());
        backend.reload();
        QCOMPARE(backend.plan()["active"].toBool(), false);
        QVERIFY(backend.today().isEmpty());
        qunsetenv("READLIST_GOAL");
    }
};

QTEST_MAIN(ReadlistTests)
#include "readlist_tests.moc"

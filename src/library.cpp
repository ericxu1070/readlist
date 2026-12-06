#include "library.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace Library {

QString directory() {
    QString dir = qEnvironmentVariable("READLIST_PAPERS");
    if (dir.isEmpty()) {
        QFile config(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/readlist/path");
        if (config.open(QIODevice::ReadOnly)) {
            config.readLine();
            dir = QString::fromUtf8(config.readLine()).trimmed();
        }
    }
    if (dir.startsWith(QStringLiteral("~/")))
        dir = QDir::homePath() + dir.mid(1);
    return dir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/readlist/papers"
                         : dir;
}

QString fileName(const Paper &paper) {
    // Characters file systems or Obsidian links refuse, and the list's own separator.
    static const QRegularExpression unsafe(R"([\\/:*?"<>|#^\[\]·\x00-\x1f]+)");
    static const QRegularExpression spaces(R"(\s+)");
    QString name = QString(paper.title).replace(unsafe, QStringLiteral(" ")).replace(spaces, QStringLiteral(" ")).trimmed();
    if (name.size() > 90) {
        name.truncate(90);
        const int cut = name.lastIndexOf(' ');
        if (cut > 40)
            name.truncate(cut);
    }
    while (name.endsWith('.'))
        name.chop(1);
    const QString id = QString(paper.arxivId()).replace('/', '_');
    if (name.isEmpty())
        name = id.isEmpty() ? QStringLiteral("paper") : id;
    else if (!id.isEmpty())
        name += QStringLiteral(" (%1)").arg(id);
    return name + QStringLiteral(".pdf");
}

QString localFile(const Paper &paper, const QString &dir) {
    if (paper.pdf.isEmpty())
        return {};
    const QString path = QDir(dir).filePath(paper.pdf);
    return QFileInfo(path).isFile() ? path : QString();
}

QString openUrl(const Paper &paper, const QString &dir) {
    const QString path = localFile(paper, dir);
    return path.isEmpty() ? paper.openUrl() : QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
}

QString source(const Paper &paper) {
    if (!paper.arxivId().isEmpty())
        return paper.openUrl();
    const QUrl url(paper.url);
    if (url.isLocalFile() || url.path().endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive))
        return paper.url;
    return {};
}

} // namespace Library

Downloader::Downloader(const QString &dir, QObject *parent)
    : QObject(parent), m_dir(dir.isEmpty() ? Library::directory() : dir) {
    m_gap.setSingleShot(true);
    m_gap.setInterval(3000);
    connect(&m_gap, &QTimer::timeout, this, &Downloader::next);
}

void Downloader::download(const Paper &paper, const QString &from) {
    m_queue.append({paper, from});
    if (!m_busy && !m_gap.isActive())
        next();
}

void Downloader::next() {
    if (m_queue.isEmpty()) {
        m_busy = false;
        return;
    }
    m_busy = true;
    const Job job = m_queue.takeFirst();
    // Already in the library (an earlier run, or another device): just link it.
    const QString name = Library::fileName(job.paper);
    if (job.from.isEmpty() && QFileInfo(QDir(m_dir).filePath(name)).isFile()) {
        emit saved(job.paper.key(), name, {});
        QTimer::singleShot(0, this, &Downloader::next);
        return;
    }
    const QString source = job.from.isEmpty() ? Library::source(job.paper) : QUrl::fromLocalFile(job.from).toString();
    const QUrl url(source);
    if (source.isEmpty()) {
        finish(job, {}, QStringLiteral("a web page, not a PDF"));
        return;
    }
    if (url.isLocalFile()) {
        QFile file(url.toLocalFile());
        if (!file.open(QIODevice::ReadOnly))
            finish(job, {}, QStringLiteral("cannot read %1: %2").arg(file.fileName(), file.errorString()));
        else
            finish(job, file.readAll(), {});
        return;
    }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("readlist/0.1"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(60000);
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, job] {
        reply->deleteLater();
        // Spaces out requests to the same servers; the gap's end starts the next.
        m_gap.start();
        if (reply->error() != QNetworkReply::NoError)
            finish(job, {}, reply->errorString());
        else
            finish(job, reply->readAll(), {});
    });
}

void Downloader::finish(const Job &job, const QByteArray &bytes, const QString &error) {
    const QString name = Library::fileName(job.paper);
    QString problem = error;
    if (problem.isEmpty() && !bytes.startsWith("%PDF"))
        problem = QStringLiteral("the link did not return a PDF");
    if (problem.isEmpty()) {
        QDir().mkpath(m_dir);
        QSaveFile file(QDir(m_dir).filePath(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            problem = QStringLiteral("cannot write %1: %2").arg(file.fileName(), file.errorString());
    }
    emit saved(job.paper.key(), problem.isEmpty() ? name : QString(), problem);
    if (!m_gap.isActive())
        QTimer::singleShot(0, this, &Downloader::next);
}

QHash<QString, QString> Downloader::downloadBlocking(const QList<QPair<Paper, QString>> &papers, int timeoutMs) {
    QHash<QString, QString> results;
    if (papers.isEmpty())
        return results;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    auto connection = connect(this, &Downloader::saved, &loop, [&](const QString &key, const QString &, const QString &error) {
        results.insert(key, error);
        timeout.start(timeoutMs);
        if (results.size() >= papers.size())
            loop.quit();
    });
    for (const auto &[paper, from] : papers)
        download(paper, from);
    if (results.size() < papers.size()) {
        timeout.start(timeoutMs);
        loop.exec();
    }
    disconnect(connection);
    for (const auto &[paper, from] : papers)
        if (!results.contains(paper.key()))
            results.insert(paper.key(), QStringLiteral("timed out"));
    return results;
}

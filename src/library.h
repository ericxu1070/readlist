#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>

#include "paperlist.h"

// Local copies of the papers' PDFs, so they open offline and can sync to
// other devices. Each saved paper's list line carries "[[file.pdf|PDF]]",
// a link Obsidian opens on any device that has the folder.
namespace Library {
// $READLIST_PAPERS, the second line of ~/.config/readlist/path, or
// ~/.local/share/readlist/papers.
QString directory();
// "Title (2204.07137).pdf": readable in a file manager, unique per arXiv id.
QString fileName(const Paper &paper);
// The saved PDF's absolute path, or empty when it is not on this device.
QString localFile(const Paper &paper, const QString &dir = directory());
// Where Enter takes you: the saved PDF, else the paper's own link.
QString openUrl(const Paper &paper, const QString &dir = directory());
// Where its PDF comes from: arXiv's PDF, a local file, or a link ending in
// .pdf. Empty for a web page, which has no single PDF to keep.
QString source(const Paper &paper);
}

// Saves PDFs into the library one at a time, 3 seconds apart, as arXiv asks
// of automated clients.
class Downloader : public QObject {
    Q_OBJECT

public:
    explicit Downloader(const QString &dir = {}, QObject *parent = nullptr);
    QString dir() const { return m_dir; }

    // from: a local file to keep instead of the paper's own source.
    void download(const Paper &paper, const QString &from = {});
    // Waits for every download; returns each key's error (empty when saved).
    QHash<QString, QString> downloadBlocking(const QList<QPair<Paper, QString>> &papers, int timeoutMs = 120000);

signals:
    // fileName is set when saved, error when not.
    void saved(const QString &key, const QString &fileName, const QString &error);

private:
    struct Job { Paper paper; QString from; };
    void next();
    void finish(const Job &job, const QByteArray &bytes, const QString &error);

    QString m_dir;
    QNetworkAccessManager m_network;
    QList<Job> m_queue;
    bool m_busy = false;
    QTimer m_gap;
};

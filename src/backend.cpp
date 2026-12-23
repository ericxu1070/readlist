#include "backend.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QTime>

namespace {

// Where a non-arXiv paper lives: a site's host, or a downloaded PDF's folder.
QString where(const QString &url) {
    const QUrl u(url);
    if (!u.isLocalFile())
        return u.host();
    QString dir = QFileInfo(u.toLocalFile()).path();
    const QString home = QDir::homePath();
    if (dir == home || dir.startsWith(home + '/'))
        dir = '~' + dir.mid(home.size());
    return QObject::tr("PDF in %1").arg(dir);
}

// "Kochkov et al. · 2023" from the cached authors and date.
QString byline(const PaperInfo &info) {
    QStringList parts;
    auto last = [](const QString &name) { return name.section(' ', -1); };
    if (info.authors.size() == 1)
        parts << last(info.authors[0]);
    else if (info.authors.size() == 2)
        parts << last(info.authors[0]) + " & " + last(info.authors[1]);
    else if (info.authors.size() > 2)
        parts << last(info.authors[0]) + " et al.";
    if (!info.published.isEmpty())
        parts << info.published.left(4);
    return parts.join(QStringLiteral(" · "));
}

} // namespace

Backend::Backend(const QString &path, const QString &cacheDirectory, QObject *parent)
    : QObject(parent), m_path(path.isEmpty() ? ListFile::defaultPath() : path), m_metadata(cacheDirectory) {
    launcher = &Browser::open;
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(120);
    connect(&m_debounce, &QTimer::timeout, this, &Backend::reload);
    m_statusClear.setSingleShot(true);
    m_statusClear.setInterval(5000);
    connect(&m_statusClear, &QTimer::timeout, this, [this] { setStatus({}); });
    // A new day brings a new share of the goal.
    m_midnight.setSingleShot(true);
    connect(&m_midnight, &QTimer::timeout, this, &Backend::reload);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_metadata, &MetadataStore::fetched, this, &Backend::onFetched);
    connect(&m_downloader, &Downloader::saved, this, &Backend::onSaved);
    reload();
}

void Backend::setStatus(const QString &text, bool error) {
    m_status = text;
    m_statusIsError = error;
    emit statusChanged();
    // Confirmations fade after a few seconds; errors stay until the next action.
    if (error || text.isEmpty())
        m_statusClear.stop();
    else
        m_statusClear.start();
}

void Backend::reload() {
    // Atomic saves (ours, Syncthing's, Obsidian's) replace the file, which
    // drops it from the watch, so re-arm on every reload.
    const auto watched = m_watcher.files() + m_watcher.directories();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);
    const QString dir = QFileInfo(m_path).absolutePath();
    if (QFileInfo::exists(dir))
        m_watcher.addPath(dir);
    // A goal set or cleared from the CLI shows up at once.
    const QString goalDir = QFileInfo(Goal::defaultPath()).absolutePath();
    if (goalDir != dir && QFileInfo::exists(goalDir))
        m_watcher.addPath(goalDir);
    if (QFileInfo::exists(m_path))
        m_watcher.addPath(m_path);

    QString text;
    const QString error = ListFile::readText(m_path, text);
    if (!error.isEmpty()) {
        setStatus(error, true);
        return;
    }
    PaperList list = PaperList::parse(text);
    // Papers ticked in Obsidian get filed under Read right away.
    if (list.normalize()) {
        const QString saveError = ListFile::save(m_path, list);
        if (!saveError.isEmpty())
            setStatus(saveError, true);
    }
    rebuild(list);
}

QVariantMap Backend::row(const Paper &p) const {
    const PaperInfo info = m_metadata.cached(p.key());
    QString title = p.title;
    if (title.isEmpty())
        title = info.isValid() ? info.title : p.url;
    QString sub = byline(info);
    const QString id = p.arxivId();
    if (!id.isEmpty())
        sub = sub.isEmpty() ? id : sub + QStringLiteral(" · ") + id;
    else
        sub = sub.isEmpty() ? where(p.url) : sub + QStringLiteral(" · ") + where(p.url);
    return {{"key", p.key()}, {"title", title}, {"subtitle", sub}, {"url", p.url},
            {"pending", p.title.isEmpty()}, {"read", p.read.isValid() ? p.read.toString(Qt::ISODate) : QString()}};
}

void Backend::buildToday(const PaperList &list) {
    m_today.clear();
    m_plan.clear();
    const Goal goal = Goal::load();
    const QDate today = QDate::currentDate();
    const DayPlan d = goal.plan(list, today);
    m_plan = {{"active", goal.isValid()}, {"deadline", goal.deadline.toString(Qt::ISODate)},
              {"daysLeft", d.daysLeft}, {"target", d.target}, {"readToday", d.readToday},
              {"queuedToday", d.queuedToday}, {"doneSinceStart", d.doneSinceStart}, {"remaining", d.remaining}};
    if (!goal.isValid())
        return;
    for (int i = 0; i < d.queuedToday; ++i) {
        QVariantMap r = m_queue[i].toMap();
        r["pos"] = i;
        m_today << r;
    }
    for (int i = 0; i < list.done.size(); ++i)
        if (list.done[i].read == today) {
            QVariantMap r = m_done[i].toMap();
            r["doneToday"] = true;
            m_today << r;
        }
    m_midnight.start(int(QTime::currentTime().msecsTo(QTime(23, 59, 59, 999))) + 1001);
}

void Backend::rebuild(const PaperList &list) {
    m_queue.clear();
    m_done.clear();
    m_papers.clear();
    QStringList missing;
    for (const Paper &p : list.queue) {
        m_queue << row(p);
        m_papers.insert(p.key(), p);
    }
    for (const Paper &p : list.done) {
        m_done << row(p);
        m_papers.insert(p.key(), p);
    }
    buildToday(list);
    // Queued papers get their abstracts ahead of time, so browsing them is
    // instant; a failed fetch is not retried until the app restarts.
    for (const Paper &p : list.queue)
        if ((!m_metadata.has(p.key()) || p.needsTitle()) && !m_inFlight.contains(p.key()) && !m_failed.contains(p.key()))
            missing << p.url;
    for (const QString &url : missing) {
        const QString id = PaperList::arxivIdFromUrl(url);
        m_inFlight.insert(id.isEmpty() ? url : id);
    }
    if (!missing.isEmpty())
        m_metadata.fetch(missing);
    // Queued papers are saved for offline reading once they have a title (the
    // file is named after it). A failed save is retried when the app restarts.
    if (qEnvironmentVariableIsEmpty("READLIST_NO_DOWNLOAD"))
        for (const Paper &p : list.queue)
            if (p.pdf.isEmpty() && !p.needsTitle() && !Library::source(p).isEmpty() && !m_downloading.contains(p.key())) {
                m_downloading.insert(p.key());
                m_downloader.download(p);
            }
    emit listChanged();
}

void Backend::onFetched(const PaperInfo &info) {
    m_inFlight.remove(info.key);
    if (!info.isValid()) {
        m_failed.insert(info.key);
        m_errors.insert(info.key, info.error);
        // Only a paper still waiting for its title needs to hear about it;
        // a missing abstract shows up in the abstract view instead.
        const auto paper = m_papers.constFind(info.key);
        if (paper != m_papers.constEnd() && paper->needsTitle())
            setStatus(tr("Could not fetch the title for %1: %2").arg(info.key, info.error), true);
        ++m_infoRevision;
        emit infoChanged();
        return;
    }
    const auto paper = m_papers.constFind(info.key);
    if (paper != m_papers.constEnd() && paper->needsTitle()) {
        const QString title = info.title;
        complete([title](Paper &p) { if (p.title.isEmpty()) p.title = title; }, info.key);
        setStatus(tr("Added “%1”").arg(info.title));
    } else {
        reload();
    }
    ++m_infoRevision;
    emit infoChanged();
}

void Backend::complete(const std::function<void(Paper &)> &edit, const QString &key) {
    const bool saved = mutate([&](PaperList &l) {
        for (bool inDone : {false, true}) {
            const int i = l.indexOf(key, inDone);
            if (i >= 0)
                edit((inDone ? l.done : l.queue)[i]);
        }
        return QString();
    });
    if (saved && !m_undo.isEmpty()) {
        m_undo.removeLast();
        emit historyChanged();
    }
}

void Backend::onSaved(const QString &key, const QString &fileName, const QString &error) {
    // A failed save stays in m_downloading, so it is not retried until the app restarts.
    if (!error.isEmpty())
        return;
    m_downloading.remove(key);
    complete([fileName](Paper &p) { p.pdf = fileName; }, key);
    ++m_infoRevision;
    emit infoChanged();
}

bool Backend::mutate(const std::function<QString(PaperList &)> &edit, const QString &doneMessage) {
    QString before;
    QString error = ListFile::readText(m_path, before);
    if (!error.isEmpty()) {
        setStatus(error, true);
        return false;
    }
    PaperList list = PaperList::parse(before);
    list.normalize();
    error = edit(list);
    if (!error.isEmpty()) {
        setStatus(error, true);
        return false;
    }
    error = ListFile::save(m_path, list);
    if (!error.isEmpty()) {
        setStatus(error, true);
        return false;
    }
    m_undo << before;
    if (m_undo.size() > 100)
        m_undo.removeFirst();
    m_redo.clear();
    emit historyChanged();
    if (!doneMessage.isEmpty())
        setStatus(doneMessage);
    rebuild(list);
    return true;
}

void Backend::add(const QString &text) {
    const QString url = PaperList::canonicalUrl(text);
    if (url.isEmpty()) {
        setStatus(tr("Not an arXiv link, arXiv id, or web address: %1").arg(text.trimmed()), true);
        return;
    }
    Paper paper;
    paper.url = url;
    paper.added = QDate::currentDate();
    const PaperInfo info = m_metadata.cached(paper.key());
    if (info.isValid())
        paper.title = info.title;
    if (mutate([paper](PaperList &l) { return l.add(paper, true); }))
        setStatus(paper.title.isEmpty() ? tr("Fetching the title…") : tr("Added “%1”").arg(paper.title));
}

void Backend::markRead(const QString &key) {
    const QString title = m_papers.value(key).title;
    mutate([key](PaperList &l) { return l.markRead(key); }, tr("Marked read: %1").arg(title));
}

void Backend::markUnread(const QString &key) {
    const QString title = m_papers.value(key).title;
    mutate([key](PaperList &l) { return l.markUnread(key); }, tr("Back in the queue: %1").arg(title));
}

void Backend::remove(const QString &key) {
    const QString title = m_papers.value(key).title;
    mutate([key](PaperList &l) { return l.remove(key); }, tr("Removed “%1” (Ctrl+Z brings it back)").arg(title));
}

void Backend::move(const QString &key, const QString &where) {
    mutate([key, where](PaperList &l) { return l.move(key, where); });
}

void Backend::undo() {
    if (m_undo.isEmpty())
        return;
    QString current;
    QString error = ListFile::readText(m_path, current);
    if (error.isEmpty())
        error = ListFile::writeText(m_path, m_undo.last());
    if (!error.isEmpty()) {
        setStatus(error, true);
        return;
    }
    m_undo.removeLast();
    m_redo << current;
    emit historyChanged();
    setStatus(tr("Undone"));
    reload();
}

void Backend::redo() {
    if (m_redo.isEmpty())
        return;
    QString current;
    QString error = ListFile::readText(m_path, current);
    if (error.isEmpty())
        error = ListFile::writeText(m_path, m_redo.last());
    if (!error.isEmpty()) {
        setStatus(error, true);
        return;
    }
    m_redo.removeLast();
    m_undo << current;
    emit historyChanged();
    setStatus(tr("Redone"));
    reload();
}

QVariantMap Backend::info(const QString &key) {
    const Paper paper = m_papers.value(key);
    const PaperInfo info = m_metadata.cached(key);
    QVariantMap out{{"key", key}, {"url", paper.url}, {"title", paper.title.isEmpty() ? info.title : paper.title},
                    {"authors", info.authors.join(QStringLiteral(", "))}, {"published", info.published},
                    {"abstract", info.abstract}, {"arxivId", paper.arxivId()}, {"where", where(paper.url)},
                    {"saved", !Library::localFile(paper).isEmpty()},
                    {"loading", false}, {"error", QString()}};
    if (out["title"].toString().isEmpty())
        out["title"] = paper.url;
    // A PDF saved from a plain link has no page to read an abstract from.
    const QString local = Library::localFile(paper);
    if (info.abstract.isEmpty() && !local.isEmpty()) {
        if (!m_pdfAbstracts.contains(local))
            m_pdfAbstracts.insert(local, pdfAbstract(local));
        out["abstract"] = m_pdfAbstracts.value(local);
    }
    if (info.isValid())
        return out;
    if (m_failed.contains(key)) {
        out["error"] = m_errors.value(key);
    } else if (!paper.url.isEmpty()) {
        if (!m_inFlight.contains(key)) {
            m_inFlight.insert(key);
            m_metadata.fetch({paper.url});
        }
        out["loading"] = true;
    }
    return out;
}

QString Backend::clipboardLink() const {
    const QClipboard *clipboard = QGuiApplication::clipboard();
    if (!clipboard)
        return {};
    const QString text = clipboard->text().trimmed();
    return !text.contains('\n') && !PaperList::canonicalUrl(text).isEmpty() ? text : QString();
}

bool Backend::openPaper(const QString &key) {
    const auto paper = m_papers.constFind(key);
    if (paper == m_papers.constEnd())
        return false;
    if (!launcher(Library::openUrl(*paper))) {
        setStatus(tr("No browser launcher found (omarchy-launch-browser or xdg-open)"), true);
        return false;
    }
    return true;
}

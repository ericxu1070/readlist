#include "goal.h"

#include "paperlist.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>

QString Goal::defaultPath() {
    const QString env = qEnvironmentVariable("READLIST_GOAL");
    return env.isEmpty() ? QDir::homePath() + "/.config/readlist/goal" : env;
}

Goal Goal::load(const QString &path) {
    Goal goal;
    QFile file(path.isEmpty() ? defaultPath() : path);
    if (!file.open(QIODevice::ReadOnly))
        return goal;
    for (const QString &line : QString::fromUtf8(file.readAll()).split('\n')) {
        const QString name = line.section(' ', 0, 0).trimmed();
        const QDate date = QDate::fromString(line.section(' ', 1).trimmed(), Qt::ISODate);
        if (name == "deadline")
            goal.deadline = date;
        else if (name == "start")
            goal.start = date;
    }
    return goal;
}

QString Goal::save(const QString &path) const {
    const QString target = path.isEmpty() ? defaultPath() : path;
    QDir().mkpath(QFileInfo(target).absolutePath());
    QSaveFile file(target);
    const QByteArray text = QStringLiteral("deadline %1\nstart %2\n")
                                .arg(deadline.toString(Qt::ISODate), start.toString(Qt::ISODate))
                                .toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(text) < 0 || !file.commit())
        return QStringLiteral("cannot write %1: %2").arg(target, file.errorString());
    return {};
}

QString Goal::clear(const QString &path) {
    QFile file(path.isEmpty() ? defaultPath() : path);
    if (file.exists() && !file.remove())
        return QStringLiteral("cannot remove %1: %2").arg(file.fileName(), file.errorString());
    return {};
}

DayPlan Goal::plan(const PaperList &list, const QDate &today) const {
    DayPlan d;
    if (!isValid())
        return d;
    // Past the deadline, whatever is left is due today.
    d.daysLeft = today <= deadline ? int(today.daysTo(deadline)) + 1 : 1;
    for (const Paper &p : list.done) {
        if (p.read == today)
            ++d.readToday;
        if (p.read.isValid() && (!start.isValid() || p.read >= start))
            ++d.doneSinceStart;
    }
    d.remaining = int(list.queue.size());
    // Counting today's reads keeps the target fixed while you work through it.
    const int total = d.remaining + d.readToday;
    d.target = std::max((total + d.daysLeft - 1) / d.daysLeft, d.readToday);
    d.queuedToday = std::min(d.remaining, d.target - d.readToday);
    return d;
}

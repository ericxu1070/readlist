#pragma once

#include <QDate>
#include <QString>

class PaperList;

// Today's share of a reading goal: the queue spread evenly over the days left,
// recomputed each day, so a missed paper rolls into the next day's count.
struct DayPlan {
    int daysLeft = 0;       // today through the deadline, at least 1
    int target = 0;         // papers to finish today, counting those read today
    int readToday = 0;
    int queuedToday = 0;    // today's unread papers: the first ones in the queue
    int doneSinceStart = 0; // read on or after the goal's start
    int remaining = 0;      // still queued
};

// "Read the queue by <deadline>", kept outside the note in
// ~/.config/readlist/goal (or $READLIST_GOAL) as "deadline" and "start" lines.
struct Goal {
    QDate deadline;
    QDate start;

    bool isValid() const { return deadline.isValid(); }

    static QString defaultPath();
    static Goal load(const QString &path = {});
    QString save(const QString &path = {}) const; // error or empty
    static QString clear(const QString &path = {});

    DayPlan plan(const PaperList &list, const QDate &today = QDate::currentDate()) const;
};

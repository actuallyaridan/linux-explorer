#pragma once

#include <QDate>
#include <QList>
#include <QRegularExpression>
#include <QString>

#include <optional>

class KFileItem;

// What was typed into the search box, split into the words to look for in a
// name and Win7's filters, such as kind:picture, size:>10MB and
// datemodified:last week
//
// A filter with nothing after it yet is ignored, as it is still being typed,
// and one whose value means nothing is searched for as ordinary words
class SearchQuery {
public:
    SearchQuery() = default;

    // The day is given only by the tests, "yesterday" depending on it
    explicit SearchQuery(const QString &typed,
                         const QDate &today = QDate::currentDate());

    // Without the filters
    QString text() const { return m_text; }
    bool hasFilters() const;

    // Only the filters, for a listing whose names were already searched
    SearchQuery withoutText() const;

    // The words as KIO's search worker wants them, which reads them as a
    // regular expression and finds nothing at all when given none
    QString workerPattern() const;

    bool matches(const KFileItem &item) const;

private:
    enum class Kind {
        Document,
        Folder,
        Link,
        Music,
        Picture,
        Program,
        Video,
    };

    // Both ends included, and an absent end is open
    struct SizeRange {
        std::optional<quint64> smallest;
        std::optional<quint64> largest;
    };
    struct DateRange {
        QDate first;
        QDate last;
    };

    static std::optional<Kind> kindFrom(const QString &value);
    static std::optional<SizeRange> sizeFrom(const QString &value);
    static std::optional<DateRange> datesFrom(const QString &value,
                                              const QDate &today);
    static bool isOfKind(const KFileItem &item, Kind kind);

    bool addFilter(const QString &name, const QString &value, const QDate &today);
    void setText(const QString &text);

    QString m_text;
    // Only for words with a * or ? in them
    QRegularExpression m_wildcard;

    QList<Kind> m_kinds;
    QList<SizeRange> m_sizes;
    QList<DateRange> m_dates;
    QStringList m_types;
};

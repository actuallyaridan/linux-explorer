#include "SearchQuery.h"

#include <KFileItem>

#include <QHash>
#include <QLocale>
#include <QMimeDatabase>
#include <QStringList>

namespace {

constexpr quint64 kKilobyte = 1024;
constexpr quint64 kMegabyte = 1024 * kKilobyte;
constexpr quint64 kGigabyte = 1024 * kMegabyte;
constexpr quint64 kTerabyte = 1024 * kGigabyte;

struct Word {
    QString text;
    // Quotes around the whole word make it ordinary text, filter or not
    bool quoted = false;
};

// Split at the spaces outside quotes, and the quotes themselves dropped
QList<Word> wordsIn(const QString &typed)
{
    QList<Word> words;
    Word word;
    bool insideQuotes = false;

    for (const QChar character : typed) {
        if (character == QLatin1Char('"')) {
            if (word.text.isEmpty() && !insideQuotes)
                word.quoted = true;
            insideQuotes = !insideQuotes;
            continue;
        }
        if (character.isSpace() && !insideQuotes) {
            if (!word.text.isEmpty())
                words.append(word);
            word = Word();
            continue;
        }
        word.text += character;
    }
    if (!word.text.isEmpty())
        words.append(word);
    return words;
}

// Takes a leading > >= < <= or = off the value
QString takeComparison(QString &value)
{
    for (const char *sign : {">=", "<=", ">", "<", "="}) {
        const QString comparison = QString::fromLatin1(sign);
        if (value.startsWith(comparison)) {
            value = value.mid(comparison.length()).trimmed();
            return comparison;
        }
    }
    return {};
}

struct Size {
    quint64 bytes = 0;
    quint64 unit = 1;
};

std::optional<Size> sizeIn(const QString &text)
{
    static const QRegularExpression pattern(
        QStringLiteral("^(\\d{1,15}(?:[.,]\\d+)?)\\s*(b|kb|mb|gb|tb)?$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = pattern.match(text.trimmed());
    if (!match.hasMatch())
        return std::nullopt;

    static const QHash<QString, quint64> units = {
        {QStringLiteral("kb"), kKilobyte},
        {QStringLiteral("mb"), kMegabyte},
        {QStringLiteral("gb"), kGigabyte},
        {QStringLiteral("tb"), kTerabyte},
    };

    QString number = match.captured(1);
    number.replace(QLatin1Char(','), QLatin1Char('.'));

    Size size;
    size.unit = units.value(match.captured(2).toLower(), 1);
    const double bytes = number.toDouble() * double(size.unit);
    // More than a number of bytes can hold
    if (bytes >= 1e18)
        return std::nullopt;
    size.bytes = quint64(bytes);
    return size;
}

struct Period {
    QDate first;
    QDate last;
};

Period weekOf(const QDate &day)
{
    // The week starts on Sunday in some countries and Monday in others
    const int firstDay = QLocale::system().firstDayOfWeek();
    const int daysIntoWeek = (day.dayOfWeek() - firstDay + 7) % 7;
    const QDate start = day.addDays(-daysIntoWeek);
    return {start, start.addDays(6)};
}

Period monthOf(const QDate &day)
{
    const QDate start(day.year(), day.month(), 1);
    return {start, start.addMonths(1).addDays(-1)};
}

Period yearOf(int year)
{
    return {QDate(year, 1, 1), QDate(year, 12, 31)};
}

std::optional<Period> periodIn(const QString &text, const QDate &today)
{
    const QString value = text.trimmed().toLower();

    if (value == QLatin1String("today"))
        return Period{today, today};
    if (value == QLatin1String("yesterday"))
        return Period{today.addDays(-1), today.addDays(-1)};
    if (value == QLatin1String("this week"))
        return weekOf(today);
    if (value == QLatin1String("last week"))
        return weekOf(today.addDays(-7));
    if (value == QLatin1String("this month"))
        return monthOf(today);
    if (value == QLatin1String("last month"))
        return monthOf(today.addMonths(-1));
    if (value == QLatin1String("this year"))
        return yearOf(today.year());
    if (value == QLatin1String("last year"))
        return yearOf(today.year() - 1);

    static const QRegularExpression yearOnly(QStringLiteral("^\\d{4}$"));
    if (yearOnly.match(value).hasMatch() && value.toInt() > 0)
        return yearOf(value.toInt());

    const QDate month = QDate::fromString(value, QStringLiteral("yyyy-MM"));
    if (month.isValid())
        return monthOf(month);

    QDate day = QDate::fromString(value, Qt::ISODate);
    if (!day.isValid()) {
        // As the Date modified column writes it, and with the whole year,
        // since a short one is read as being in the last century
        const QLocale locale = QLocale::system();
        QString format = locale.dateFormat(QLocale::ShortFormat);
        if (!format.contains(QLatin1String("yyyy")))
            format.replace(QLatin1String("yy"), QLatin1String("yyyy"));
        day = locale.toDate(value, format);
    }
    if (!day.isValid())
        return std::nullopt;
    return Period{day, day};
}

// The type from the name alone where that is enough, since looking inside
// every file of a big folder on each key press would be slow
QString mimeTypeOf(const KFileItem &item)
{
    if (item.isMimeTypeKnown())
        return item.mimetype();

    const QMimeType fromName =
        QMimeDatabase().mimeTypeForFile(item.name(), QMimeDatabase::MatchExtension);
    if (!fromName.isDefault() || item.isOnRemoteStorage())
        return fromName.name();
    return item.mimetype();
}

bool isDocumentType(const QString &mimeType)
{
    // What a text type or an office document can be is a long list, but every
    // one of them descends from or begins with one of these
    static const QStringList beginnings = {
        QStringLiteral("text/"),
        QStringLiteral("application/pdf"),
        QStringLiteral("application/rtf"),
        QStringLiteral("application/epub"),
        QStringLiteral("application/msword"),
        QStringLiteral("application/vnd.ms-"),
        QStringLiteral("application/vnd.oasis.opendocument"),
        QStringLiteral("application/vnd.openxmlformats-officedocument"),
    };
    for (const QString &beginning : beginnings) {
        if (mimeType.startsWith(beginning))
            return true;
    }
    return false;
}

bool isProgramType(const QString &mimeType)
{
    static const QStringList types = {
        QStringLiteral("application/x-executable"),
        QStringLiteral("application/x-pie-executable"),
        QStringLiteral("application/x-desktop"),
        QStringLiteral("application/x-ms-dos-executable"),
        QStringLiteral("application/x-msdownload"),
        QStringLiteral("application/vnd.microsoft.portable-executable"),
        QStringLiteral("application/x-msi"),
        QStringLiteral("application/vnd.appimage"),
        QStringLiteral("application/x-iso9660-appimage"),
        QStringLiteral("application/x-shellscript"),
        QStringLiteral("text/x-shellscript"),
        QStringLiteral("text/x-sh"),
    };
    return types.contains(mimeType);
}

} // namespace

SearchQuery::SearchQuery(const QString &typed, const QDate &today)
{
    const QList<Word> words = wordsIn(typed);
    QStringList plain;

    for (int i = 0; i < words.size(); ++i) {
        const Word &word = words.at(i);
        const int colon = word.text.indexOf(QLatin1Char(':'));
        if (word.quoted || colon <= 0) {
            plain << word.text;
            continue;
        }

        const QString name = word.text.left(colon).toLower();
        const QString value = word.text.mid(colon + 1);

        // "last week" is the one kind of value with a space in it
        const bool twoWords =
            value.endsWith(QLatin1String("this"), Qt::CaseInsensitive)
            || value.endsWith(QLatin1String("last"), Qt::CaseInsensitive);
        if (twoWords && i + 1 < words.size()) {
            const QString both = value + QLatin1Char(' ') + words.at(i + 1).text;
            if (addFilter(name, both, today)) {
                ++i;
                continue;
            }
        }

        if (!addFilter(name, value, today))
            plain << word.text;
    }

    setText(plain.join(QLatin1Char(' ')));
}

void SearchQuery::setText(const QString &text)
{
    m_text = text;

    const bool hasWildcard =
        text.contains(QLatin1Char('*')) || text.contains(QLatin1Char('?'));
    if (!hasWildcard) {
        m_wildcard = QRegularExpression();
        return;
    }

    // Not Qt's own conversion, whose * stops at a slash and whose [ is special
    QString pattern = QRegularExpression::escape(text);
    pattern.replace(QLatin1String("\\*"), QLatin1String(".*"));
    pattern.replace(QLatin1String("\\?"), QLatin1String("."));
    m_wildcard = QRegularExpression(QStringLiteral("^%1$").arg(pattern),
                                    QRegularExpression::CaseInsensitiveOption);
}

bool SearchQuery::addFilter(const QString &name, const QString &value,
                            const QDate &today)
{
    if (name == QLatin1String("kind")) {
        if (value.isEmpty())
            return true;
        const std::optional<Kind> kind = kindFrom(value);
        if (!kind)
            return false;
        m_kinds.append(*kind);
        return true;
    }

    // Nothing after the sign either means it is still being typed
    QString withoutSign = value;
    takeComparison(withoutSign);

    if (name == QLatin1String("size")) {
        if (withoutSign.isEmpty())
            return true;
        const std::optional<SizeRange> size = sizeFrom(value);
        if (!size)
            return false;
        m_sizes.append(*size);
        return true;
    }

    const bool isDate = name == QLatin1String("datemodified")
        || name == QLatin1String("modified") || name == QLatin1String("date");
    if (isDate) {
        if (withoutSign.isEmpty())
            return true;
        const std::optional<DateRange> dates = datesFrom(value, today);
        if (!dates)
            return false;
        m_dates.append(*dates);
        return true;
    }

    if (name == QLatin1String("ext") || name == QLatin1String("type")) {
        QString type = withoutSign;
        if (type.startsWith(QLatin1Char('*')))
            type.remove(0, 1);
        if (type.startsWith(QLatin1Char('.')))
            type.remove(0, 1);
        if (!type.isEmpty())
            m_types.append(type);
        return true;
    }

    return false;
}

std::optional<SearchQuery::Kind> SearchQuery::kindFrom(const QString &value)
{
    QString kind = value.toLower();
    if (kind.startsWith(QLatin1Char('=')))
        kind.remove(0, 1);

    static const QHash<QString, Kind> kinds = {
        {QStringLiteral("doc"), Kind::Document},
        {QStringLiteral("docs"), Kind::Document},
        {QStringLiteral("document"), Kind::Document},
        {QStringLiteral("documents"), Kind::Document},
        {QStringLiteral("folder"), Kind::Folder},
        {QStringLiteral("folders"), Kind::Folder},
        {QStringLiteral("link"), Kind::Link},
        {QStringLiteral("links"), Kind::Link},
        {QStringLiteral("music"), Kind::Music},
        {QStringLiteral("song"), Kind::Music},
        {QStringLiteral("songs"), Kind::Music},
        {QStringLiteral("pic"), Kind::Picture},
        {QStringLiteral("pics"), Kind::Picture},
        {QStringLiteral("picture"), Kind::Picture},
        {QStringLiteral("pictures"), Kind::Picture},
        {QStringLiteral("program"), Kind::Program},
        {QStringLiteral("programs"), Kind::Program},
        {QStringLiteral("movie"), Kind::Video},
        {QStringLiteral("movies"), Kind::Video},
        {QStringLiteral("video"), Kind::Video},
        {QStringLiteral("videos"), Kind::Video},
    };
    const auto found = kinds.constFind(kind);
    if (found == kinds.constEnd())
        return std::nullopt;
    return found.value();
}

std::optional<SearchQuery::SizeRange> SearchQuery::sizeFrom(const QString &value)
{
    // Win7's own names, each beginning where the last one ends
    static const QHash<QString, SizeRange> named = {
        {QStringLiteral("empty"), {0, 0}},
        {QStringLiteral("tiny"), {1, 10 * kKilobyte}},
        {QStringLiteral("small"), {10 * kKilobyte + 1, 100 * kKilobyte}},
        {QStringLiteral("medium"), {100 * kKilobyte + 1, kMegabyte}},
        {QStringLiteral("large"), {kMegabyte + 1, 16 * kMegabyte}},
        {QStringLiteral("huge"), {16 * kMegabyte + 1, 128 * kMegabyte}},
        {QStringLiteral("gigantic"), {128 * kMegabyte + 1, std::nullopt}},
    };

    QString rest = value.trimmed().toLower();
    const QString comparison = takeComparison(rest);

    const auto name = named.constFind(rest);
    if (name != named.constEnd()) {
        if (comparison.isEmpty() || comparison == QLatin1String("="))
            return name.value();
        return std::nullopt;
    }

    const int dots = rest.indexOf(QLatin1String(".."));
    if (dots >= 0 && comparison.isEmpty()) {
        const std::optional<Size> from = sizeIn(rest.left(dots));
        const std::optional<Size> to = sizeIn(rest.mid(dots + 2));
        if (!from || !to)
            return std::nullopt;
        return SizeRange{from->bytes, to->bytes};
    }

    const std::optional<Size> size = sizeIn(rest);
    if (!size)
        return std::nullopt;

    if (comparison == QLatin1String(">"))
        return SizeRange{size->bytes + 1, std::nullopt};
    if (comparison == QLatin1String(">="))
        return SizeRange{size->bytes, std::nullopt};
    if (comparison == QLatin1String("<="))
        return SizeRange{std::nullopt, size->bytes};
    if (comparison == QLatin1String("<")) {
        // Nothing is smaller than nothing
        if (size->bytes == 0)
            return std::nullopt;
        return SizeRange{std::nullopt, size->bytes - 1};
    }

    // Hardly any file is exactly 5 MB, so it means 5 MB and a bit as well
    return SizeRange{size->bytes, size->bytes + size->unit - 1};
}

std::optional<SearchQuery::DateRange> SearchQuery::datesFrom(const QString &value,
                                                             const QDate &today)
{
    QString rest = value.trimmed();
    const QString comparison = takeComparison(rest);

    const int dots = rest.indexOf(QLatin1String(".."));
    if (dots >= 0 && comparison.isEmpty()) {
        const std::optional<Period> from = periodIn(rest.left(dots), today);
        const std::optional<Period> to = periodIn(rest.mid(dots + 2), today);
        if (!from || !to)
            return std::nullopt;
        return DateRange{from->first, to->last};
    }

    const std::optional<Period> period = periodIn(rest, today);
    if (!period)
        return std::nullopt;

    // An invalid date is an open end
    if (comparison == QLatin1String(">"))
        return DateRange{period->last.addDays(1), QDate()};
    if (comparison == QLatin1String(">="))
        return DateRange{period->first, QDate()};
    if (comparison == QLatin1String("<"))
        return DateRange{QDate(), period->first.addDays(-1)};
    if (comparison == QLatin1String("<="))
        return DateRange{QDate(), period->last};
    return DateRange{period->first, period->last};
}

bool SearchQuery::hasFilters() const
{
    return !m_kinds.isEmpty() || !m_sizes.isEmpty() || !m_dates.isEmpty()
        || !m_types.isEmpty();
}

SearchQuery SearchQuery::withoutText() const
{
    SearchQuery filters = *this;
    filters.setText(QString());
    return filters;
}

QString SearchQuery::workerPattern() const
{
    // Any name at all, for a search made of filters only
    if (m_text.isEmpty())
        return QStringLiteral(".");
    if (!m_wildcard.pattern().isEmpty())
        return m_wildcard.pattern();
    return QRegularExpression::escape(m_text);
}

bool SearchQuery::isOfKind(const KFileItem &item, Kind kind)
{
    switch (kind) {
    case Kind::Folder:
        return item.isDir();
    case Kind::Link:
        return item.isLink();
    default:
        break;
    }

    if (item.isDir())
        return false;

    const QString mimeType = mimeTypeOf(item);
    switch (kind) {
    case Kind::Document:
        // A script is text too, but its kind is what it does
        return isDocumentType(mimeType) && !isProgramType(mimeType);
    case Kind::Music:
        return mimeType.startsWith(QLatin1String("audio/"));
    case Kind::Picture:
        return mimeType.startsWith(QLatin1String("image/"));
    case Kind::Program:
        return isProgramType(mimeType);
    case Kind::Video:
        return mimeType.startsWith(QLatin1String("video/"));
    default:
        return false;
    }
}

bool SearchQuery::matches(const KFileItem &item) const
{
    if (!m_wildcard.pattern().isEmpty()) {
        if (!m_wildcard.match(item.text()).hasMatch())
            return false;
    } else if (!item.text().contains(m_text, Qt::CaseInsensitive)) {
        return false;
    }

    for (const SizeRange &range : m_sizes) {
        // A folder's own size says nothing about what is in it
        if (item.isDir())
            return false;
        if (range.smallest && item.size() < *range.smallest)
            return false;
        if (range.largest && item.size() > *range.largest)
            return false;
    }

    if (!m_dates.isEmpty()) {
        const QDate modified =
            item.time(KFileItem::ModificationTime).toLocalTime().date();
        if (!modified.isValid())
            return false;
        for (const DateRange &range : m_dates) {
            if (range.first.isValid() && modified < range.first)
                return false;
            if (range.last.isValid() && modified > range.last)
                return false;
        }
    }

    for (const QString &type : m_types) {
        const bool isExtension =
            item.name().endsWith(QLatin1Char('.') + type, Qt::CaseInsensitive);
        const bool isDescription =
            item.mimeComment().contains(type, Qt::CaseInsensitive);
        if (item.isDir() || (!isExtension && !isDescription))
            return false;
    }

    // Last, being the one that may have to look inside the file, and any of
    // them will do, nothing being both a picture and a song
    if (m_kinds.isEmpty())
        return true;
    for (const Kind kind : m_kinds) {
        if (isOfKind(item, kind))
            return true;
    }
    return false;
}

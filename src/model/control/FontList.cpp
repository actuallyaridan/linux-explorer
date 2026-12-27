#include "model/control/FontList.h"

#include <KConfig>
#include <KConfigGroup>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLocale>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <fontconfig/fontconfig.h>

#include <algorithm>
#include <memory>

namespace ControlPanel {

namespace {

// A script fonts are made for. Which scripts a font can write comes from the
// languages fontconfig says it covers
struct Script {
    const char *name;
    const char *sample;
    // As fontconfig names it, and how the user's own language starts
    const char *language;
    // The keyboard layouts that type it
    const char *layouts;
};

constexpr Script kScripts[] = {
    { "Hebrew",     "אבג", "he",  "il" },
    { "Arabic",     "أبج", "ar",  "ara,ir,iq,sy,ma,eg,dz,af,pk" },
    { "Thai",       "กคฎ", "th",  "th" },
    { "Devanagari", "अबक", "hi",  "in,np" },
    { "Bengali",    "অআই", "bn",  "bd" },
    { "Tamil",      "அஆஇ", "ta",  "" },
    { "Telugu",     "అఆఇ", "te",  "" },
    { "Gujarati",   "અઆઇ", "gu",  "" },
    { "Gurmukhi",   "ਅਆਇ", "pa",  "" },
    { "Kannada",    "ಅಆಇ", "kn",  "" },
    { "Malayalam",  "അആഇ", "ml",  "" },
    { "Odia",       "ଅଆଇ", "or",  "" },
    { "Sinhala",    "අආඇ", "si",  "lk" },
    { "Khmer",      "កខគ", "km",  "kh" },
    { "Lao",        "ກຂຄ", "lo",  "la" },
    { "Burmese",    "ကခဂ", "my",  "mm" },
    { "Tibetan",    "ཀཁག", "bo",  "" },
    { "Georgian",   "აბგ", "ka",  "ge" },
    { "Armenian",   "ԱԲԳ", "hy",  "am" },
    { "Ethiopic",   "ሀለሐ", "am",  "et" },
    { "Cherokee",   "ᎠᎡᎢ", "chr", "" },
    { "Syriac",     "ܐܒܓ", "syr", "" },
    { "Thaana",     "ހށނ", "dv",  "mv" },
};

// Apart from the rest, as fonts for one of these often cover the others too
constexpr Script kEastAsian[] = {
    { "Korean",              "한글",   "ko",    "kr" },
    { "Japanese",            "あア亜", "ja",    "jp" },
    { "Simplified Chinese",  "简体字", "zh-cn", "cn" },
    { "Traditional Chinese", "繁體字", "zh-tw", "tw" },
};

struct ConfigDeleter {
    void operator()(FcConfig *config) const { FcConfigDestroy(config); }
};
using Config = std::unique_ptr<FcConfig, ConfigDeleter>;

QString hiddenFontsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/fontconfig/conf.d/60-linux-explorer-hidden-fonts.conf");
}

QStringList hiddenFamilies()
{
    QStringList families;
    QFile file(hiddenFontsFile());
    if (!file.open(QIODevice::ReadOnly))
        return families;
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        if (xml.readNextStartElement() || xml.isStartElement()) {
            if (xml.name() == QLatin1String("string"))
                families << xml.readElementText();
        }
    }
    return families;
}

// Every font in the folders fontconfig looks in, without the rules that leave
// some of them out, which is the only way to see the hidden ones
Config configWithoutRules(FcConfig *active)
{
    QByteArray description;
    QXmlStreamWriter xml(&description);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("fontconfig"));
    const auto addFolders = [&xml](FcStrList *folders, const QString &element) {
        while (const FcChar8 *folder = FcStrListNext(folders)) {
            xml.writeTextElement(element,
                QFile::decodeName(reinterpret_cast<const char *>(folder)));
        }
        FcStrListDone(folders);
    };
    addFolders(FcConfigGetFontDirs(active), QStringLiteral("dir"));
    addFolders(FcConfigGetCacheDirs(active), QStringLiteral("cachedir"));
    xml.writeEndElement();
    xml.writeEndDocument();

    Config all(FcConfigCreate());
    const auto *buffer = reinterpret_cast<const FcChar8 *>(description.constData());
    if (!FcConfigParseAndLoadFromMemory(all.get(), buffer, FcTrue)
        || !FcConfigBuildFonts(all.get()))
        return nullptr;
    return all;
}

QString stringAt(FcPattern *font, const char *object, int index)
{
    FcChar8 *value = nullptr;
    if (FcPatternGetString(font, object, index, &value) != FcResultMatch)
        return {};
    return QString::fromUtf8(reinterpret_cast<const char *>(value));
}

// Fonts can carry their names in several languages
QString englishName(FcPattern *font, const char *object, const char *languageObject)
{
    for (int i = 0; ; ++i) {
        const QString language = stringAt(font, languageObject, i);
        if (language.isEmpty())
            break;
        if (language == QLatin1String("en"))
            return stringAt(font, object, i);
    }
    return stringAt(font, object, 0);
}

bool covers(FcPattern *font, const char *language)
{
    FcLangSet *languages = nullptr;
    if (FcPatternGetLangSet(font, FC_LANG, 0, &languages) != FcResultMatch)
        return false;
    const auto *name = reinterpret_cast<const FcChar8 *>(language);
    return FcLangSetHasLang(languages, name) == FcLangEqual;
}

// Whether the user reads or types a script, going by the languages and the
// keyboard layouts they have set
bool usesScript(const Script &script)
{
    static const QStringList languages = QLocale::system().uiLanguages();
    static const QStringList layouts = [] {
        const KConfig config(QStringLiteral("kxkbrc"));
        return config.group(QStringLiteral("Layout"))
            .readEntry("LayoutList", QString()).split(QLatin1Char(','));
    }();

    const QString language = QString::fromLatin1(script.language);
    for (const QString &own : languages) {
        if (own.startsWith(language, Qt::CaseInsensitive))
            return true;
        // Chinese goes by the kind of characters instead
        if (language == QLatin1String("zh-cn") && own.startsWith(QLatin1String("zh-Hans")))
            return true;
        if (language == QLatin1String("zh-tw") && own.startsWith(QLatin1String("zh-Hant")))
            return true;
    }
    const QStringList typing =
        QString::fromLatin1(script.layouts).split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &layout : typing) {
        if (layouts.contains(layout))
            return true;
    }
    return false;
}

void describe(FontFamily &family, const Script &script)
{
    family.sample = QString::fromUtf8(script.sample);
    family.designedFor = QString::fromLatin1(script.name);
    family.foreign = !usesScript(script);
}

// Fonts for the scripts of East Asia are told apart by their name when they
// cover each other's characters
const Script *eastAsianScript(FcPattern *font, const QString &name)
{
    QList<const Script *> covered;
    for (const Script &script : kEastAsian) {
        if (covers(font, script.language))
            covered << &script;
    }
    if (covered.isEmpty())
        return nullptr;

    const QStringList words = name.split(QLatin1Char(' '));
    if (words.contains(QLatin1String("KR")))
        return &kEastAsian[0];
    if (words.contains(QLatin1String("JP")))
        return &kEastAsian[1];
    if (words.contains(QLatin1String("SC")))
        return &kEastAsian[2];
    if (words.contains(QLatin1String("TC")) || words.contains(QLatin1String("HK")))
        return &kEastAsian[3];
    return covered.first();
}

// The first few characters of a font that has neither Latin nor a script from
// the table, which are its symbols when it has any
void describeByCharacters(FontFamily &family, FcCharSet *characters)
{
    const char32_t smiley = 0x1F600;
    if (FcCharSetHasChar(characters, smiley)) {
        family.sample = QString::fromUcs4(&smiley, 1);
        family.designedFor = QStringLiteral("Symbol");
        return;
    }

    QString letters;
    QString symbols;
    FcChar32 map[FC_CHARSET_MAP_SIZE];
    FcChar32 next = 0;
    for (FcChar32 base = FcCharSetFirstPage(characters, map, &next);
         base != FC_CHARSET_DONE && letters.size() < 3;
         base = FcCharSetNextPage(characters, map, &next)) {
        for (int bit = 0; bit < FC_CHARSET_MAP_SIZE * 32; ++bit) {
            if (!(map[bit / 32] & (1u << (bit % 32))))
                continue;
            const char32_t character = base + bit;
            // Digits and punctuation are in every font and say nothing
            if (character < 0xA1)
                continue;
            if (QChar::isLetter(character) && letters.size() < 3)
                letters += QString::fromUcs4(&character, 1);
            else if (!QChar::isSpace(character) && !QChar::isMark(character)
                     && QChar::category(character) != QChar::Other_Format
                     && symbols.size() < 3)
                symbols += QString::fromUcs4(&character, 1);
        }
    }

    if (!letters.isEmpty()) {
        family.sample = letters;
        family.designedFor = QStringLiteral("Other");
        family.foreign = true;
    } else {
        family.sample = symbols;
        family.designedFor = QStringLiteral("Symbol");
    }
}

// Win7 keeps a list of what its own fonts were made for. For any font, the one
// script it covers beside Latin is what it was made for, while one that covers
// several, or Greek and Cyrillic too, is a Latin font that covers a lot
void describe(FontFamily &family, FcPattern *font)
{
    family.sample = QStringLiteral("Abg");
    family.designedFor = QStringLiteral("Latin");

    FcCharSet *characters = nullptr;
    if (FcPatternGetCharSet(font, FC_CHARSET, 0, &characters) != FcResultMatch)
        return;
    const bool latin = FcCharSetHasChar(characters, 'A')
                       && FcCharSetHasChar(characters, 'b')
                       && FcCharSetHasChar(characters, 'g');

    QList<const Script *> covered;
    for (const Script &script : kScripts) {
        if (covers(font, script.language))
            covered << &script;
    }

    if (covered.isEmpty()) {
        const Script *eastAsian = eastAsianScript(font, family.name);
        if (eastAsian)
            describe(family, *eastAsian);
        else if (!latin)
            describeByCharacters(family, characters);
        return;
    }
    if (!latin || (covered.size() == 1 && !covers(font, "ru") && !covers(font, "el")))
        describe(family, *covered.first());
}

int numberOf(FcPattern *font, const char *object)
{
    int value = 0;
    FcPatternGetInteger(font, object, 0, &value);
    return value;
}

// A variable font is listed once as itself and once for each of its styles, so
// itself only counts when it has none
bool isVariable(FcPattern *font)
{
    FcBool variable = FcFalse;
    FcPatternGetBool(font, FC_VARIABLE, 0, &variable);
    return variable;
}

void addFont(QMap<QString, FontFamily> &families, FcPattern *font, bool hidden)
{
    // The bitmap fonts of old terminals, which programs do not offer either
    FcBool scalable = FcFalse;
    FcBool color = FcFalse;
    FcPatternGetBool(font, FC_SCALABLE, 0, &scalable);
    FcPatternGetBool(font, FC_COLOR, 0, &color);
    if (!scalable && !color)
        return;
    const QString name = englishName(font, FC_FAMILY, FC_FAMILYLANG);
    // Names with a dot are parts of the desktop, not for choosing
    if (name.isEmpty() || name.startsWith(QLatin1Char('.')))
        return;

    if (isVariable(font) && families.contains(name.toCaseFolded()))
        return;

    FontFamily &family = families[name.toCaseFolded()];
    if (family.name.isEmpty()) {
        family.name = name;
        family.hidden = hidden;
        describe(family, font);
    }

    QString style = englishName(font, FC_STYLE, FC_STYLELANG);
    if (style.isEmpty())
        style = QStringLiteral("Regular");
    const QString file = stringAt(font, FC_FILE, 0);
    for (FontFace &face : family.faces) {
        if (face.style == style) {
            if (!face.files.contains(file))
                face.files << file;
            return;
        }
    }
    double weight = FC_WEIGHT_REGULAR;
    FcPatternGetDouble(font, FC_WEIGHT, 0, &weight);
    family.faces << FontFace{ style, { file }, int(weight), numberOf(font, FC_SLANT) };
}

} // namespace

const FontFace &FontFamily::regular() const
{
    const auto distance = [](const FontFace &face) {
        int result = qAbs(face.weight - FC_WEIGHT_REGULAR);
        if (face.slant != FC_SLANT_ROMAN)
            result += 1000;
        // Before Narrow and Condensed, which can weigh the same
        if (face.style != QLatin1String("Regular"))
            result += 1;
        return result;
    };
    return *std::min_element(faces.cbegin(), faces.cend(),
                             [&distance](const FontFace &a, const FontFace &b) {
        return distance(a) < distance(b);
    });
}

QStringList FontFamily::files() const
{
    QStringList all;
    for (const FontFace &face : faces)
        all << face.files;
    all.removeDuplicates();
    return all;
}

QString FontFamily::displayName() const
{
    if (faces.size() == 1)
        return name + QLatin1Char(' ') + faces.first().style;
    return name;
}

QList<FontFamily> FontList::gather()
{
    // Loaded anew, as the program's own copy is from when it started
    const Config active(FcInitLoadConfigAndFonts());
    if (!active)
        return {};

    QMap<QString, FontFamily> families;
    const FcFontSet *fonts = FcConfigGetFonts(active.get(), FcSetSystem);
    for (const bool variable : { false, true }) {
        for (int i = 0; fonts && i < fonts->nfont; ++i) {
            if (isVariable(fonts->fonts[i]) == variable)
                addFont(families, fonts->fonts[i], false);
        }
    }

    const QStringList hidden = hiddenFamilies();
    if (!hidden.isEmpty()) {
        const Config all = configWithoutRules(active.get());
        const FcFontSet *every = nullptr;
        if (all)
            every = FcConfigGetFonts(all.get(), FcSetSystem);
        for (int i = 0; every && i < every->nfont; ++i) {
            FcPattern *font = every->fonts[i];
            if (hidden.contains(englishName(font, FC_FAMILY, FC_FAMILYLANG),
                                Qt::CaseInsensitive))
                addFont(families, font, true);
        }
    }

    QList<FontFamily> result = families.values();
    for (FontFamily &family : result) {
        std::stable_sort(family.faces.begin(), family.faces.end(),
                         [](const FontFace &a, const FontFace &b) {
            if (a.weight != b.weight)
                return a.weight < b.weight;
            return a.slant < b.slant;
        });
    }
    return result;
}

bool FontList::setHidden(const QStringList &families, bool hidden)
{
    QStringList all = hiddenFamilies();
    for (const QString &family : families) {
        all.removeAll(family);
        if (hidden)
            all << family;
    }

    const QString path = hiddenFontsFile();
    if (all.isEmpty())
        return !QFile::exists(path) || QFile::remove(path);

    if (!QDir().mkpath(QFileInfo(path).path()))
        return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;

    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeDTD(QStringLiteral("<!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\">"));
    xml.writeStartElement(QStringLiteral("fontconfig"));
    xml.writeComment(QStringLiteral(" The fonts hidden on Explorer's Fonts page "));
    xml.writeStartElement(QStringLiteral("selectfont"));
    for (const QString &family : std::as_const(all)) {
        xml.writeStartElement(QStringLiteral("rejectfont"));
        xml.writeStartElement(QStringLiteral("pattern"));
        xml.writeStartElement(QStringLiteral("patelt"));
        xml.writeAttribute(QStringLiteral("name"), QStringLiteral("family"));
        xml.writeTextElement(QStringLiteral("string"), family);
        xml.writeEndElement();
        xml.writeEndElement();
        xml.writeEndElement();
    }
    xml.writeEndDocument();
    return file.commit();
}

bool FontList::isProtected(const QString &family)
{
    // AeroThemePlasma asks for Segoe UI by name
    if (family.startsWith(QLatin1String("Segoe UI"), Qt::CaseInsensitive))
        return true;

    QStringList used = { QGuiApplication::font().family() };
    for (const auto purpose : { QFontDatabase::GeneralFont, QFontDatabase::FixedFont,
                                QFontDatabase::TitleFont,
                                QFontDatabase::SmallestReadableFont })
        used << QFontDatabase::systemFont(purpose).family();
    // Those chosen in the settings that Qt does not know, such as the toolbars'
    const KConfig config(QStringLiteral("kdeglobals"));
    const KConfigGroup general = config.group(QStringLiteral("General"));
    for (const char *key : { "font", "fixed", "menuFont", "toolBarFont",
                             "smallestReadableFont" })
        used << general.readEntry(key, QString()).section(QLatin1Char(','), 0, 0);
    used << config.group(QStringLiteral("WM")).readEntry("activeFont", QString())
                .section(QLatin1Char(','), 0, 0);

    // What programs get when they only ask for a kind of font
    for (const char *kind : { "sans-serif", "serif", "monospace" }) {
        FcPattern *pattern = FcNameParse(reinterpret_cast<const FcChar8 *>(kind));
        FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
        FcDefaultSubstitute(pattern);
        FcResult result = FcResultNoMatch;
        FcPattern *match = FcFontMatch(nullptr, pattern, &result);
        if (match) {
            used << englishName(match, FC_FAMILY, FC_FAMILYLANG);
            FcPatternDestroy(match);
        }
        FcPatternDestroy(pattern);
    }
    return used.contains(family, Qt::CaseInsensitive);
}

} // namespace ControlPanel

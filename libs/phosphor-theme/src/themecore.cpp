// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "themecore.h"

#include <QChar>

#include <algorithm>
#include <charconv>
#include <cmath>

namespace PhosphorTheme::ThemeCore {

namespace {

constexpr bool isAsciiSpace(char16_t c) noexcept
{
    return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == u'\f' || c == u'\v';
}

constexpr bool isAsciiAlpha(char16_t c) noexcept
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z');
}

constexpr bool isAsciiDigit(char16_t c) noexcept
{
    return c >= u'0' && c <= u'9';
}

constexpr bool isIdentStart(char16_t c) noexcept
{
    return isAsciiAlpha(c) || c == u'_';
}

constexpr bool isIdentContinue(char16_t c) noexcept
{
    return isAsciiAlpha(c) || isAsciiDigit(c) || c == u'_';
}

constexpr char16_t kHexUpper[16] = {
    u'0', u'1', u'2', u'3', u'4', u'5', u'6', u'7', u'8', u'9', u'A', u'B', u'C', u'D', u'E', u'F',
};

inline void writeHexByte(uint32_t value, char16_t* dst) noexcept
{
    dst[0] = kHexUpper[(value >> 4) & 0x0Fu];
    dst[1] = kHexUpper[value & 0x0Fu];
}

inline qsizetype writeUint8(uint32_t value, char16_t* dst) noexcept
{
    if (value >= 100u) {
        dst[0] = static_cast<char16_t>(u'0' + (value / 100u));
        dst[1] = static_cast<char16_t>(u'0' + ((value / 10u) % 10u));
        dst[2] = static_cast<char16_t>(u'0' + (value % 10u));
        return 3;
    }
    if (value >= 10u) {
        dst[0] = static_cast<char16_t>(u'0' + (value / 10u));
        dst[1] = static_cast<char16_t>(u'0' + (value % 10u));
        return 2;
    }
    dst[0] = static_cast<char16_t>(u'0' + value);
    return 1;
}

inline qsizetype writeAlpha3(float alphaF, char16_t* dst) noexcept
{
    char ascii[32];
    const auto [ptr, ec] =
        std::to_chars(ascii, ascii + sizeof(ascii), static_cast<double>(alphaF), std::chars_format::fixed, 3);
    if (ec != std::errc{}) {
        dst[0] = u'0';
        dst[1] = u'.';
        dst[2] = u'0';
        dst[3] = u'0';
        dst[4] = u'0';
        return 5;
    }
    const qsizetype len = static_cast<qsizetype>(ptr - ascii);
    for (qsizetype i = 0; i < len; ++i) {
        dst[i] = static_cast<char16_t>(static_cast<unsigned char>(ascii[i]));
    }
    return len;
}

inline double hueToChannel(double p, double q, double t) noexcept
{
    if (t < 0.0) {
        t += 1.0;
    } else if (t > 1.0) {
        t -= 1.0;
    }
    if (t < 1.0 / 6.0) {
        return p + (q - p) * 6.0 * t;
    }
    if (t < 0.5) {
        return q;
    }
    if (t < 2.0 / 3.0) {
        return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
    }
    return p;
}

} // namespace

bool findNextPlaceholder(QStringView source, qsizetype from, PlaceholderSpan& out) noexcept
{
    const qsizetype len = source.size();
    const char16_t* const data = source.utf16();
    if (from < 0 || from >= len) {
        return false;
    }

    qsizetype pos = from;
    while (pos + 4 < len) {
        if (data[pos] != u'{' || data[pos + 1] != u'{') {
            ++pos;
            continue;
        }

        qsizetype i = pos + 2;
        while (i < len && isAsciiSpace(data[i])) {
            ++i;
        }
        if (i >= len || !isIdentStart(data[i])) {
            ++pos;
            continue;
        }
        const qsizetype nameStart = i;
        ++i;
        while (i < len && isIdentContinue(data[i])) {
            ++i;
        }
        const qsizetype nameEnd = i;

        while (i < len && isAsciiSpace(data[i])) {
            ++i;
        }

        qsizetype fieldStart = 0;
        qsizetype fieldEnd = 0;
        if (i < len && data[i] == u'.') {
            ++i;
            while (i < len && isAsciiSpace(data[i])) {
                ++i;
            }
            if (i >= len || !isAsciiAlpha(data[i])) {
                ++pos;
                continue;
            }
            fieldStart = i;
            ++i;
            while (i < len && isAsciiAlpha(data[i])) {
                ++i;
            }
            fieldEnd = i;
            while (i < len && isAsciiSpace(data[i])) {
                ++i;
            }
        }

        if (i + 1 < len && data[i] == u'}' && data[i + 1] == u'}') {
            out.start = pos;
            out.end = i + 2;
            out.name = source.mid(nameStart, nameEnd - nameStart);
            out.field = fieldEnd > fieldStart ? source.mid(fieldStart, fieldEnd - fieldStart) : QStringView{};
            return true;
        }

        ++pos;
    }
    return false;
}

ColorField parseColorField(QStringView field) noexcept
{
    if (field.isEmpty() || field == u"hex") {
        return ColorField::Hex;
    }
    if (field == u"hexa") {
        return ColorField::Hexa;
    }
    if (field == u"r" || field == u"red") {
        return ColorField::Red;
    }
    if (field == u"g" || field == u"green") {
        return ColorField::Green;
    }
    if (field == u"b" || field == u"blue") {
        return ColorField::Blue;
    }
    if (field == u"a" || field == u"alpha") {
        return ColorField::Alpha;
    }
    if (field == u"rgb") {
        return ColorField::Rgb;
    }
    if (field == u"rgba") {
        return ColorField::Rgba;
    }
    return ColorField::Unknown;
}

qsizetype formatColorField(uint32_t argb, float alphaF, ColorField field, char16_t (&out)[48]) noexcept
{
    const uint32_t a = (argb >> 24) & 0xFFu;
    const uint32_t r = (argb >> 16) & 0xFFu;
    const uint32_t g = (argb >> 8) & 0xFFu;
    const uint32_t b = argb & 0xFFu;

    switch (field) {
    case ColorField::Hex:
    case ColorField::Unknown:
        out[0] = u'#';
        writeHexByte(r, out + 1);
        writeHexByte(g, out + 3);
        writeHexByte(b, out + 5);
        return 7;
    case ColorField::Hexa:
        out[0] = u'#';
        writeHexByte(a, out + 1);
        writeHexByte(r, out + 3);
        writeHexByte(g, out + 5);
        writeHexByte(b, out + 7);
        return 9;
    case ColorField::Red:
        return writeUint8(r, out);
    case ColorField::Green:
        return writeUint8(g, out);
    case ColorField::Blue:
        return writeUint8(b, out);
    case ColorField::Alpha:
        return writeAlpha3(alphaF, out);
    case ColorField::Rgb: {
        qsizetype n = writeUint8(r, out);
        out[n++] = u',';
        out[n++] = u' ';
        n += writeUint8(g, out + n);
        out[n++] = u',';
        out[n++] = u' ';
        n += writeUint8(b, out + n);
        return n;
    }
    case ColorField::Rgba: {
        qsizetype n = writeUint8(r, out);
        out[n++] = u',';
        out[n++] = u' ';
        n += writeUint8(g, out + n);
        out[n++] = u',';
        out[n++] = u' ';
        n += writeUint8(b, out + n);
        out[n++] = u',';
        out[n++] = u' ';
        n += writeAlpha3(alphaF, out + n);
        return n;
    }
    }
    return 0;
}

double srgbChannelLinear(double channel) noexcept
{
    return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
}

double srgbLuminance(double r, double g, double b) noexcept
{
    return 0.2126 * srgbChannelLinear(r) + 0.7152 * srgbChannelLinear(g) + 0.0722 * srgbChannelLinear(b);
}

RgbF hslToRgb(double hue, double saturation, double lightness) noexcept
{
    const double l = std::clamp(lightness, 0.0, 1.0);
    const double s = std::clamp(saturation, 0.0, 1.0);
    if (s == 0.0 || hue < 0.0) {
        return {l, l, l};
    }
    const double h = hue - std::floor(hue);
    const double q = l < 0.5 ? l * (1.0 + s) : l + s - l * s;
    const double p = 2.0 * l - q;
    return {
        hueToChannel(p, q, h + 1.0 / 3.0),
        hueToChannel(p, q, h),
        hueToChannel(p, q, h - 1.0 / 3.0),
    };
}

RgbF readableOnBackgrounds(double hue, double saturation, double seedLightness, const double (&bgLum)[3],
                           bool light) noexcept
{
    const double clampedHue = std::max(0.0, hue);
    const double clampedSat = std::min(0.72, saturation);
    double level = light ? std::min(0.38, seedLightness) : std::max(0.72, seedLightness);
    for (int step = 0; step < 40; ++step) {
        const RgbF candidate = hslToRgb(clampedHue, clampedSat, std::clamp(level, 0.0, 1.0));
        const double value = srgbLuminance(candidate.r, candidate.g, candidate.b);
        bool passes = true;
        for (const double other : bgLum) {
            if ((std::max(value, other) + 0.05) / (std::min(value, other) + 0.05) < 4.5) {
                passes = false;
                break;
            }
        }
        if (passes) {
            return candidate;
        }
        level += light ? -0.02 : 0.02;
    }
    return light ? RgbF{0.0, 0.0, 0.0} : RgbF{1.0, 1.0, 1.0};
}

bool isValidPaletteTokenName(QStringView name) noexcept
{
    const qsizetype len = name.size();
    if (len < 1 || len > 64) {
        return false;
    }
    const char16_t* const data = name.utf16();
    if (data[0] < u'a' || data[0] > u'z') {
        return false;
    }
    for (qsizetype i = 1; i < len; ++i) {
        const char16_t c = data[i];
        if (!((c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9') || c == u'_')) {
            return false;
        }
    }
    return true;
}

bool isValidGpuId(QStringView id) noexcept
{
    const qsizetype len = id.size();
    if (len > 80) {
        return false;
    }
    const char16_t* const data = id.utf16();
    for (qsizetype i = 0; i < len; ++i) {
        const char16_t c = data[i];
        if (!isAsciiAlpha(c) && !isAsciiDigit(c) && c != u'_' && c != u'.' && c != u':' && c != u'-') {
            return false;
        }
    }
    return true;
}

bool isValidBarWidgetId(QStringView id) noexcept
{
    const qsizetype len = id.size();
    if (len < 1 || len > 80) {
        return false;
    }
    const char16_t* const data = id.utf16();
    if (!isAsciiAlpha(data[0]) && !isAsciiDigit(data[0])) {
        return false;
    }
    for (qsizetype i = 1; i < len; ++i) {
        const char16_t c = data[i];
        if (!isAsciiAlpha(c) && !isAsciiDigit(c) && c != u'.' && c != u'_' && c != u'-') {
            return false;
        }
    }
    return true;
}

bool isValidTrayPreferenceKey(QStringView key) noexcept
{
    const qsizetype len = key.size();
    if (len == 0 || len > 512) {
        return false;
    }
    const char16_t* const data = key.utf16();
    for (qsizetype i = 0; i < len; ++i) {
        const char16_t unit = data[i];
        char32_t cp = unit;
        if (QChar::isHighSurrogate(unit)) {
            if (i + 1 < len && QChar::isLowSurrogate(data[i + 1])) {
                cp = QChar::surrogateToUcs4(unit, data[i + 1]);
                ++i;
            } else {
                cp = QChar::ReplacementCharacter;
            }
        } else if (QChar::isLowSurrogate(unit)) {
            cp = QChar::ReplacementCharacter;
        }
        if (!QChar::isPrint(cp)) {
            return false;
        }
    }
    return true;
}

bool isPrintableLimited(QStringView text, qsizetype maxLen) noexcept
{
    if (text.size() > maxLen) {
        return false;
    }
    for (const QChar c : text) {
        if (!c.isPrint()) {
            return false;
        }
    }
    return true;
}

} // namespace PhosphorTheme::ThemeCore

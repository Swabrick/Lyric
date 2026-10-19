#pragma once

#include <QString>
#include <QStringList>

namespace lyric::ui {

/// What the window material options are for a given Windows build number.
/// A pure function (no Windows calls) so the rules can be unit tested anywhere.
///   * build >= 22621 (Windows 11 22H2): Mica and Acrylic, via the system-backdrop attribute;
///   * build >= 22000 (Windows 11 21H2): Mica only, via the older Mica attribute;
///   * older (Windows 10, or not Windows): solid only.
/// The dark title bar is available from build 17763 on.
struct GlassCapabilities {
    bool mica = false;
    bool acrylic = false;
    bool darkTitleBar = false;
    bool oldMicaAttribute = false;  ///< 21H2 only: DWMWA_MICA_EFFECT instead of the system-backdrop type

    bool any() const { return mica || acrylic; }
};

constexpr GlassCapabilities glassCapabilitiesForBuild(unsigned buildNumber) {
    GlassCapabilities c;
    c.darkTitleBar = buildNumber >= 17763;
    c.mica = buildNumber >= 22000;
    c.acrylic = buildNumber >= 22621;
    c.oldMicaAttribute = buildNumber >= 22000 && buildNumber < 22621;
    return c;
}

/// "solid" | "mica" | "acrylic": the requested mode, reduced to what is possible
/// (anything unknown or unsupported falls back to "solid").
inline QString effectiveGlassMode(const QString& requested, const GlassCapabilities& c) {
    if (requested == QLatin1String("mica") && c.mica) {
        return requested;
    }
    if (requested == QLatin1String("acrylic") && c.acrylic) {
        return requested;
    }
    return QStringLiteral("solid");
}

inline QStringList availableGlassModes(const GlassCapabilities& c) {
    QStringList modes{QStringLiteral("solid")};
    if (c.mica) {
        modes << QStringLiteral("mica");
    }
    if (c.acrylic) {
        modes << QStringLiteral("acrylic");
    }
    return modes;
}

} // namespace lyric::ui

#include "Drawing.h"

#include <array>
#include <cmath>

namespace yinyeng::ui {
// ---- Pre-rendered materials -------------------------------------------------
// Vector gradients cannot make metal, glaze or wood read as real, so the knob
// body and the staff are shaded per pixel from a height field with a fixed key
// light (top left), an environment reflection and ambient occlusion.

namespace {
float smoothStep(float edge0, float edge1, float x) noexcept {
    const auto t = juce::jlimit(0.0f, 1.0f, (x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

struct Material {
    juce::Colour base;
    float ambient, diffuse, reflection, specular, shininess;
    bool metal;
};

struct Rgb { float r = 0.0f, g = 0.0f, b = 0.0f; };

constexpr float lightX = -0.42f, lightY = -0.54f, lightZ = 0.73f;

Rgb shade(float nx, float ny, float nz, float lx, float ly, float lz, const Material& m, float occlusion) noexcept {
    const auto diffuse = juce::jmax(0.0f, nx * lx + ny * ly + nz * lz);
    auto hx = lx, hy = ly, hz = lz + 1.0f;
    const auto hl = std::sqrt(hx * hx + hy * hy + hz * hz);
    hx /= hl; hy /= hl; hz /= hl;
    const auto spec = std::pow(juce::jmax(0.0f, nx * hx + ny * hy + nz * hz), m.shininess) * m.specular;
    // Reflected view ray: a soft studio sky above-left, dark floor below.
    const auto rx = 2.0f * nz * nx, ry = 2.0f * nz * ny;
    const auto sky = juce::jlimit(0.0f, 1.0f, 0.5f - 0.55f * (ry + 0.45f * rx));
    const auto strip = std::exp(-(ry + 0.55f) * (ry + 0.55f) / 0.02f); // soft-box reflection
    const auto env = m.reflection * (0.05f + 0.6f * sky * sky * sky + 0.5f * strip);
    const auto br = m.base.getFloatRed(), bg = m.base.getFloatGreen(), bb = m.base.getFloatBlue();
    const auto tint = [&](float c) { return m.metal ? c : 0.85f + 0.15f * c; };
    const auto light = (m.ambient + m.diffuse * diffuse) * occlusion;
    return { br * light + tint(br) * env * occlusion + spec * tint(br),
             bg * light + tint(bg) * env * occlusion + spec * tint(bg),
             bb * light + tint(bb) * env * occlusion + spec * tint(bb) };
}

void writePixel(juce::Image::BitmapData& data, int x, int y, Rgb c, float coverage, float shadow) {
    // Premultiplied "over" of the lit surface onto its own drop shadow.
    const auto a = coverage + shadow * (1.0f - coverage);
    const auto clamp = [](float v) { return juce::jlimit(0.0f, 1.0f, v); };
    data.setPixelColour(x, y, juce::Colour::fromFloatRGBA(a > 0.0f ? clamp(c.r) * coverage / a : 0.0f,
                                                          a > 0.0f ? clamp(c.g) * coverage / a : 0.0f,
                                                          a > 0.0f ? clamp(c.b) * coverage / a : 0.0f, a));
}
} // namespace

KnobRadii knobRadii(float radius, bool macro) noexcept {
    const auto skirt = radius * (macro ? 0.83f : 0.845f);
    const auto recess = skirt * (macro ? 0.80f : 0.80f);
    return { skirt, recess, recess * (macro ? 0.93f : 0.90f) };
}

juce::Image renderKnobBody(int pixels, int role, const YinYengPalette& palette) {
    juce::Image image(juce::Image::ARGB, pixels, pixels, true);
    juce::Image::BitmapData data(image, juce::Image::BitmapData::writeOnly);
    const auto macro = role != YinYengLookAndFeel::macroNone;
    const auto glaze = role == YinYengLookAndFeel::macroYang;
    const auto half = static_cast<float>(pixels) * 0.5f;
    const auto radii = knobRadii(half, macro);
    const auto skirtR = radii.skirt, recessR = radii.recess, capR = radii.cap;
    const auto outerBevel = skirtR * 0.07f, wallWidth = skirtR * 0.03f, capBevel = capR * 0.08f;
    const auto skirtH = skirtR * 0.10f, floorH = skirtR * 0.02f, capH = skirtR * 0.13f, dome = capR * (glaze ? 0.12f : 0.04f);
    const auto ridges = macro ? 60.0f : 30.0f;
    const auto ridgeAmp = skirtR * 0.006f;
    // Turned rings on metal caps; their sum is what draws the conical highlight.
    const auto ringK = glaze ? 0.0f : juce::MathConstants<float>::twoPi / juce::jmax(2.2f, capR * 0.035f);
    const auto ringAmp = 0.07f;

    // Neutral nickel and gunmetal so the metal reads as metal on every skin;
    // only the Yang cap takes the skin's paper colour, as a porcelain glaze.
    const Material skirt { glaze ? juce::Colour(0xffd6d3cc).interpolatedWith(palette.yangPaper, 0.25f)
                                 : juce::Colour(0xff8a8e94).interpolatedWith(palette.slate, 0.15f),
                           0.08f, 0.25f, 0.95f, 1.0f, 60.0f, true };
    const Material cap = glaze
        ? Material { palette.yangPaper.brighter(0.05f), 0.30f, 0.72f, 0.18f, 0.65f, 160.0f, false }
        : Material { juce::Colour(0xff34373c).interpolatedWith(palette.ink, 0.25f), 0.10f, 0.30f, 0.90f, 0.85f, 40.0f, true };
    const Material floor { palette.ink.darker(0.3f), 0.25f, 0.30f, 0.10f, 0.05f, 10.0f, false };

    const auto sx = skirtR * 0.03f, sy = skirtR * 0.07f;
    for (int y = 0; y < pixels; ++y) {
        for (int x = 0; x < pixels; ++x) {
            const auto px = static_cast<float>(x) + 0.5f - half;
            const auto py = static_cast<float>(y) + 0.5f - half;
            const auto r = std::sqrt(px * px + py * py);
            const auto rs = std::sqrt((px - sx) * (px - sx) + (py - sy) * (py - sy));
            const auto shadow = juce::jmax((1.0f - smoothStep(skirtR * 0.90f, skirtR * 1.16f, rs)) * (glaze ? 0.42f : 0.62f),
                                           (1.0f - smoothStep(skirtR * 0.98f, skirtR * 1.04f, r)) * 0.55f);
            const auto coverage = juce::jlimit(0.0f, 1.0f, skirtR - r + 0.5f);
            if (coverage <= 0.0f) {
                writePixel(data, x, y, {}, 0.0f, shadow);
                continue;
            }

            float dhdr = 0.0f, dhdt = 0.0f, occlusion = 1.0f;
            const Material* m = &skirt;
            if (r >= skirtR - outerBevel) {
                const auto t = (skirtR - r) / outerBevel;
                const auto f = std::sqrt(juce::jmax(0.0025f, 1.0f - (1.0f - t) * (1.0f - t)));
                dhdr = -skirtH * (1.0f - t) / f / outerBevel;
            } else if (r >= recessR + wallWidth) {
                const auto theta = std::atan2(py, px);
                dhdt = -ridgeAmp * ridges * std::sin(ridges * theta);
            } else if (r >= recessR) {
                const auto t = (r - recessR) / wallWidth;
                const auto f = std::sqrt(juce::jmax(0.0025f, 1.0f - (1.0f - t) * (1.0f - t)));
                dhdr = (skirtH - floorH) * (1.0f - t) / f / wallWidth;
                occlusion = 0.55f + 0.45f * t;
            } else if (r >= capR) {
                m = &floor;
                occlusion = 0.45f;
            } else if (r >= capR - capBevel) {
                const auto t = (capR - r) / capBevel;
                const auto f = std::sqrt(juce::jmax(0.0025f, 1.0f - (1.0f - t) * (1.0f - t)));
                dhdr = -(capH - floorH) * (1.0f - t) / f / capBevel;
                m = &cap;
                occlusion = 0.75f + 0.25f * t;
            } else {
                dhdr = -2.0f * dome * r / (capR * capR) + ringAmp * ringK * std::cos(ringK * r);
                m = &cap;
            }

            const auto c = r > 0.0f ? px / r : 1.0f, s = r > 0.0f ? py / r : 0.0f;
            const auto gx = dhdr * c - (r > 0.0f ? dhdt / r : 0.0f) * s;
            const auto gy = dhdr * s + (r > 0.0f ? dhdt / r : 0.0f) * c;
            const auto nl = std::sqrt(gx * gx + gy * gy + 1.0f);
            writePixel(data, x, y, shade(-gx / nl, -gy / nl, 1.0f / nl, lightX, lightY, lightZ, *m, occlusion),
                       coverage, shadow);
        }
    }
    return image;
}

juce::Image renderIronRod(float rodLen, float rRoot, float rTip, float rivetR,
                          float angle, bool onDarkCap, const YinYengPalette& palette) {
    const int pad = 2;
    const int halfW = juce::jmax(2, static_cast<int>(std::ceil(rivetR)) + pad);
    const int pivotY = juce::jmax(2, static_cast<int>(std::ceil(rodLen)) + pad);
    const int width = halfW * 2;
    const int height = pivotY + halfW;

    juce::Image image(juce::Image::ARGB, width, height, true);
    juce::Image::BitmapData data(image, juce::Image::BitmapData::writeOnly);

    const auto cosA = std::cos(angle), sinA = std::sin(angle);
    const auto lx = lightX * cosA + lightY * sinA, ly = -lightX * sinA + lightY * cosA;
    // The dark iron disappears into a black cap, so that side forges a lighter scale.
    const auto darkScale = juce::Colour(onDarkCap ? 0xff6c7179u : 0xff34373cu).interpolatedWith(palette.slate, 0.10f);
    const auto wornEdge  = juce::Colour(onDarkCap ? 0xffb6bcc4u : 0xff7e848du).interpolatedWith(palette.porcelain, 0.12f);
    const auto detailFade = smoothStep(2.2f, 4.5f, rRoot);
    const auto collarFade = smoothStep(4.5f, 8.5f, rivetR);
    const auto invScale = 1.0f / juce::jmax(1.5f, rRoot);

    const auto hammer = [](float tx, float ty) noexcept {
        const auto w1 = std::sin(tx * 2.6f + ty * 1.9f + 0.4f) * std::cos(ty * 1.5f - tx * 1.2f);
        const auto w2 = std::sin(ty * 3.3f - tx * 2.1f + 1.7f) * std::cos(tx * 2.9f + ty * 0.8f);
        const auto w3 = std::sin((tx + ty) * 4.5f + 2.3f);
        const auto raw = 0.50f * w1 + 0.35f * w2 + 0.15f * w3;
        return raw - 0.22f * raw * raw;
    };
    const auto hammerWithSlope = [&hammer](float tx, float ty) noexcept {
        constexpr auto eps = 0.08f;
        return std::array<float, 3> { hammer(tx, ty),
                                      (hammer(tx + eps, ty) - hammer(tx - eps, ty)) * (0.5f / eps),
                                      (hammer(tx, ty + eps) - hammer(tx, ty - eps)) * (0.5f / eps) };
    };

    const auto ironMaterial = [&](float wear) noexcept {
        const auto w = juce::jlimit(0.0f, 1.0f, wear);
        return Material { darkScale.interpolatedWith(wornEdge, w * 0.62f),
                          0.16f, 0.50f, 0.38f + 0.22f * w, 0.46f + 0.28f * w,
                          14.0f + 8.0f * w, true };
    };

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto ux = static_cast<float>(x) + 0.5f - static_cast<float>(halfW);
            const auto uy = static_cast<float>(y) + 0.5f - static_cast<float>(pivotY);
            const auto pr = std::sqrt(ux * ux + uy * uy);

            const auto along = juce::jlimit(0.0f, 1.0f, -uy / juce::jmax(1.0f, rodLen));
            const auto halfHere = rRoot + (rTip - rRoot) * along;
            const auto tipCentreY = -rodLen + rTip;
            const auto qy = juce::jmin(0.0f, juce::jmax(tipCentreY, uy));
            const auto dx = ux / halfHere;
            const auto dy = (uy - qy) / juce::jmax(1.0f, rTip);
            const auto d = std::sqrt(dx * dx + dy * dy);
            const auto rodCov = uy <= 0.0f
                ? juce::jlimit(0.0f, 1.0f, (1.0f - d) * halfHere + 0.5f)
                : 0.0f;
            const auto rivetCov = juce::jlimit(0.0f, 1.0f, rivetR - pr + 0.5f);
            if (rodCov <= 0.0f && rivetCov <= 0.0f)
                continue;

            Rgb rodRgb, rivetRgb;
            if (rodCov > 0.0f && rivetCov < 1.0f) {
                const auto dc = juce::jmin(1.0f, d);
                const auto bevel = smoothStep(0.56f, 0.95f, dc);
                const auto radialSlope = dc * (0.38f + 0.54f * bevel);
                auto nx = d > 1.0e-4f ? (dx / d) * radialSlope : 0.0f;
                auto ny = d > 1.0e-4f ? (dy / d) * radialSlope : 0.0f;

                const auto [hVal, dhdx, dhdy] = hammerWithSlope(ux * invScale, uy * invScale);
                const auto hammerAmp = 0.075f * detailFade * (1.0f - 0.55f * bevel);
                nx -= hammerAmp * dhdx;
                ny -= hammerAmp * dhdy;
                const auto nz = std::sqrt(juce::jmax(0.08f, 1.0f - nx * nx - ny * ny));
                const auto nl = std::sqrt(nx * nx + ny * ny + nz * nz);

                const auto shoulder = smoothStep(0.52f, 0.78f, dc) * (1.0f - smoothStep(0.90f, 1.0f, dc));
                const auto tipWear = smoothStep(0.72f, 0.98f, along) * 0.35f;
                const auto wear = shoulder * (0.65f + 0.35f * (0.5f + 0.5f * hVal))
                                + tipWear + juce::jmax(0.0f, hVal) * 0.22f * detailFade;
                const auto rivetAO = 0.45f + 0.55f * smoothStep(rivetR, rivetR * 1.38f, pr);
                const auto scaleAO = 1.0f + 0.08f * juce::jmin(0.0f, hVal) * detailFade;
                rodRgb = shade(nx / nl, ny / nl, nz / nl, lx, ly, lightZ,
                               ironMaterial(wear), rivetAO * scaleAO);
            }

            if (rivetCov > 0.0f) {
                const auto rn = juce::jmin(1.0f, pr / juce::jmax(1.0f, rivetR));
                const auto outerBevel = smoothStep(0.74f, 0.98f, rn);
                const auto groove = std::exp(-((rn - 0.48f) * (rn - 0.48f)) / 0.0035f) * collarFade;
                const auto baseSlope = rn < 0.48f ? (rn / 0.48f) * 0.40f
                                                  : 0.22f * rn + 0.68f * outerBevel;
                const auto rSlope = juce::jlimit(-0.85f, 0.92f,
                                                 baseSlope - 0.22f * ((rn - 0.48f) / 0.06f) * groove);
                auto nx = pr > 1.0e-4f ? (ux / pr) * rSlope : 0.0f;
                auto ny = pr > 1.0e-4f ? (uy / pr) * rSlope : 0.0f;

                const auto [hVal, dhdx, dhdy] = hammerWithSlope(ux * invScale * 0.9f + 3.7f,
                                                                uy * invScale * 0.9f - 2.1f);
                const auto hammerAmp = 0.065f * detailFade * (1.0f - 0.6f * outerBevel);
                nx -= hammerAmp * dhdx;
                ny -= hammerAmp * dhdy;
                const auto nz = std::sqrt(juce::jmax(0.08f, 1.0f - nx * nx - ny * ny));
                const auto nl = std::sqrt(nx * nx + ny * ny + nz * nz);

                const auto rimWear = smoothStep(0.66f, 0.84f, rn) * (1.0f - smoothStep(0.92f, 1.0f, rn));
                const auto pinWear = (1.0f - smoothStep(0.12f, 0.44f, rn)) * 0.30f * collarFade;
                const auto wear = rimWear * (0.70f + 0.30f * (0.5f + 0.5f * hVal))
                                + pinWear + juce::jmax(0.0f, hVal) * 0.18f * detailFade;
                rivetRgb = shade(nx / nl, ny / nl, nz / nl, lx, ly, lightZ,
                                 ironMaterial(wear), 1.0f - 0.36f * groove);
            }

            const auto outCov = rivetCov + rodCov * (1.0f - rivetCov);
            const auto wRivet = outCov > 0.0f ? rivetCov / outCov : 0.0f;
            const auto wRod = 1.0f - wRivet;
            writePixel(data, x, y,
                       { rivetRgb.r * wRivet + rodRgb.r * wRod,
                         rivetRgb.g * wRivet + rodRgb.g * wRod,
                         rivetRgb.b * wRivet + rodRgb.b * wRod },
                       outCov, 0.0f);
        }
    }
    return image;
}
} // namespace yinyeng::ui

#include "PluginEditor.h"

namespace
{
const juce::Colour kGold (0xffe6d3a3);
const juce::Colour kBg (0xff07060f);

struct LayoutPreset
{
    const char* name;
    float x[4], y[4]; // порядок: Sopranos, Altos, Tenors, Basses
};

const LayoutPreset kLayouts[] = {
    { "Concert",          { -0.74f, -0.25f, 0.25f, 0.74f }, { 0.20f, 0.28f, 0.28f, 0.20f } },
    { "Wide",             { -0.90f, -0.30f, 0.30f, 0.90f }, { 0.35f, 0.35f, 0.35f, 0.35f } },
    { "Antiphonal",       { -0.85f,  0.85f, -0.45f, 0.45f }, { 0.35f, 0.35f, 0.75f, 0.75f } },
    { "Cathedral (far)",  { -0.60f, -0.20f, 0.20f, 0.60f }, { 0.90f, 0.92f, 0.92f, 0.90f } },
    { "Close (intimate)", { -0.40f, -0.13f, 0.13f, 0.40f }, { 0.08f, 0.10f, 0.10f, 0.08f } },
    { "Tight block",      { -0.15f, -0.05f, 0.05f, 0.15f }, { 0.50f, 0.50f, 0.50f, 0.50f } },
    { "Tiered",           { -0.35f,  0.35f, -0.35f, 0.35f }, { 0.15f, 0.15f, 0.55f, 0.55f } },
};
constexpr int kNumLayouts = (int) (sizeof (kLayouts) / sizeof (kLayouts[0]));
} // namespace

// ============================================================================ Logo
namespace
{
constexpr float kW = 1880.0f, kH = 800.0f, kS = 2.0f;
const juce::Rectangle<float> kFL { 60.0f, 300.0f, kW - 120.0f, kH - 360.0f };

juce::Colour lighten (juce::Colour c, float f)
{
    return f > 0 ? c.interpolatedWith (juce::Colours::white, f) : c.interpolatedWith (juce::Colours::black, -f);
}
juce::Colour rgba (int r, int g, int b, float a) { return juce::Colour ((juce::uint8) r, (juce::uint8) g, (juce::uint8) b, a); }

void drawSpaced (juce::Graphics& g, const juce::String& text, float size, float spacing, float cx, float cy)
{
    const juce::Font font (juce::FontOptions (size, juce::Font::bold));
    g.setFont (font);
    float total = 0.0f;
    juce::Array<float> adv;
    for (auto c : text)
    {
        const float w = juce::GlyphArrangement::getStringWidth (font, juce::String::charToString (c));
        adv.add (w);
        total += w + spacing;
    }
    total -= spacing;
    float x = cx - total * 0.5f;
    int i = 0;
    for (auto c : text)
    {
        g.drawText (juce::String::charToString (c), juce::Rectangle<float> (x - 4.0f, cy - size * 0.6f, adv[i] + 8.0f, size * 1.2f), juce::Justification::centred);
        x += adv[i++] + spacing;
    }
}
} // namespace

void LogoComponent::resized()
{
    const int W = getWidth(), H = getHeight();
    if (W < 10 || H < 10) return;
    const float sc = (float) W / 940.0f;
    auto drawText = [&] (juce::Graphics& g) {
        drawSpaced (g, "CHOIR STAGE", 64.0f * sc, 13.0f * sc, (float) W * 0.5f, 59.0f * sc);
        drawSpaced (g, "VOCAL ENSEMBLE ENGINE", 17.0f * sc, 11.0f * sc, (float) W * 0.5f, 118.0f * sc);
    };
    // маска для вылета частиц
    juce::Image mask (juce::Image::ARGB, W, H, true);
    {
        juce::Graphics g (mask);
        g.setColour (juce::Colours::white);
        drawText (g);
    }
    pts.clear();
    for (int y = 0; y < H; y += 2)
        for (int x = 0; x < W; x += 2)
            if (mask.getPixelAt (x, y).getAlpha() > 128) pts.push_back ({ (float) x, (float) y });

    // свечение: размытая копия надписи (два слоя), потом сама надпись с градиентом
    auto glowLayer = [&] (juce::Colour col, float radius) {
        juce::Image src (juce::Image::ARGB, W, H, true), dst (juce::Image::ARGB, W, H, true);
        {
            juce::Graphics g (src);
            g.setColour (col);
            drawText (g);
        }
        juce::ImageConvolutionKernel k (1 + 2 * (int) radius);
        k.createGaussianBlur (radius);
        k.applyToImage (dst, src, dst.getBounds());
        return dst;
    };
    const auto big = glowLayer (rgba (230, 169, 60, 1.0f), 14.0f * sc), mid = glowLayer (rgba (255, 217, 138, 1.0f), 6.0f * sc);
    base = juce::Image (juce::Image::ARGB, W, H, true);
    {
        juce::Graphics g (base);
        g.setOpacity (0.9f);
        g.drawImageAt (big, 0, 0);
        g.drawImageAt (big, 0, 0);
        g.setOpacity (0.9f);
        g.drawImageAt (mid, 0, 0);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffff6dc), 0.0f, 22.0f * sc, juce::Colour (0xffd9a441), 0.0f, 95.0f * sc, false));
        drawSpaced (g, "CHOIR STAGE", 64.0f * sc, 13.0f * sc, (float) W * 0.5f, 59.0f * sc);
        g.setColour (juce::Colour (0xffe6d3a3));
        drawSpaced (g, "VOCAL ENSEMBLE ENGINE", 17.0f * sc, 11.0f * sc, (float) W * 0.5f, 118.0f * sc);
    }
    // спрайт частицы
    sprite = juce::Image (juce::Image::ARGB, 24, 24, true);
    {
        juce::Graphics g (sprite);
        g.setGradientFill (juce::ColourGradient (rgba (255, 244, 214, 1.0f), 12.0f, 12.0f, rgba (255, 180, 60, 0.0f), 0.0f, 12.0f, true));
        g.fillEllipse (0.0f, 0.0f, 24.0f, 24.0f);
    }
}

void LogoComponent::timerCallback()
{
    const double t = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    flicker = (std::sin (t * 23.0) > 0.985 ? 0.6f : 1.0f) * (0.94f + 0.06f * (float) std::sin (t * 2.1));
    if (! pts.empty() && parts.size() < 110)
    {
        const auto& p = pts[(size_t) rnd.nextInt ((int) pts.size())];
        const float sc = (float) getWidth() / 940.0f;
        parts.push_back ({ p.x, p.y, (rnd.nextFloat() - 0.5f) * 0.3f * sc, (-0.2f - rnd.nextFloat() * 0.55f) * sc, 0, 80 + rnd.nextInt (100), (3.0f + rnd.nextFloat() * 7.0f) * sc });
    }
    for (size_t i = parts.size(); i-- > 0;)
    {
        auto& q = parts[i];
        if (++q.life > q.max) { parts.erase (parts.begin() + (long) i); continue; }
        q.x += q.vx + std::sin ((float) q.life * 0.04f + q.x * 0.04f) * 0.18f;
        q.y += q.vy;
    }
    repaint();
}

void LogoComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff07060f));
    g.setOpacity (flicker);
    g.drawImageAt (base, 0, 0);
    for (auto& q : parts)
    {
        const float a = std::sin (juce::MathConstants<float>::pi * (float) q.life / (float) q.max);
        const float r = q.r * (1.0f - 0.4f * (float) q.life / (float) q.max);
        g.setOpacity (a * 0.9f);
        g.drawImage (sprite, juce::Rectangle<float> (q.x - r, q.y - r, r * 2.0f, r * 2.0f));
    }
}

// ============================================================================ Stage
juce::Colour StageComponent::groupColour (int g)
{
    static const juce::Colour c[4] = { juce::Colour (0xffc43d63), juce::Colour (0xffd99a2b), juce::Colour (0xff2f9a6b), juce::Colour (0xff3f6fc8) };
    return c[g];
}

StageComponent::StageComponent (ChoirStageProcessor& p) : proc (p)
{
    startTimerHz (30);
}

void StageComponent::timerCallback()
{
    for (int g = 0; g < 4; ++g)
        lev[g] += (std::min (1.0f, proc.getGroupLevel (g) * 5.0f) - lev[g]) * 0.3f;
    met[0] += (std::min (1.0f, proc.meterL.load() * 3.5f) - met[0]) * 0.35f;
    met[1] += (std::min (1.0f, proc.meterR.load() * 3.5f) - met[1]) * 0.35f;
    repaint();
}

void StageComponent::setParam (const juce::String& id, float v)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (v));
}

juce::Point<float> StageComponent::toLogical (juce::Point<float> p) const
{
    const float s = kW / (float) getWidth();
    return { p.x * s, p.y * s };
}

StageComponent::Geo StageComponent::geo (int g) const
{
    const float x = param (ids::gx (g)), y = param (ids::gy (g)), sc = 1.0f - 0.5f * y;
    return { kFL.getX() + (x * 0.5f + 0.5f) * kFL.getWidth(), kFL.getBottom() - y * kFL.getHeight(), sc, 30.0f * kS * sc, 80.0f * kS * sc };
}

StageComponent::Geo StageComponent::leadGeo() const
{
    const float sc = 1.0f - 0.5f * param ("leady");
    return { kFL.getX() + (param ("leadx") * 0.5f + 0.5f) * kFL.getWidth(), kFL.getBottom() - 6.0f - param ("leady") * kFL.getHeight() * 0.9f, sc, 38.0f * kS * sc, 112.0f * kS * sc };
}

StageComponent::Geo StageComponent::micGeo() const
{
    const float sc = 1.0f - 0.5f * param ("micy");
    return { kFL.getX() + (param ("micx") * 0.5f + 0.5f) * kFL.getWidth(), kFL.getBottom() + 34.0f - param ("micy") * kFL.getHeight() * 0.9f, sc, 0.0f, 0.0f };
}

StageComponent::FigBase StageComponent::figBase (int idx, const Geo& G) const
{
    const int n = (int) std::lround (param ("voices")), R = rowsOf (n), cols = (n + R - 1) / R, row = idx / cols, k = idx % cols;
    return { G.px + ((float) k - (float) (cols - 1) / 2.0f) * G.w * 0.82f + ((row % 2) ? G.w * 0.41f : 0.0f), G.py - (float) row * 9.0f * kS * G.sc, row, k };
}

float StageComponent::groupDist (int g) const
{
    const float ym = 0.9f * param ("micy") - 0.077f;
    return std::min (1.0f, std::hypot ((param (ids::gx (g)) - param ("micx")) * 0.7f, param (ids::gy (g)) - ym));
}

float StageComponent::leadDist() const
{
    return std::min (1.0f, std::hypot ((param ("leadx") - param ("micx")) * 0.7f, param ("leady") - param ("micy")));
}

int StageComponent::hit (juce::Point<float> p) const
{
    int best = -1;
    float by = -1.0f;
    const int n = (int) std::lround (param ("voices"));
    for (int g = 0; g < 4; ++g)
    {
        const auto q = geo (g);
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (int i = 0; i < n; ++i)
        {
            const auto f = figBase (i, q);
            x0 = std::min (x0, f.cx - q.w * 0.5f);
            x1 = std::max (x1, f.cx + q.w * 0.5f);
            y0 = std::min (y0, f.by - q.h * 1.05f);
            y1 = std::max (y1, f.by + 10.0f);
        }
        const float pad = 18.0f;
        if (p.x > x0 - pad && p.x < x1 + pad && p.y > y0 - pad && p.y < y1 + pad && q.py > by) { best = g; by = q.py; }
    }
    return best;
}

void StageComponent::toggleLead()
{
    if (auto* p = proc.apvts.getParameter ("lead"))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f);
        p->endChangeGesture();
    }
}

void StageComponent::mouseDown (const juce::MouseEvent& e)
{
    const auto p = toLogical (e.position);
    dragMode = Drag::none;
    leadMoved = false;
    const auto m = micGeo();
    if (std::abs (p.x - m.px) < 42.0f * m.sc && p.y < m.py + 14.0f * m.sc && p.y > m.py - 190.0f * m.sc)
    {
        dragMode = Drag::mic;
        for (auto* id : { "micx", "micy" }) proc.apvts.getParameter (id)->beginChangeGesture();
        mouseDrag (e);
        return;
    }
    const auto q = leadGeo();
    if (std::abs (p.x - q.px) < q.w * 0.8f && p.y < q.py + 24.0f && p.y > q.py - q.h * 1.15f)
    {
        dragMode = Drag::lead;
        leadStart = p;
        for (auto* id : { "leadx", "leady" }) proc.apvts.getParameter (id)->beginChangeGesture();
        return;
    }
    dragging = hit (p);
    if (dragging >= 0)
    {
        dragMode = Drag::group;
        proc.apvts.getParameter (ids::gx (dragging))->beginChangeGesture();
        proc.apvts.getParameter (ids::gy (dragging))->beginChangeGesture();
        mouseDrag (e);
    }
}

void StageComponent::mouseDrag (const juce::MouseEvent& e)
{
    const auto p = toLogical (e.position);
    const float x = juce::jlimit (-1.0f, 1.0f, (p.x - kFL.getX()) / kFL.getWidth() * 2.0f - 1.0f);
    if (dragMode == Drag::mic)
    {
        const auto m = micGeo();
        setParam ("micx", x);
        setParam ("micy", juce::jlimit (0.0f, 1.0f, (kFL.getBottom() + 34.0f - (p.y + 90.0f * m.sc)) / (kFL.getHeight() * 0.9f)));
    }
    else if (dragMode == Drag::lead)
    {
        if (std::hypot (p.x - leadStart.x, p.y - leadStart.y) > 8.0f) leadMoved = true;
        if (leadMoved)
        {
            const auto q = leadGeo();
            setParam ("leadx", x);
            setParam ("leady", juce::jlimit (0.0f, 1.0f, (kFL.getBottom() - 6.0f - (p.y + q.h * 0.35f)) / (kFL.getHeight() * 0.9f)));
        }
    }
    else if (dragMode == Drag::group && dragging >= 0)
    {
        const auto q = geo (dragging);
        setParam (ids::gx (dragging), x);
        setParam (ids::gy (dragging), juce::jlimit (0.0f, 1.0f, (kFL.getBottom() - (p.y + q.h * 0.4f)) / kFL.getHeight()));
    }
}

void StageComponent::mouseUp (const juce::MouseEvent&)
{
    if (dragMode == Drag::mic)
        for (auto* id : { "micx", "micy" }) proc.apvts.getParameter (id)->endChangeGesture();
    else if (dragMode == Drag::lead)
    {
        for (auto* id : { "leadx", "leady" }) proc.apvts.getParameter (id)->endChangeGesture();
        if (! leadMoved) toggleLead();
    }
    else if (dragMode == Drag::group && dragging >= 0)
    {
        proc.apvts.getParameter (ids::gx (dragging))->endChangeGesture();
        proc.apvts.getParameter (ids::gy (dragging))->endChangeGesture();
    }
    dragging = -1;
    dragMode = Drag::none;
}

void StageComponent::mouseMove (const juce::MouseEvent& e)
{
    hover = hit (toLogical (e.position));
}

void StageComponent::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int g = hit (toLogical (e.position));
    if (g < 0) return;
    static const float dx[4] = { -0.74f, -0.25f, 0.25f, 0.74f }, dy[4] = { 0.2f, 0.28f, 0.28f, 0.2f };
    setParam (ids::gx (g), dx[g]);
    setParam (ids::gy (g), dy[g]);
}

void StageComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int g = hit (toLogical (e.position));
    if (g < 0) return;
    if (auto* p = proc.apvts.getParameter (ids::gl (g)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->getValue() + w.deltaY * 0.2f));
        p->endChangeGesture();
    }
}

// фигура хориста в мантии (рисунок из макета)
void StageComponent::figure (juce::Graphics& g, float cx, float by, float w, float h, juce::Colour col, float a, int seed) const
{
    const float top = by - h * 0.66f, sh = w * 0.34f;
    juce::Path robe;
    robe.startNewSubPath (cx - w * 0.56f, by);
    robe.quadraticTo (cx - w * 0.46f, by - h * 0.3f, cx - sh, top + h * 0.04f);
    robe.quadraticTo (cx, top - h * 0.06f, cx + sh, top + h * 0.04f);
    robe.quadraticTo (cx + w * 0.46f, by - h * 0.3f, cx + w * 0.56f, by);
    robe.closeSubPath();
    juce::ColourGradient gr (lighten (col, 0.3f).withMultipliedAlpha (a), cx - w * 0.5f, 0.0f, lighten (col, -0.55f).withMultipliedAlpha (a), cx + w * 0.5f, 0.0f, false);
    gr.addColour (0.55, col.withMultipliedAlpha (a));
    g.setGradientFill (gr);
    g.fillPath (robe);
    // складки
    g.setColour (lighten (col, -0.6f).withMultipliedAlpha (a * 0.55f));
    for (int i = -1; i <= 1; ++i)
    {
        juce::Path f;
        f.startNewSubPath (cx + (float) i * w * 0.12f, top + h * 0.18f);
        f.quadraticTo (cx + (float) i * w * 0.2f, by - h * 0.3f, cx + (float) i * w * 0.3f, by - 1.0f);
        g.strokePath (f, juce::PathStrokeType (std::max (1.0f, w * 0.045f)));
    }
    // нотная папка
    {
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::rotation (((float) (seed % 3) - 1.0f) * 0.05f).translated (cx + ((seed % 2) ? -1.0f : 1.0f) * w * 0.02f, top + h * 0.26f));
        g.setColour (juce::Colour (0xffefe6d2).withMultipliedAlpha (a));
        g.fillRect (-w * 0.2f, 0.0f, w * 0.4f, h * 0.17f);
        g.setColour (rgba (60, 40, 20, 0.35f * a));
        g.fillRect (-w * 0.01f, 0.0f, w * 0.02f, h * 0.17f);
    }
    // руки, воротник, голова, волосы
    const auto skin = juce::Colour (0xffe9cfae).withMultipliedAlpha (a);
    g.setColour (skin);
    g.fillEllipse (cx - w * 0.19f - w * 0.05f, top + h * 0.37f - w * 0.05f, w * 0.1f, w * 0.1f);
    g.fillEllipse (cx + w * 0.19f - w * 0.05f, top + h * 0.37f - w * 0.05f, w * 0.1f, w * 0.1f);
    g.setColour (juce::Colour (0xfff4eee0).withMultipliedAlpha (a));
    g.fillEllipse (cx - w * 0.27f, top + h * 0.02f - h * 0.045f, w * 0.54f, h * 0.09f);
    const float hr = w * 0.21f, hy = top - hr * 0.85f;
    g.setColour (skin);
    g.fillEllipse (cx - hr, hy - hr, hr * 2.0f, hr * 2.0f);
    static const juce::uint32 hairCols[5] = { 0xff2a1d16, 0xff6b4527, 0xff1d1a1a, 0xffa8814f, 0xff3a2a22 };
    g.setColour (juce::Colour (hairCols[seed % 5]).withMultipliedAlpha (a));
    juce::Path hair;
    const float pi = juce::MathConstants<float>::pi, rr = hr * 1.02f;
    hair.addCentredArc (cx, hy - hr * 0.12f, rr, rr, 0.0f, pi * 1.02f + pi * 0.5f, pi * 1.98f + pi * 0.5f, true);
    hair.closeSubPath();
    g.fillPath (hair);
}

void StageComponent::paint (juce::Graphics& g)
{
    g.addTransform (juce::AffineTransform::scale ((float) getWidth() / kW));
    const double T = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    const auto& FL = kFL;
    const bool choirOn = param ("choir") > 0.5f, leadOn = param ("lead") > 0.5f;
    const int n = (int) std::lround (param ("voices"));
    const float pi = juce::MathConstants<float>::pi;

    // ночной собор
    {
        juce::ColourGradient gr (juce::Colour (0xff0c0a1e), 0.0f, 0.0f, juce::Colour (0xff07060f), 0.0f, kH, false);
        gr.addColour (0.6, juce::Colour (0xff120f26));
        g.setGradientFill (gr);
        g.fillRect (0.0f, 0.0f, kW, kH);
    }
    // лучи света из витража
    for (int i = -2; i <= 2; ++i)
    {
        const float x0 = kW / 2 + (float) i * 70.0f, x1 = kW / 2 + (float) i * FL.getWidth() * 0.28f;
        g.setGradientFill (juce::ColourGradient (rgba (190, 170, 255, 0.16f), 0.0f, 190.0f, rgba (190, 170, 255, 0.0f), 0.0f, FL.getBottom(), false));
        juce::Path b;
        b.startNewSubPath (x0 - 18, 190);
        b.lineTo (x0 + 18, 190);
        b.lineTo (x1 + 90, FL.getBottom());
        b.lineTo (x1 - 90, FL.getBottom());
        b.closeSubPath();
        g.fillPath (b);
    }
    // роза-витраж
    {
        const float rcx = kW / 2, rcy = 150, rr = 84;
        static const juce::uint32 cols[6] = { 0xff7a5cff, 0xffe0607f, 0xfff0b34a, 0xff46c3a0, 0xff5aa0ff, 0xffc45cff };
        {
            juce::Graphics::ScopedSaveState s (g);
            juce::Path clip;
            clip.addEllipse (rcx - rr, rcy - rr, rr * 2, rr * 2);
            g.reduceClipRegion (clip);
            for (int i = 0; i < 12; ++i)
            {
                juce::Path seg;
                seg.addPieSegment (rcx - rr, rcy - rr, rr * 2, rr * 2, (float) i * pi * 2 / 12 + pi * 0.5f, (float) (i + 1) * pi * 2 / 12 + pi * 0.5f, 0.0f);
                g.setColour (juce::Colour (cols[i % 6]).withAlpha (0.55f));
                g.fillPath (seg);
            }
            g.setGradientFill (juce::ColourGradient (rgba (255, 248, 220, 0.75f), rcx, rcy, rgba (255, 248, 220, 0.0f), rcx + rr, rcy, true));
            g.fillRect (rcx - rr, rcy - rr, rr * 2, rr * 2);
        }
        g.setColour (rgba (210, 200, 240, 0.55f));
        g.drawEllipse (rcx - rr, rcy - rr, rr * 2, rr * 2, 4.0f);
        g.drawEllipse (rcx - rr * 0.45f, rcy - rr * 0.45f, rr * 0.9f, rr * 0.9f, 2.0f);
        for (int i = 0; i < 12; ++i)
        {
            const float a = (float) i * pi * 2 / 12;
            g.drawLine (rcx + std::cos (a) * rr * 0.45f, rcy + std::sin (a) * rr * 0.45f, rcx + std::cos (a) * rr, rcy + std::sin (a) * rr, 2.0f);
        }
    }
    // колонны и стрельчатые окна нефа
    g.setColour (rgba (150, 140, 200, 0.28f));
    for (int side = -1; side <= 1; side += 2)
        for (int i = 1; i <= 3; ++i)
        {
            const float cx = kW / 2 + (float) side * ((float) i * kW * 0.15f + 90.0f), hw = 34.0f;
            juce::Path a;
            a.startNewSubPath (cx - hw, FL.getY() + 70);
            a.lineTo (cx - hw, FL.getY() - 60);
            a.quadraticTo (cx - hw, FL.getY() - 150, cx, FL.getY() - 210);
            a.quadraticTo (cx + hw, FL.getY() - 150, cx + hw, FL.getY() - 60);
            a.lineTo (cx + hw, FL.getY() + 70);
            g.strokePath (a, juce::PathStrokeType (2.5f));
            g.drawLine (cx, FL.getY() - 190, cx, FL.getY() + 70, 2.5f);
        }
    // пол: плитка в перспективе
    g.setColour (rgba (170, 160, 230, 0.16f));
    for (int i = -8; i <= 8; ++i)
        g.drawLine (kW / 2 + (float) i * FL.getWidth() / 30.0f, FL.getY(), kW / 2 + (float) i * FL.getWidth() / 9.0f, FL.getBottom() + 36.0f, 2.0f);
    for (int i = 0; i < 6; ++i)
    {
        const float t = (float) i / 5.0f, yy = FL.getY() + (1.0f - (1.0f - t) * (1.0f - t)) * FL.getHeight();
        g.drawLine (FL.getX(), yy, FL.getRight(), yy, 2.0f);
    }
    // свечи по бокам (мерцают)
    for (float sx : { 90.0f, kW - 90.0f })
        for (int i = 0; i < 3; ++i)
        {
            const float cx = sx + (float) (i - 1) * 34.0f, cy = FL.getY() + FL.getHeight() * 0.45f + (float) std::abs (i - 1) * 20.0f;
            const float fl = 0.75f + 0.25f * (float) std::sin (T * 7 + i * 2 + sx);
            g.setGradientFill (juce::ColourGradient (rgba (255, 200, 110, 0.55f), cx, cy - 26, rgba (255, 200, 110, 0.0f), cx + 70 * fl, cy - 26, true));
            g.fillRect (cx - 80, cy - 100, 160.0f, 160.0f);
            g.setColour (juce::Colour (0xffede2c6));
            g.fillRect (cx - 5, cy - 20, 10.0f, 36.0f);
            g.setColour (juce::Colour (0xffffd37a));
            g.fillEllipse (cx - 4 * fl, cy - 27 - 8 * fl, 8 * fl, 16 * fl);
        }

    // группы: дальние первыми
    {
        const float groupAlpha = choirOn ? 1.0f : 0.25f;
        int order[4] = { 0, 1, 2, 3 };
        std::sort (order, order + 4, [&] (int a, int b) { return geo (a).py < geo (b).py; });
        for (int g_ : order)
        {
            const auto G = geo (g_);
            const float lvl = param (ids::gl (g_));
            const bool active = (g_ == dragging || g_ == hover);
            const float a = std::max (0.3f, std::min (1.0f, 0.35f + 0.65f * std::min (1.0f, lvl))) * (1.0f - 0.5f * (1.0f - G.sc));
            const int R = rowsOf (n), cols = (n + R - 1) / R;
            g.setColour (groupColour (g_).withAlpha (std::min (0.8f, (active ? 0.3f : 0.13f) + lev[g_] * 0.55f) * groupAlpha));
            g.fillEllipse (G.px - (cols * G.w * 0.42f + G.w * 0.7f), G.py - 8 * kS * G.sc * (float) (R - 1) - 10 * kS * G.sc, 2 * (cols * G.w * 0.42f + G.w * 0.7f), 20 * kS * G.sc);

            std::vector<int> idxs ((size_t) n);
            for (int i = 0; i < n; ++i) idxs[(size_t) i] = i;
            std::sort (idxs.begin(), idxs.end(), [&] (int x, int y) { return figBase (x, G).by < figBase (y, G).by; });
            for (int idx : idxs)
            {
                const auto b = figBase (idx, G);
                const float bob = lev[g_] * 9 * kS * G.sc * std::abs ((float) std::sin (T * 1000.0 / 160.0 + b.k * 1.3 + b.row));
                figure (g, b.cx, b.by - bob, G.w, G.h, groupColour (g_), a * groupAlpha, g_ * 7 + b.k * 3 + b.row);
            }
            if (active)
            {
                const float db = lvl < 0.001f ? -100.0f : 20.0f * std::log10 (lvl);
                g.setColour (juce::Colours::white);
                g.setFont (juce::FontOptions (24.0f, juce::Font::bold));
                g.drawText (juce::String (ids::groupName[g_]).toUpperCase() + "   " + (db < -99 ? juce::String ("-inf") : juce::String (db, 1)) + " dB   ·   "
                                + juce::String (0.2f + groupDist (g_) * 7.8f, 1) + " m from mic",
                            juce::Rectangle<float> (G.px - 500, G.py - G.h - 50, 1000, 30), juce::Justification::centred);
            }
        }
    }

    // главный певец и микрофон: кто ближе к зрителю, тот рисуется впереди
    {
        const auto L = leadGeo(), M = micGeo();
        auto drawSinger = [&] {
            const float lx = L.px, ly = L.py, w = L.w, h = L.h;
            g.setGradientFill (juce::ColourGradient (leadOn ? rgba (255, 230, 160, 0.45f) : rgba (255, 230, 160, 0.05f), lx, ly - h * 0.5f,
                                                     rgba (255, 230, 160, 0.0f), lx + h * 1.1f, ly - h * 0.5f, true));
            g.fillRect (lx - h * 1.2f, ly - h * 1.6f, h * 2.4f, h * 1.8f);
            figure (g, lx, ly, w, h, juce::Colour (0xffefe4c8), leadOn ? 1.0f : 0.3f, 1);
            if (leadOn)
            {
                g.setColour (rgba (230, 211, 163, 0.9f));
                const float hy = ly - h * 0.66f - w * 0.21f * 0.85f - w * 0.33f;
                g.drawEllipse (lx - w * 0.28f, hy - w * 0.07f, w * 0.56f, w * 0.14f, 4.0f * L.sc);
            }
        };
        auto drawMic = [&] {
            juce::Graphics::ScopedSaveState s (g);
            g.addTransform (juce::AffineTransform::scale (M.sc).translated (M.px, M.py));
            g.setColour (juce::Colour (0xff2b2840));
            g.fillEllipse (-46, -10, 92, 20);
            g.setColour (juce::Colour (0xff6e6a8c));
            g.drawLine (0, 0, 0, -116, 7.0f);
            g.setColour (rgba (230, 211, 163, 0.55f));
            g.drawEllipse (-30, -154 - 34, 60, 68, 3.0f);
            juce::ColourGradient mg (juce::Colour (0xffd9d6e8), -14, 0, juce::Colour (0xff3a3652), 14, 0, false);
            mg.addColour (0.5, juce::Colour (0xff8e8aa8));
            g.setGradientFill (mg);
            g.fillRoundedRectangle (-14, -184, 28, 66, 14);
            g.setColour (rgba (10, 8, 24, 0.55f));
            for (int i = 0; i < 6; ++i) g.fillRect (-11.0f, -176.0f + (float) i * 8.0f, 22.0f, 2.0f);
        };
        // зоны микрофона
        {
            const float dashes[] = { 10.0f, 10.0f };
            int i = 0;
            for (float r : { 140.0f, 300.0f, 480.0f })
            {
                juce::Path ring, dashed;
                ring.addEllipse (M.px - r * M.sc, M.py - r * M.sc * 0.32f, r * M.sc * 2, r * M.sc * 0.64f);
                juce::PathStrokeType (2.5f).createDashedStroke (dashed, ring, dashes, 2);
                g.setColour (rgba (230, 211, 163, 0.28f - (float) i * 0.07f));
                g.fillPath (dashed);
                ++i;
            }
        }
        if (M.py > L.py) { drawSinger(); drawMic(); } else { drawMic(); drawSinger(); }
        const float d = leadDist();
        {
            const float dashes[] = { 8.0f, 8.0f };
            g.setColour (rgba (230, 211, 163, 0.45f));
            g.drawDashedLine (juce::Line<float> (L.px, L.py - L.h * 0.35f, M.px, M.py - 150.0f * M.sc), dashes, 2, 2.0f);
        }
        g.setColour (leadOn ? juce::Colour (0xffffe9a8) : juce::Colour (0xff6f6248));
        g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
        g.drawText ((leadOn ? juce::String ("LEAD") : juce::String ("LEAD OFF")) + "  ·  " + juce::String (0.15f + d * 5.85f, 1) + " m from mic",
                    juce::Rectangle<float> (L.px - 300, L.py + 12, 600, 30), juce::Justification::centred);
    }

    // стерео-метр L/R
    for (int i = 0; i < 2; ++i)
    {
        const float x = i == 0 ? 70.0f : kW - 70.0f;
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (x - 14, FL.getBottom() - 170, 28.0f, 170.0f);
        const float hh = 170.0f * met[i];
        juce::ColourGradient mg (juce::Colour (0xff46c3a0), 0.0f, FL.getBottom(), juce::Colour (0xffe0607f), 0.0f, FL.getBottom() - 170, false);
        mg.addColour (0.7, juce::Colour (0xfff0b34a));
        g.setGradientFill (mg);
        g.fillRect (x - 14, FL.getBottom() - hh, 28.0f, hh);
        g.setColour (juce::Colour (0xff8f8aa8));
        g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
        g.drawText (i == 0 ? "L" : "R", juce::Rectangle<float> (x - 20, FL.getBottom() + 8, 40, 24), juce::Justification::centred);
    }
    // слушатель
    g.setColour (rgba (230, 211, 163, 0.85f));
    g.fillEllipse (kW / 2 + 170 - 10, kH - 24 - 10, 20, 20);
    g.setColour (rgba (230, 211, 163, 0.4f));
    g.drawEllipse (kW / 2 + 170 - 22, kH - 24 - 22, 44, 44, 2.0f);
    g.setColour (rgba (230, 211, 163, 0.8f));
    g.setFont (juce::FontOptions (20.0f));
    g.drawText ("LISTENER", juce::Rectangle<float> (kW / 2 + 204, kH - 36, 200, 24), juce::Justification::left);
    g.setColour (juce::Colour (0xff8f8aa8));
    g.setFont (juce::FontOptions (22.0f));
    g.drawText ("drag a whole group (grab any figure) · singer and mic are draggable   ·   left / right = pan   ·   forward / back = distance (volume, brightness, reverb)",
                juce::Rectangle<float> (0, 26, kW, 28), juce::Justification::centred);
}

// ============================================================================ Look & feel
ChoirLookAndFeel::ChoirLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffe6d3a3));
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, juce::Colour (0xffb9a888));
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff15122a));
    setColour (juce::ComboBox::textColourId, juce::Colour (0xffe6e0f5));
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff4a4472));
    setColour (juce::ComboBox::arrowColourId, kGold);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff15122a));
    setColour (juce::PopupMenu::textColourId, juce::Colour (0xffe6e0f5));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff4a4472));
}

void ChoirLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&)
{
    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (6.0f);
    const float d = std::min (r.getWidth(), r.getHeight());
    const auto c = r.getCentre();
    const float rad = d * 0.5f;
    const float ang = start + pos * (end - start);

    juce::Path track;
    track.addCentredArc (c.x, c.y, rad, rad, 0.0f, start, end, true);
    g.setColour (juce::Colour (0xff2a2640));
    g.strokePath (track, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path val;
    val.addCentredArc (c.x, c.y, rad, rad, 0.0f, start, ang, true);
    g.setColour (kGold);
    g.strokePath (val, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setColour (juce::Colour (0xff15122a));
    g.fillEllipse (c.x - rad * 0.68f, c.y - rad * 0.68f, rad * 1.36f, rad * 1.36f);
    juce::Path tick;
    tick.addRoundedRectangle (-1.5f, -rad * 0.62f, 3.0f, rad * 0.32f, 1.5f);
    g.setColour (juce::Colour (0xfff2e2b8));
    g.fillPath (tick, juce::AffineTransform::rotation (ang).translated (c.x, c.y));
}

void ChoirLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    const auto r = b.getLocalBounds().toFloat().reduced (1.5f);
    const bool on = b.getToggleState();
    g.setColour (on ? juce::Colour (0xff2a2012) : juce::Colour (0xff17120c));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (on ? kGold : juce::Colour (0xff4a4472));
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, highlighted ? 2.0f : 1.4f);
    // значок питания
    const auto c = juce::Point<float> (r.getX() + r.getHeight() * 0.62f, r.getCentreY());
    juce::Path arc;
    arc.addCentredArc (c.x, c.y, 6.0f, 6.0f, 0.0f, 0.55f, juce::MathConstants<float>::twoPi - 0.55f, true);
    arc.startNewSubPath (c.x, c.y - 8.0f);
    arc.lineTo (c.x, c.y - 1.5f);
    g.strokePath (arc, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (on ? kGold : juce::Colour (0xff9c8a6a));
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (r.getHeight() * 1.0f), juce::Justification::centredLeft);
}

void ChoirLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                         juce::Slider::SliderStyle, juce::Slider& s)
{
    const float cy = (float) y + (float) h * 0.5f;
    g.setColour (juce::Colour (0xff2a2640));
    g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) w, 4.0f, 2.0f);
    const auto col = s.findColour (juce::Slider::thumbColourId);
    g.setColour (col);
    g.fillRoundedRectangle ((float) x, cy - 2.0f, pos - (float) x, 4.0f, 2.0f);
    g.fillEllipse (pos - 6.0f, cy - 6.0f, 12.0f, 12.0f);
}

// ============================================================================ Editor
void ChoirStageEditor::addKnob (Knob& k, const juce::String& text, const juce::String& paramId)
{
    k.slider.setLookAndFeel (&laf);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
    addAndMakeVisible (k.slider);
    k.label.setText (text.toUpperCase(), juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    addAndMakeVisible (k.label);
    k.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, paramId, k.slider);
}

ChoirStageEditor::ChoirStageEditor (ChoirStageProcessor& p) : AudioProcessorEditor (&p), proc (p), stage (p)
{
    setLookAndFeel (&laf);
    setSize (940, 810);

    addAndMakeVisible (logo);
    addAndMakeVisible (stage);

    addKnob (kVoices, "Voices", "voices");
    addKnob (kHMix, "Harmony mix", "hmix");
    addKnob (kVariety, "Timbre variety", "variety");
    addKnob (kSpread, "Spread", "spread");
    addKnob (kVibrato, "Vibrato", "vibrato");
    addKnob (kRev, "Reverb", "revmix");
    addKnob (kSize, "Hall size", "revsize");
    addKnob (kMix, "Mix", "mix");
    addKnob (kOut, "Output", "out");
    kOut.slider.setTextValueSuffix (" dB");

    harmonyBox.addItemList (proc.apvts.getParameter ("harmony")->getAllValueStrings(), 1);
    addAndMakeVisible (harmonyBox);
    harmonyAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "harmony", harmonyBox);
    harmonyLabel.setText ("HARMONY", juce::dontSendNotification);
    harmonyLabel.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    addAndMakeVisible (harmonyLabel);

    for (auto* b : { &leadBtn, &choirBtn })
    {
        b->setLookAndFeel (&laf);
        addAndMakeVisible (*b);
    }
    leadAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "lead", leadBtn);
    choirAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "choir", choirBtn);

    for (int i = 0; i < kNumLayouts; ++i) layoutBox.addItem (kLayouts[i].name, i + 1);
    layoutBox.setTextWhenNothingSelected ("Choose a stage layout...");
    layoutBox.onChange = [this] { applyLayout (layoutBox.getSelectedId() - 1); };
    addAndMakeVisible (layoutBox);
    layoutLabel.setText ("STAGE LAYOUT", juce::dontSendNotification);
    layoutLabel.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    addAndMakeVisible (layoutLabel);

    for (int g = 0; g < choir::kGroups; ++g)
    {
        auto& s = levelSlider[g];
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 18);
        s.setColour (juce::Slider::thumbColourId, StageComponent::groupColour (g));
        s.setLookAndFeel (&laf);
        s.setTextValueSuffix ("");
        addAndMakeVisible (s);
        levelAtt[g] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, ids::gl (g), s);
        levelLabel[g].setText (juce::String (ids::groupName[g]).toUpperCase(), juce::dontSendNotification);
        levelLabel[g].setColour (juce::Label::textColourId, StageComponent::groupColour (g));
        levelLabel[g].setFont (juce::FontOptions (11.0f, juce::Font::bold));
        addAndMakeVisible (levelLabel[g]);
    }
}

ChoirStageEditor::~ChoirStageEditor()
{
    for (auto* k : { &kVoices, &kHMix, &kVariety, &kSpread, &kVibrato, &kRev, &kSize, &kMix, &kOut }) k->slider.setLookAndFeel (nullptr);
    for (auto& s : levelSlider) s.setLookAndFeel (nullptr);
    leadBtn.setLookAndFeel (nullptr);
    choirBtn.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void ChoirStageEditor::applyLayout (int i)
{
    if (i < 0 || i >= kNumLayouts) return;
    for (int g = 0; g < choir::kGroups; ++g)
    {
        const std::pair<juce::String, float> v[2] = { { ids::gx (g), kLayouts[i].x[g] }, { ids::gy (g), kLayouts[i].y[g] } };
        for (auto& [id, val] : v)
        {
            auto* p = proc.apvts.getParameter (id);
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (val));
            p->endChangeGesture();
        }
    }
}

void ChoirStageEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBg);
    g.setColour (juce::Colour (0xff0a0818));
    g.fillRect (getLocalBounds().withTrimmedTop (stage.getBottom()));
}

void ChoirStageEditor::resized()
{
    auto r = getLocalBounds();
    logo.setBounds (r.removeFromTop (150));
    stage.setBounds (r.removeFromTop (400));

    auto row1 = r.removeFromTop (44).reduced (24, 8);
    layoutLabel.setBounds (row1.removeFromLeft (92));
    layoutBox.setBounds (row1.removeFromLeft (230));
    row1.removeFromLeft (30);
    harmonyLabel.setBounds (row1.removeFromLeft (70));
    harmonyBox.setBounds (row1.removeFromLeft (180));
    row1.removeFromLeft (24);
    leadBtn.setBounds (row1.removeFromLeft (92));
    row1.removeFromLeft (8);
    choirBtn.setBounds (row1.removeFromLeft (100));

    auto row2 = r.removeFromTop (104).reduced (24, 0);
    const int kw = row2.getWidth() / 9;
    Knob* ks[] = { &kVoices, &kHMix, &kVariety, &kSpread, &kVibrato, &kRev, &kSize, &kMix, &kOut };
    for (auto* k : ks)
    {
        auto cell = row2.removeFromLeft (kw);
        k->label.setBounds (cell.removeFromTop (16));
        k->slider.setBounds (cell);
    }

    auto row3 = r.reduced (24, 4);
    const int half = row3.getWidth() / 2;
    for (int g = 0; g < choir::kGroups; ++g)
    {
        const int col = g % 2, rw = g / 2;
        auto cell = juce::Rectangle<int> (row3.getX() + col * half, row3.getY() + rw * 26, half - 20, 24);
        levelLabel[g].setBounds (cell.removeFromLeft (84));
        levelSlider[g].setBounds (cell);
    }
}

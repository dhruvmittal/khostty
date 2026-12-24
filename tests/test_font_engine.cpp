#include "font/font_engine.h"
#include "font/glyph_atlas.h"
#include "font/sprite_renderer.h"

#include <QTest>
#include <cmath>
#include <vector>

using namespace khostty::font;

class TestFontEngine : public QObject {
    Q_OBJECT

private slots:
    void integerMetricsAcrossDprs() {
        FontEngine engine;
        const double dprs[] = {1.0, 1.25, 1.5, 2.0};
        int prevW = 0;
        int prevH = 0;
        for (double dpr : dprs) {
            engine.configure(QStringLiteral("monospace"), 11.0, dpr);
            const auto& m = engine.metrics();
            QVERIFY(m.cellWidthPx >= 4);
            QVERIFY(m.cellHeightPx >= 8);
            QVERIFY(m.ascentPx >= 1);
            QVERIFY(m.descentPx >= 1);
            QVERIFY(m.baselinePx >= m.ascentPx);
            QVERIFY(m.underlinePosPx > m.baselinePx);
            QVERIFY(m.underlineThicknessPx >= 1);
            QVERIFY(m.strikePosPx >= 0 && m.strikePosPx < m.cellHeightPx);
            QVERIFY(m.strikeThicknessPx >= 1);
            QCOMPARE(m.dpr, dpr);
            QVERIFY(m.cellWidthPx >= prevW);
            QVERIFY(m.cellHeightPx >= prevH);
            prevW = m.cellWidthPx;
            prevH = m.cellHeightPx;
        }
    }

    void asciiFastPath() {
        FontEngine engine;
        engine.configure(QStringLiteral("monospace"), 12.0, 1.0);
        QVERIFY(engine.asciiGlyphId(FontStyle::Regular, 'A') != 0);
        QVERIFY(engine.asciiGlyphId(FontStyle::Regular, 'z') != 0);

        std::vector<CellInput> row;
        const QByteArray text = "HelloWorld";
        for (int i = 0; i < text.size(); ++i) {
            CellInput c{};
            c.col = static_cast<uint16_t>(i);
            c.spanCells = 1;
            c.runKey = 1;
            c.codepoints.append(static_cast<uint32_t>(text[i]));
            row.push_back(std::move(c));
        }

        std::vector<ShapedGlyph> glyphs;
        engine.shapeRow(0, row, glyphs);
        QCOMPARE(glyphs.size(), static_cast<size_t>(text.size()));
        for (const auto& g : glyphs) {
            QCOMPARE(g.usedFastPath, uint8_t(1));
            QCOMPARE(g.isColor, uint8_t(0));
            QVERIFY(g.atlasW > 0 && g.atlasH > 0);
        }
    }

    void harfbuzzLigaturesAndRunSplitting() {
        FontEngine engine;
        engine.configure(QStringLiteral("Fira Code"), 12.0, 1.0);
        engine.setLigaturesEnabled(true);

        // Same runKey: "->" should go through HarfBuzz (usedFastPath == 0).
        std::vector<CellInput> row;
        const char* arrow = "->";
        for (int i = 0; i < 2; ++i) {
            CellInput c{};
            c.col = static_cast<uint16_t>(i);
            c.runKey = 100;
            c.codepoints.append(static_cast<uint32_t>(arrow[i]));
            row.push_back(std::move(c));
        }
        std::vector<ShapedGlyph> sameRun;
        engine.shapeRow(0, row, sameRun);
        QVERIFY(!sameRun.empty());
        QCOMPARE(sameRun[0].usedFastPath, uint8_t(0));

        // Split runKey across SGR/inverse/selection boundary -> must shape each cell separately.
        row[1].runKey = 200;
        std::vector<ShapedGlyph> splitRun;
        engine.shapeRow(0, row, splitRun);
        QCOMPARE(splitRun.size(), size_t(2));
        QCOMPARE(splitRun[0].cellCol, uint16_t(0));
        QCOMPARE(splitRun[1].cellCol, uint16_t(1));
    }

    void spacerTailSkipped() {
        FontEngine engine;
        engine.configure(QStringLiteral("monospace"), 12.0, 1.0);

        std::vector<CellInput> row;
        CellInput lead{};
        lead.col = 0;
        lead.spanCells = 2;
        lead.wide = GHOSTTY_CELL_WIDE_WIDE;
        lead.runKey = 1;
        lead.codepoints.append('W');
        row.push_back(lead);

        CellInput tail{};
        tail.col = 1;
        tail.spanCells = 1;
        tail.wide = GHOSTTY_CELL_WIDE_SPACER_TAIL;
        tail.runKey = 1;
        tail.codepoints.append('W'); // Even if populated, SPACER_TAIL must never render!
        row.push_back(tail);

        CellInput after{};
        after.col = 2;
        after.spanCells = 1;
        after.wide = GHOSTTY_CELL_WIDE_NARROW;
        after.runKey = 1;
        after.codepoints.append('A');
        row.push_back(after);

        std::vector<ShapedGlyph> glyphs;
        engine.shapeRow(0, row, glyphs);
        QCOMPARE(glyphs.size(), size_t(2));
        QCOMPARE(glyphs[0].cellCol, uint16_t(0));
        QCOMPARE(glyphs[1].cellCol, uint16_t(2));
    }

    void proceduralBoxDrawingCoverage() {
        const int w = 11;
        const int h = 23;
        std::vector<uint8_t> alpha;

        // Every codepoint in U+2500..U+259F must rasterize cleanly at exact cell size.
        for (uint32_t cp = 0x2500u; cp <= 0x259Fu; ++cp) {
            QVERIFY2(SpriteRenderer::rasterize(cp, w, h, 1, alpha),
                     qPrintable(QStringLiteral("Missing sprite U+%1").arg(cp, 4, 16, QLatin1Char('0'))));
            QCOMPARE(alpha.size(), static_cast<size_t>(w * h));
            bool anyLit = false;
            for (uint8_t v : alpha) {
                if (v > 0) {
                    anyLit = true;
                    break;
                }
            }
            QVERIFY2(anyLit, qPrintable(QStringLiteral("Empty sprite U+%1").arg(cp, 4, 16, QLatin1Char('0'))));
        }

        // Horizontal line U+2500 must touch BOTH x=0 and x=w-1 on the same row (zero seam!).
        QVERIFY(SpriteRenderer::rasterize(0x2500u, w, h, 1, alpha));
        const int midY = h / 2;
        QCOMPARE(alpha[static_cast<size_t>(midY) * w + 0], uint8_t(255));
        QCOMPARE(alpha[static_cast<size_t>(midY) * w + (w - 1)], uint8_t(255));

        // Vertical line U+2502 must touch BOTH y=0 and y=h-1 on the same column.
        QVERIFY(SpriteRenderer::rasterize(0x2502u, w, h, 1, alpha));
        const int midX = w / 2;
        QCOMPARE(alpha[0 * w + midX], uint8_t(255));
        QCOMPARE(alpha[static_cast<size_t>(h - 1) * w + midX], uint8_t(255));

        // Full block U+2588 fills every pixel at 255.
        QVERIFY(SpriteRenderer::rasterize(0x2588u, w, h, 1, alpha));
        for (uint8_t v : alpha) {
            QCOMPARE(v, uint8_t(255));
        }
    }

    void bgraToPremultipliedRgbaSwizzle() {
        const uint8_t srcBgra[8] = {
            20, 100, 200, 255, // B=20, G=100, R=200, A=255 -> R=200, G=100, B=20, A=255
            0,  255, 128, 128, // straight B=0, G=255, R=128, A=128
        };
        uint8_t dstPremul[8]{};
        GlyphAtlas::bgraToPremultipliedRgba(srcBgra, dstPremul, 2, false);
        QCOMPARE(dstPremul[0], uint8_t(200));
        QCOMPARE(dstPremul[1], uint8_t(100));
        QCOMPARE(dstPremul[2], uint8_t(20));
        QCOMPARE(dstPremul[3], uint8_t(255));

        GlyphAtlas::bgraToPremultipliedRgba(srcBgra, dstPremul, 2, true);
        QCOMPARE(dstPremul[4], uint8_t(64));  // 128 * 128 / 255 ~= 64
        QCOMPARE(dstPremul[5], uint8_t(128)); // 255 * 128 / 255 ~= 128
        QCOMPARE(dstPremul[6], uint8_t(0));
        QCOMPARE(dstPremul[7], uint8_t(128));
    }

    void atlasPackingGrowAndReset() {
        GlyphAtlas atlas(64, 128);
        QCOMPARE(atlas.width(), uint16_t(64));
        QCOMPARE(atlas.height(), uint16_t(64));

        // Grayscale pixels must be stored as (255, 255, 255, alpha).
        const std::vector<uint8_t> gray(16 * 16, 173);
        const GlyphKey k0{1, 1, 16, 16, 0};
        const AtlasRegion r0 = atlas.insertGrayscale(k0, 16, 16, 0, 12, gray.data());
        QVERIFY(r0.valid);
        QCOMPARE(r0.isColor, uint8_t(0));
        const auto uploads = atlas.takePendingUploads();
        QCOMPARE(uploads.size(), size_t(1));
        QCOMPARE(static_cast<uint8_t>(uploads[0].rgbaPixels[0]), uint8_t(255));
        QCOMPARE(static_cast<uint8_t>(uploads[0].rgbaPixels[1]), uint8_t(255));
        QCOMPARE(static_cast<uint8_t>(uploads[0].rgbaPixels[2]), uint8_t(255));
        QCOMPARE(static_cast<uint8_t>(uploads[0].rgbaPixels[3]), uint8_t(173));

        // Fill until growth (64 -> 128) and then eviction/reset at 128x128.
        const uint64_t initialGen = atlas.generation();
        const std::vector<uint8_t> big(48 * 48, 255);
        for (uint32_t id = 2; id <= 12; ++id) {
            const GlyphKey k{1, id, 48, 48, 0};
            const AtlasRegion r = atlas.insertGrayscale(k, 48, 48, 0, 48, big.data());
            QVERIFY(r.valid);
        }
        QCOMPARE(atlas.width(), uint16_t(128));
        QCOMPARE(atlas.height(), uint16_t(128));
        QVERIFY(atlas.generation() > initialGen);
        QVERIFY(atlas.resetCount() >= 1);
    }

    void puaConstraintAndIsolation() {
        QVERIFY(FontEngine::isPuaCodepoint(0xE0B0u));
        QVERIFY(FontEngine::isPuaCodepoint(0xF0123u));
        QVERIFY(!FontEngine::isPuaCodepoint('A'));

        float ow = 0, oh = 0;
        FontEngine::constrainRect(40.0f, 20.0f, 10.0f, 20.0f, ow, oh);
        QCOMPARE(ow, 10.0f);
        QCOMPARE(oh, 5.0f);

        // Two independent FontEngine instances (per-window isolation).
        FontEngine winA;
        FontEngine winB;
        winA.configure(QStringLiteral("monospace"), 10.0, 1.0);
        winB.configure(QStringLiteral("monospace"), 16.0, 2.0);
        QVERIFY(winA.metrics().cellHeightPx < winB.metrics().cellHeightPx);
    }
};

QTEST_MAIN(TestFontEngine)
#include "test_font_engine.moc"

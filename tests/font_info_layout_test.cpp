/* -*- C++ -*-
 *
 *  font_info_layout_test.cpp - Host C++11 unit tests for FontInfo proportional
 *  character advance, line wrapping, dirty rect / updated area, ruby, and
 *  TATE_MODE preservation.
 */

#include "FontInfo.h"
#include <SDL2/SDL_ttf.h>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

std::string g_stdoutpath;
std::string g_stderrpath;

namespace {

FontInfo MakeHorizontalFont(int font_size, int pitch_x, int pitch_y,
                            int cols, int rows, int top_x = 0, int top_y = 0) {
    FontInfo fi;
    fi.tateyoko_mode = FontInfo::YOKO_MODE;
    fi.font_size_xy[0] = font_size;
    fi.font_size_xy[1] = font_size;
    fi.pitch_xy[0] = pitch_x;
    fi.pitch_xy[1] = pitch_y;
    fi.num_xy[0] = cols;
    fi.num_xy[1] = rows;
    fi.top_xy[0] = top_x;
    fi.top_xy[1] = top_y;
    fi.clear();
    return fi;
}

void TestScaledGlyphWidthAndLogicalConversion() {
    // Normal positive bearing glyph ('m' at size 25: minx=2, maxx=22, adv=23).
    assert(FontInfo::calcScaledGlyphWidth(2, 22, 23) == 23);

    // Space (' ' at size 25: minx=0, maxx=0, adv=6) -> uses advance, never 0.
    assert(FontInfo::calcScaledGlyphWidth(0, 0, 6) == 6);

    // Negative left bearing where bbox exceeds advance ('Y': minx=-1, maxx=14, adv=13).
    assert(FontInfo::calcScaledGlyphWidth(-1, 14, 13) == 15);

    // Negative left bearing where advance equals bbox ('j': minx=-2, maxx=5, adv=7).
    assert(FontInfo::calcScaledGlyphWidth(-2, 5, 7) == 7);

    // Right overhang ('A': minx=0, maxx=16, adv=15) -> uses maxx=16.
    assert(FontInfo::calcScaledGlyphWidth(0, 16, 15) == 16);

    // Degenerate / negative metrics clamped cleanly to 0.
    assert(FontInfo::calcScaledGlyphWidth(0, 0, 0) == 0);
    assert(FontInfo::calcScaledGlyphWidth(5, 0, -2) == 0);

    // Logical conversion with 1:1, upscale, and downscale ratios (ceiling division).
    assert(FontInfo::scaleGlyphWidthToLogical(23, 1, 1) == 23);
    assert(FontInfo::scaleGlyphWidthToLogical(37, 3, 2) == 25); // ceil(74/3) = 25
    assert(FontInfo::scaleGlyphWidthToLogical(34, 4, 3) == 26); // ceil(102/4) = 26
    assert(FontInfo::scaleGlyphWidthToLogical(18, 3, 4) == 24); // ceil(72/3) = 24
    assert(FontInfo::scaleGlyphWidthToLogical(1, 3, 2) == 1);   // ceil(2/3) = 1
    assert(FontInfo::scaleGlyphWidthToLogical(0, 3, 2) == 0);
    assert(FontInfo::scaleGlyphWidthToLogical(20, 0, 2) == 0);
}

void TestClassificationAndAdvanceCalculation() {
    // Typical ONS setup: font_size=25, pitch=26 -> char_spacing=1, half_spacing=1.
    FontInfo fi = MakeHorizontalFont(25, 26, 28, 20, 4);
    int hankaku = 0;
    int px = 0;

    // 1. CJK ideograph ('中' U+4E2D, w=25) -> exact legacy full-width grid (2, 26).
    fi.computeCharAdvance(0x4E2D, false, 25, hankaku, px);
    assert(hankaku == 2 && px == 26);

    // 2. Hiragana / Katakana / Fullwidth brackets / Ideographic space -> (2, 26).
    fi.computeCharAdvance(0x3042, false, 25, hankaku, px);
    assert(hankaku == 2 && px == 26);
    fi.computeCharAdvance(0x3010, false, 25, hankaku, px); // 【
    assert(hankaku == 2 && px == 26);
    fi.computeCharAdvance(0xFF08, false, 25, hankaku, px); // （
    assert(hankaku == 2 && px == 26);
    fi.computeCharAdvance(0x3000, false, 25, hankaku, px); // fullwidth space
    assert(hankaku == 2 && px == 26);
    fi.computeCharAdvance(0x2014, false, 22, hankaku, px); // — em-dash (>= 0x1100)
    assert(hankaku == 2 && px == 26);
    fi.computeCharAdvance(0x2026, false, 25, hankaku, px); // … ellipsis
    assert(hankaku == 2 && px == 26);

    // 3. Full-em Latin-1 symbol ('·' U+00B7, w=25 == em) -> full-width (2, 26).
    fi.computeCharAdvance(0x00B7, false, 25, hankaku, px);
    assert(hankaku == 2 && px == 26);

    // 4. Proportional ASCII glyphs in NotoSansSC at size 25:
    //    'm'=23 -> 24, 'W'=22 -> 23, 'O'=19 -> 20, 'i'=7 -> 8, ' '=6 -> 7.
    fi.computeCharAdvance('m', true, 23, hankaku, px);
    assert(hankaku == 1 && px == 24);
    fi.computeCharAdvance('W', true, 22, hankaku, px);
    assert(hankaku == 1 && px == 23);
    fi.computeCharAdvance('O', true, 19, hankaku, px);
    assert(hankaku == 1 && px == 20);
    fi.computeCharAdvance('i', true, 7, hankaku, px);
    assert(hankaku == 1 && px == 8);
    fi.computeCharAdvance(' ', true, 6, hankaku, px);
    assert(hankaku == 1 && px == 7);

    // 5. Half-width Katakana (U+FF71 'ｱ', 3-byte UTF-8 so is_single_byte=false):
    fi.computeCharAdvance(0xFF71, false, 13, hankaku, px);
    assert(hankaku == 1 && px == 14);

    // 6. Narrow Latin/Cyrillic (U+00E9 'é' w=14, U+0410 'А' w=16):
    fi.computeCharAdvance(0x00E9, false, 14, hankaku, px);
    assert(hankaku == 1 && px == 15);
    fi.computeCharAdvance(0x0410, false, 16, hankaku, px);
    assert(hankaku == 1 && px == 17);

    // 7. Missing ASCII glyph (logical_glyph_w=0) falls back to pitch/2 (13), not 1.
    fi.computeCharAdvance('?', true, 0, hankaku, px);
    assert(hankaku == 1 && px == 13);

    // 8. Tight/condensed CJK pitch (pitch=24 < font_size=25):
    //    CJK respects condensed pitch=24; ASCII uses half_spacing=0 (w=23 -> 23).
    FontInfo tight = MakeHorizontalFont(25, 24, 26, 20, 4);
    tight.computeCharAdvance(0x4E2D, false, 25, hankaku, px);
    assert(hankaku == 2 && px == 24);
    tight.computeCharAdvance('m', true, 23, hankaku, px);
    assert(hankaku == 1 && px == 23);

    // 9. Oversized full-width symbol when pitch >= font_size doesn't clip.
    fi.computeCharAdvance(0x2122, false, 28, hankaku, px);
    assert(hankaku == 2 && px == 28);
}

void TestAdvanceCharOddPitchZeroDriftAndSetXY() {
    // Odd pitch_xy[0] = 25 must NEVER accumulate integer division drift.
    FontInfo fi = MakeHorizontalFont(24, 25, 27, 20, 4, 10, 20);
    assert(fi.x(false) == 10);

    const int steps[][2] = {
        {1, 18}, {1, 23}, {2, 25}, {1, 7}, {1, 6}, {2, 25}, {1, 22}, {1, 15},
    };
    int expected_x = 10;
    for (std::size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
        fi.advanceChar(steps[i][0], steps[i][1]);
        expected_x += steps[i][1];
        assert(fi.x(false) == expected_x);
    }
    assert(fi.line_offset_xy[0] != 0);

    // setXY(x, -1) resets line_offset_xy[0] while preserving y and line_offset_xy[1].
    fi.line_offset_xy[1] = 5;
    fi.setXY(3, -1);
    assert(fi.xy[0] == 6);
    assert(fi.line_offset_xy[0] == 0);
    assert(fi.line_offset_xy[1] == 5);
    assert(fi.x(false) == 10 + 3 * 25);

    // setXY(-1, y) resets line_offset_xy[1] while preserving x and line_offset_xy[0].
    fi.line_offset_xy[0] = 9;
    fi.setXY(-1, 2);
    assert(fi.xy[1] == 4);
    assert(fi.line_offset_xy[0] == 9);
    assert(fi.line_offset_xy[1] == 0);
}

void TestWrappingEndOfLineAndOverflow() {
    // 20 CJK columns at pitch=26 -> line width limit = 520px.
    FontInfo fi = MakeHorizontalFont(25, 26, 28, 20, 4);

    // 1. Exact 20 CJK chars fit without wrapping; 21st triggers EOL.
    for (int i = 0; i < 20; ++i) {
        assert(!fi.isEndOfLine());
        assert(!fi.willOverflowLine(26));
        fi.advanceChar(2, 26);
    }
    assert(fi.xy[0] == 40);
    assert(fi.line_offset_xy[0] == 0);
    assert(fi.isEndOfLine());
    assert(fi.willOverflowLine(26));

    // 2. Mixed wide ASCII wraps BEFORE overflowing right edge of 520px box!
    fi.clear();
    // 19 CJK chars = 494px.
    for (int i = 0; i < 19; ++i) fi.advanceChar(2, 26);
    // 'm' (24px) -> 494 + 24 = 518 <= 520 -> fits!
    assert(!fi.willOverflowLine(24));
    fi.advanceChar(1, 24);
    assert(fi.x(false) == 518);
    assert(!fi.isEndOfLine());
    // Next CJK (26px): 518 + 26 = 544 > 520 -> MUST wrap BEFORE blitting!
    assert(fi.willOverflowLine(26));
    // Even narrow 'i' (8px): 518 + 8 = 526 > 520 -> MUST wrap!
    assert(fi.willOverflowLine(8));

    // 3. Narrow ASCII allows fitting full visual width instead of wrapping early.
    fi.clear();
    int narrow_count = 0;
    while (!fi.willOverflowLine(8)) {
        fi.advanceChar(1, 8);
        ++narrow_count;
    }
    assert(narrow_count == 65); // 65 * 8 = 520px!
    assert(fi.isEndOfLine());

    // 4. Empty line NEVER triggers willOverflowLine even if advance > line width.
    FontInfo tiny = MakeHorizontalFont(25, 20, 20, 1, 1);
    assert(!tiny.willOverflowLine(25));

    // 5. Kinsoku margin check accounts for line_offset_xy.
    fi.clear();
    // 18 CJK (468px) + 'm' (24px) = 492px (only 28px left < 2 fullwidth chars).
    for (int i = 0; i < 18; ++i) fi.advanceChar(2, 26);
    fi.advanceChar(1, 24);
    // 492 + 26 (margin=2) = 518 < 520 (1 char fits), 492 + 52 (margin=4) >= 520.
    assert(!fi.isEndOfLine(2));
    assert(fi.isEndOfLine(4));
}

void TestCalcUpdatedAreaProportionalAndMultiLine() {
    FontInfo fi = MakeHorizontalFont(25, 26, 28, 40, 4, 16, 32);

    // Start mid-line with existing non-zero proportional offset.
    fi.advanceChar(1, 24); // x = 16 + 24 = 40
    int start_xy[2] = { fi.xy[0], fi.xy[1] };
    int start_offset[2] = { fi.line_offset_xy[0], fi.line_offset_xy[1] };

    // Draw "ONS" (20 + 19 + 16 = 55px) on same line.
    fi.advanceChar(1, 20);
    fi.advanceChar(1, 19);
    fi.advanceChar(1, 16);

    SDL_Rect r = fi.calcUpdatedArea(start_xy, 1, 1, start_offset);
    assert(r.x == 40);
    assert(r.y == 32);
    assert(r.w == 55 + 1); // exact pixel advance + 1, NOT truncated to 3*13+1=40!
    assert(r.h == 25);

    // Multi-line updated area covers full line width and multi-line height.
    fi.clear();
    int start0[2] = { 0, 0 };
    int offset0[2] = { 0, 0 };
    fi.advanceChar(2, 26);
    fi.newLine();
    fi.advanceChar(1, 24);
    SDL_Rect r_multi = fi.calcUpdatedArea(start0, 1, 1, offset0);
    assert(r_multi.x == 16);
    assert(r_multi.y == 32);
    assert(r_multi.w == 40 * 26);
    assert(r_multi.h == 25 + 28);
}

void TestInitRubyPreservesLineOffset() {
    FontInfo body = MakeHorizontalFont(25, 26, 28, 10, 4, 0, 100);
    // Advance 6 wide ASCII 'm' (6 * 24 = 144px; xy[0]=6, grid=78, line_offset=+66).
    for (int i = 0; i < 6; ++i) body.advanceChar(1, 24);
    assert(body.x(false) == 144);
    assert(body.line_offset_xy[0] == 66);

    // 2-char ruby body (52px) with 6-char ruby (72px -> margin = (72-52+1)/2 = 10):
    // 144 + 52 = 196 < (10-1)*26 = 234 -> stays on line 0!
    FontInfo ruby = body;
    ruby.font_size_xy[0] = 12;
    ruby.font_size_xy[1] = 12;
    int margin = ruby.initRuby(body, 2, 6);
    assert(margin == 10);
    assert(body.xy[1] == 0);
    assert(ruby.top_xy[0] == 144); // aligned over proportional x=144
    assert(body.line_offset_xy[0] == 66 + 10);

    // 2-char ruby body (52px) with 4-char ruby (48px -> offset = (52-48+4)/8 = 1):
    FontInfo body2 = MakeHorizontalFont(25, 26, 28, 10, 4, 0, 100);
    for (int i = 0; i < 6; ++i) body2.advanceChar(1, 24);
    FontInfo ruby_narrow = body2;
    ruby_narrow.font_size_xy[0] = 12;
    ruby_narrow.font_size_xy[1] = 12;
    int margin_narrow = ruby_narrow.initRuby(body2, 2, 4);
    assert(margin_narrow == 0);
    assert(ruby_narrow.top_xy[0] == 144 + 1);
    assert(body2.line_offset_xy[0] == 66);

    // Now advance 2 more 'm' (48px -> 192px) and request 2-char ruby (52px):
    // 192 + 52 = 244 >= 234 -> MUST wrap body2 onto line 1!
    body2.advanceChar(1, 24);
    body2.advanceChar(1, 24);
    FontInfo ruby2 = body2;
    ruby2.font_size_xy[0] = 12;
    ruby2.font_size_xy[1] = 12;
    ruby2.initRuby(body2, 2, 4);
    assert(body2.xy[1] == 2); // wrapped to next line!
    assert(body2.line_offset_xy[0] == 0);
}

void TestTateModePreservesVerticalGrid() {
    FontInfo fi;
    fi.tateyoko_mode = FontInfo::TATE_MODE;
    fi.font_size_xy[0] = 25;
    fi.font_size_xy[1] = 25;
    fi.pitch_xy[0] = 28;
    fi.pitch_xy[1] = 25; // odd vertical pitch
    fi.num_xy[0] = 10;
    fi.num_xy[1] = 10;
    fi.top_xy[0] = 0;
    fi.top_xy[1] = 0;
    fi.clear();

    int hankaku = 0, px = 0;
    // Full-width in TATE_MODE -> (2, 25).
    fi.computeCharAdvance(0x4E2D, false, 25, hankaku, px);
    assert(hankaku == 2 && px == 25);
    fi.advanceCharInHankaku(hankaku);
    assert(fi.y(false) == 25);
    assert(fi.line_offset_xy[1] == 0);

    // Half-width in TATE_MODE -> exact legacy odd-pitch vertical grid, zero line_offset.
    fi.computeCharAdvance('m', true, 23, hankaku, px);
    assert(hankaku == 1 && px == 12);
    fi.advanceCharInHankaku(hankaku);
    assert(fi.y(false) == 37);
    assert(fi.line_offset_xy[1] == 0);

    fi.computeCharAdvance('W', true, 22, hankaku, px);
    assert(hankaku == 1 && px == 13);
    fi.advanceCharInHankaku(hankaku);
    assert(fi.y(false) == 50);
    assert(fi.line_offset_xy[1] == 0);
}

void TestMixedSentenceZeroOverlap() {
    // Real NotoSansSC size=25 widths for:
    // "【Retrom外置简中】ONScripter-Yuri"
    struct GlyphSample {
        unsigned short unicode;
        bool single_byte;
        int glyph_w;
    };
    const GlyphSample samples[] = {
        {0x3010, false, 25}, // 【
        {'R', true, 16}, {'e', true, 14}, {'t', true, 9}, {'r', true, 9},
        {'o', true, 15}, {'m', true, 23},
        {0x5916, false, 25}, {0x7F6E, false, 25}, {0x7B80, false, 25}, {0x4E2D, false, 25},
        {0x3011, false, 25}, // 】
        {'O', true, 19}, {'N', true, 18}, {'S', true, 15}, {'c', true, 13},
        {'r', true, 9}, {'i', true, 7}, {'p', true, 16}, {'t', true, 9},
        {'e', true, 14}, {'r', true, 9}, {'-', true, 9}, {'Y', true, 15},
        {'u', true, 15}, {'r', true, 9}, {'i', true, 7},
    };

    FontInfo fi = MakeHorizontalFont(25, 26, 28, 30, 3);
    int prev_right = 0;
    for (std::size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        int hankaku = 0, step_px = 0;
        fi.computeCharAdvance(samples[i].unicode, samples[i].single_byte,
                              samples[i].glyph_w, hankaku, step_px);
        const int draw_x = fi.x(false);
        // Zero ink overlap guarantee: every glyph starts at or after previous ink right edge.
        assert(draw_x >= prev_right);
        prev_right = draw_x + samples[i].glyph_w;
        fi.advanceChar(hankaku, step_px);
    }

    // Updated area covers the entire rendered string without clipping the right edge.
    int start_xy[2] = {0, 0};
    int start_off[2] = {0, 0};
    SDL_Rect area = fi.calcUpdatedArea(start_xy, 1, 1, start_off);
    assert(area.x == 0);
    assert(area.w >= prev_right);
}

#ifndef __ONS_TEST_STUB_SDL_TTF_H__

void PushU16(std::vector<uint8_t> &buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

void PushI16(std::vector<uint8_t> &buf, int16_t v) {
    PushU16(buf, static_cast<uint16_t>(v));
}

void PushU32(std::vector<uint8_t> &buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

void WriteU32At(std::vector<uint8_t> &buf, std::size_t off, uint32_t v) {
    buf[off + 0] = static_cast<uint8_t>((v >> 24) & 0xFF);
    buf[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFF);
    buf[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFF);
    buf[off + 3] = static_cast<uint8_t>(v & 0xFF);
}

uint32_t SfntChecksum(const std::vector<uint8_t> &data) {
    uint32_t sum = 0;
    const std::size_t padded = (data.size() + 3u) & ~std::size_t(3u);
    for (std::size_t i = 0; i < padded; i += 4) {
        uint32_t word = 0;
        for (std::size_t j = 0; j < 4; ++j) {
            const uint8_t b = (i + j < data.size()) ? data[i + j] : 0u;
            word = (word << 8) | b;
        }
        sum += word;
    }
    return sum;
}

std::vector<uint16_t> DecodeUtf8Bmp(const char *utf8) {
    std::vector<uint16_t> out;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(utf8);
    while (*p) {
        uint32_t cp = 0;
        if ((*p & 0x80u) == 0) {
            cp = *p++;
        } else if ((*p & 0xE0u) == 0xC0u) {
            cp = ((*p & 0x1Fu) << 6) | (p[1] & 0x3Fu);
            p += 2;
        } else if ((*p & 0xF0u) == 0xE0u) {
            cp = ((*p & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu);
            p += 3;
        } else {
            assert(false && "unexpected non-BMP character in test fixture");
        }
        out.push_back(static_cast<uint16_t>(cp));
    }
    return out;
}

bool WriteSyntheticTtf(const std::string &path,
                       const std::string &family,
                       std::vector<uint16_t> cps) {
    std::sort(cps.begin(), cps.end());
    cps.erase(std::unique(cps.begin(), cps.end()), cps.end());
    std::vector<uint16_t> clean;
    for (std::size_t i = 0; i < cps.size(); ++i) {
        if (cps[i] != 0 && cps[i] != 0xFFFF) clean.push_back(cps[i]);
    }
    cps.swap(clean);

    const uint16_t numGlyphs = static_cast<uint16_t>(1 + cps.size());
    std::vector<uint8_t> glyf;
    std::vector<uint32_t> locaOffsets;
    locaOffsets.reserve(numGlyphs + 1);
    std::vector<uint8_t> hmtx;

    struct GlyphAppender {
        std::vector<uint8_t> &glyf;
        std::vector<uint32_t> &loca;
        std::vector<uint8_t> &hmtx;
        void add(bool empty, int16_t xMax, uint16_t adv, int16_t lsb) {
            loca.push_back(static_cast<uint32_t>(glyf.size()));
            PushU16(hmtx, adv);
            PushI16(hmtx, lsb);
            if (empty) return;
            const int16_t xMin = 40, yMin = 0, yMax = 750;
            PushI16(glyf, 1);
            PushI16(glyf, xMin);
            PushI16(glyf, yMin);
            PushI16(glyf, xMax);
            PushI16(glyf, yMax);
            PushU16(glyf, 3);
            PushU16(glyf, 0);
            for (int k = 0; k < 4; ++k) glyf.push_back(0x01);
            PushI16(glyf, xMin);
            PushI16(glyf, static_cast<int16_t>(xMax - xMin));
            PushI16(glyf, 0);
            PushI16(glyf, static_cast<int16_t>(-(xMax - xMin)));
            PushI16(glyf, yMin);
            PushI16(glyf, 0);
            PushI16(glyf, static_cast<int16_t>(yMax - yMin));
            PushI16(glyf, 0);
            while (glyf.size() % 4 != 0) glyf.push_back(0);
        }
    } appender{glyf, locaOffsets, hmtx};

    appender.add(false, 460, 500, 40); // .notdef
    for (std::size_t i = 0; i < cps.size(); ++i) {
        const uint16_t cp = cps[i];
        if (cp == 0x20) {
            appender.add(true, 0, 280, 0);
        } else if (cp == 'm' || cp == 'W') {
            appender.add(false, 880, 920, 40); // wide proportional ASCII
        } else if (cp == 'i' || cp == 'l' || cp == 't' || cp == 'r' || cp == '-') {
            appender.add(false, 320, 360, 40); // narrow proportional ASCII
        } else if (cp <= 0x7E) {
            appender.add(false, 600, 640, 40); // medium proportional ASCII
        } else {
            appender.add(false, 950, 1000, 40); // fullwidth CJK
        }
    }
    locaOffsets.push_back(static_cast<uint32_t>(glyf.size()));
    if (glyf.empty()) glyf.resize(4, 0);

    std::vector<uint8_t> loca;
    for (std::size_t i = 0; i < locaOffsets.size(); ++i) {
        PushU32(loca, locaOffsets[i]);
    }

    struct Seg {
        uint16_t start;
        uint16_t end;
        int16_t delta;
    };
    std::vector<Seg> segs;
    for (std::size_t i = 0; i < cps.size();) {
        const uint16_t start = cps[i];
        const uint16_t firstGid = static_cast<uint16_t>(i + 1);
        std::size_t j = i + 1;
        while (j < cps.size() && cps[j] == static_cast<uint16_t>(cps[j - 1] + 1)) ++j;
        const uint16_t end = cps[j - 1];
        Seg seg;
        seg.start = start;
        seg.end = end;
        seg.delta = static_cast<int16_t>((firstGid - start) & 0xFFFF);
        segs.push_back(seg);
        i = j;
    }
    Seg sentinel = {0xFFFF, 0xFFFF, 1};
    segs.push_back(sentinel);

    const uint16_t segCount = static_cast<uint16_t>(segs.size());
    uint16_t maxPow2 = 1, entrySelector = 0;
    while (maxPow2 * 2 <= segCount) { maxPow2 *= 2; ++entrySelector; }
    const uint16_t searchRange = static_cast<uint16_t>(maxPow2 * 2);
    const uint16_t segCountX2 = static_cast<uint16_t>(segCount * 2);
    const uint16_t rangeShift = static_cast<uint16_t>(segCountX2 - searchRange);
    const uint16_t subLen = static_cast<uint16_t>(16 + 8 * segCount);

    std::vector<uint8_t> cmap;
    PushU16(cmap, 0);
    PushU16(cmap, 1);
    PushU16(cmap, 3);
    PushU16(cmap, 1);
    PushU32(cmap, 12);
    PushU16(cmap, 4);
    PushU16(cmap, subLen);
    PushU16(cmap, 0);
    PushU16(cmap, segCountX2);
    PushU16(cmap, searchRange);
    PushU16(cmap, entrySelector);
    PushU16(cmap, rangeShift);
    for (std::size_t i = 0; i < segs.size(); ++i) PushU16(cmap, segs[i].end);
    PushU16(cmap, 0);
    for (std::size_t i = 0; i < segs.size(); ++i) PushU16(cmap, segs[i].start);
    for (std::size_t i = 0; i < segs.size(); ++i) PushI16(cmap, segs[i].delta);
    for (std::size_t i = 0; i < segs.size(); ++i) PushU16(cmap, 0);

    std::vector<uint8_t> nameTable;
    std::vector<uint8_t> strStorage;
    const uint16_t nameIds[4] = {1, 2, 4, 6};
    const std::string nameVals[4] = {family, "Regular", family, family};
    PushU16(nameTable, 0);
    PushU16(nameTable, 4);
    PushU16(nameTable, static_cast<uint16_t>(6 + 4 * 12));
    for (int i = 0; i < 4; ++i) {
        std::vector<uint8_t> u16be;
        for (std::size_t k = 0; k < nameVals[i].size(); ++k) {
            u16be.push_back(0);
            u16be.push_back(static_cast<uint8_t>(nameVals[i][k]));
        }
        PushU16(nameTable, 3);
        PushU16(nameTable, 1);
        PushU16(nameTable, 0x0409);
        PushU16(nameTable, nameIds[i]);
        PushU16(nameTable, static_cast<uint16_t>(u16be.size()));
        PushU16(nameTable, static_cast<uint16_t>(strStorage.size()));
        strStorage.insert(strStorage.end(), u16be.begin(), u16be.end());
    }
    nameTable.insert(nameTable.end(), strStorage.begin(), strStorage.end());

    std::vector<uint8_t> head;
    PushU32(head, 0x00010000);
    PushU32(head, 0x00010000);
    PushU32(head, 0);
    PushU32(head, 0x5F0F3CF5);
    PushU16(head, 0x0003);
    PushU16(head, 1000);
    for (int k = 0; k < 4; ++k) PushU32(head, 0);
    PushI16(head, 0); PushI16(head, -200); PushI16(head, 1000); PushI16(head, 800);
    PushU16(head, 0);
    PushU16(head, 8);
    PushI16(head, 2);
    PushI16(head, 1);
    PushI16(head, 0);

    std::vector<uint8_t> hhea;
    PushU32(hhea, 0x00010000);
    PushI16(hhea, 800); PushI16(hhea, -200); PushI16(hhea, 0);
    PushU16(hhea, 1000);
    PushI16(hhea, 0); PushI16(hhea, 0); PushI16(hhea, 950);
    PushI16(hhea, 1); PushI16(hhea, 0); PushI16(hhea, 0);
    for (int k = 0; k < 4; ++k) PushI16(hhea, 0);
    PushI16(hhea, 0);
    PushU16(hhea, numGlyphs);

    std::vector<uint8_t> maxp;
    PushU32(maxp, 0x00010000);
    PushU16(maxp, numGlyphs);
    PushU16(maxp, 4); PushU16(maxp, 1); PushU16(maxp, 0); PushU16(maxp, 0);
    PushU16(maxp, 2);
    for (int k = 0; k < 8; ++k) PushU16(maxp, 0);

    std::vector<uint8_t> os2;
    PushU16(os2, 1);
    PushI16(os2, 1000);
    PushU16(os2, 400); PushU16(os2, 5); PushU16(os2, 0);
    PushI16(os2, 650); PushI16(os2, 600); PushI16(os2, 0); PushI16(os2, 75);
    PushI16(os2, 650); PushI16(os2, 600); PushI16(os2, 0); PushI16(os2, 350);
    PushI16(os2, 50); PushI16(os2, 300); PushI16(os2, 0);
    for (int k = 0; k < 10; ++k) os2.push_back(0);
    PushU32(os2, 0); PushU32(os2, 1u << 27); PushU32(os2, 0); PushU32(os2, 0);
    os2.push_back('R'); os2.push_back('T'); os2.push_back('R'); os2.push_back('M');
    PushU16(os2, 0x0040);
    PushU16(os2, cps.empty() ? 0x20 : cps.front());
    PushU16(os2, cps.empty() ? 0x20 : cps.back());
    PushI16(os2, 800); PushI16(os2, -200); PushI16(os2, 0);
    PushU16(os2, 800); PushU16(os2, 200);
    PushU32(os2, 0x00040001u); PushU32(os2, 0);

    std::vector<uint8_t> post;
    PushU32(post, 0x00030000);
    for (int k = 0; k < 7; ++k) PushU32(post, 0);

    std::map<std::string, std::vector<uint8_t> > tables;
    tables["OS/2"] = os2;
    tables["cmap"] = cmap;
    tables["glyf"] = glyf;
    tables["head"] = head;
    tables["hhea"] = hhea;
    tables["hmtx"] = hmtx;
    tables["loca"] = loca;
    tables["maxp"] = maxp;
    tables["name"] = nameTable;
    tables["post"] = post;

    const uint16_t numTables = static_cast<uint16_t>(tables.size());
    uint16_t tPow = 1, tSel = 0;
    while (tPow * 2 <= numTables) { tPow *= 2; ++tSel; }
    std::vector<uint8_t> out;
    PushU32(out, 0x00010000);
    PushU16(out, numTables);
    PushU16(out, static_cast<uint16_t>(tPow * 16));
    PushU16(out, tSel);
    PushU16(out, static_cast<uint16_t>(numTables * 16 - tPow * 16));

    uint32_t dataOffset = static_cast<uint32_t>(12 + 16 * numTables);
    std::size_t headOffset = 0;
    for (std::map<std::string, std::vector<uint8_t> >::const_iterator it = tables.begin();
         it != tables.end(); ++it) {
        for (int k = 0; k < 4; ++k) out.push_back(static_cast<uint8_t>(it->first[k]));
        PushU32(out, SfntChecksum(it->second));
        PushU32(out, dataOffset);
        PushU32(out, static_cast<uint32_t>(it->second.size()));
        if (it->first == "head") headOffset = dataOffset;
        dataOffset += static_cast<uint32_t>((it->second.size() + 3u) & ~std::size_t(3u));
    }
    for (std::map<std::string, std::vector<uint8_t> >::const_iterator it = tables.begin();
         it != tables.end(); ++it) {
        out.insert(out.end(), it->second.begin(), it->second.end());
        while (out.size() % 4 != 0) out.push_back(0);
    }
    const uint32_t adjust = 0xB1B0AFBAu - SfntChecksum(out);
    WriteU32At(out, headOffset + 8, adjust);

    std::ofstream ofs(path.c_str(), std::ios::binary);
    if (!ofs.good()) return false;
    ofs.write(reinterpret_cast<const char *>(&out[0]), static_cast<std::streamsize>(out.size()));
    return ofs.good();
}

bool TestGlyphProvided(TTF_Font *font, uint32_t cp) {
#if defined(SDL_TTF_VERSION_ATLEAST)
#if SDL_TTF_VERSION_ATLEAST(2, 0, 18)
    return TTF_GlyphIsProvided32(font, static_cast<Uint32>(cp)) != 0;
#else
    return TTF_GlyphIsProvided(font, static_cast<Uint16>(cp)) != 0;
#endif
#else
    return TTF_GlyphIsProvided(font, static_cast<Uint16>(cp)) != 0;
#endif
}

void VerifyAnomalyStringsLayoutNoOverlap(FontInfo &fi, const char * const *strings, std::size_t count) {
    TTF_Font *primary = static_cast<TTF_Font *>(fi.ttf_font[0]);
    assert(primary != NULL);
    for (std::size_t s = 0; s < count; ++s) {
        const std::vector<uint16_t> cps = DecodeUtf8Bmp(strings[s]);
        fi.clear();
        int prev_right = 0;
        for (std::size_t i = 0; i < cps.size(); ++i) {
            const uint16_t cp = cps[i];
            TTF_Font *active = primary;
            if (!TestGlyphProvided(active, cp)) {
                assert(fi.ensureFallbackFont() && fi.ttf_fallback[0] != NULL);
                active = static_cast<TTF_Font *>(fi.ttf_fallback[0]);
            }
            assert(TestGlyphProvided(active, cp));
            int minx = 0, maxx = 0, miny = 0, maxy = 0, advanced = 0;
            const int rc = TTF_GlyphMetrics(active, cp, &minx, &maxx, &miny, &maxy, &advanced);
            assert(rc == 0);
            const int scaled_w = FontInfo::calcScaledGlyphWidth(minx, maxx, advanced);
            const int logical_w = FontInfo::scaleGlyphWidthToLogical(scaled_w, 1, 1);
            assert(logical_w > 0);
            int hankaku = 0, step_px = 0;
            fi.computeCharAdvance(cp, cp <= 0x7E, logical_w, hankaku, step_px);
            const int draw_x = fi.x(false);
            assert(draw_x >= prev_right);
            prev_right = draw_x + logical_w;
            fi.advanceChar(hankaku, step_px);
        }
        int start_xy[2] = {0, 0};
        int start_off[2] = {0, 0};
        SDL_Rect area = fi.calcUpdatedArea(start_xy, 1, 1, start_off);
        assert(area.x == 0);
        assert(area.w >= prev_right);
    }
}

void TestRealSdlTtfScCoverageProbe(const char *external_cjk_font_path) {
    assert(TTF_Init() == 0);

    static const uint32_t kProbe[24] = {
        0x8FD9, 0x4EEC, 0x8BF4, 0x6CA1,
        0x5BF9, 0x8BA9, 0x8FD8, 0x8FDB,
        0x7ED9, 0x8FC7, 0x4F1A, 0x6765,
        0x7740, 0x91CC, 0x4E48, 0x4E3A,
        0x79CD, 0x6837, 0x70B9, 0x5934,
        0x9CB7, 0x908B, 0x9062, 0x9AA4,
    };
    const char * const kAnomalies[] = {
        "鲷鱼烧",
        "邋遢",
        "【Retrom外置简中】ONScripter-Yuri 实时文本钩子",
        "『你从以前起就有一位未婚妻。』",
        "「…欢迎光临星象馆」",
    };

    const char *tmp_env = std::getenv("TMPDIR");
    const std::string tmp_dir = (tmp_env && *tmp_env) ? std::string(tmp_env) : std::string("/tmp");
    const std::string full_sc_path = tmp_dir + "/ons_test_full_sc_game.ttf";
    const std::string subset_sc_path = tmp_dir + "/ons_test_subset_sc_game.ttf";
    const std::string jp_only_path = tmp_dir + "/ons_test_ascii_jp_game.ttf";
    const std::string synth_cjk_path = tmp_dir + "/ons_test_synth_cjk_fallback.ttf";
    const std::string missing_path = tmp_dir + "/ons_test_nonexistent_font.ttf";
    std::remove(missing_path.c_str());

    // Build synthetic full-SC game font (all 24 probe chars + all anomaly chars + ASCII,
    // deliberately omitting rare U+9F99 '龙' to verify cjk fallback resolution).
    std::vector<uint16_t> full_sc_cps;
    for (int i = 0; i < 24; ++i) full_sc_cps.push_back(static_cast<uint16_t>(kProbe[i]));
    for (uint16_t cp = 0x20; cp <= 0x7E; ++cp) full_sc_cps.push_back(cp);
    for (std::size_t s = 0; s < sizeof(kAnomalies) / sizeof(kAnomalies[0]); ++s) {
        std::vector<uint16_t> dec = DecodeUtf8Bmp(kAnomalies[s]);
        full_sc_cps.insert(full_sc_cps.end(), dec.begin(), dec.end());
    }
    assert(WriteSyntheticTtf(full_sc_path, "OnsFullSCGame", full_sc_cps));

    // Build synthetic subsetted SC TTF: 20 common SC chars + '鱼烧' + '骤',
    // explicitly MISSING '鲷' (U+9CB7), '邋' (U+908B), '遢' (U+9062).
    std::vector<uint16_t> subset_cps;
    for (int i = 0; i < 20; ++i) subset_cps.push_back(static_cast<uint16_t>(kProbe[i]));
    subset_cps.push_back(0x9AA4); // 骤
    for (uint16_t cp = 0x20; cp <= 0x7E; ++cp) subset_cps.push_back(cp);
    {
        std::vector<uint16_t> extra = DecodeUtf8Bmp("鱼烧未婚妻。");
        subset_cps.insert(subset_cps.end(), extra.begin(), extra.end());
    }
    assert(WriteSyntheticTtf(subset_sc_path, "OnsSubsetSCGame", subset_cps));

    // Build synthetic ASCII + JP-only TTF.
    std::vector<uint16_t> jp_cps;
    for (uint16_t cp = 0x20; cp <= 0x7E; ++cp) jp_cps.push_back(cp);
    {
        std::vector<uint16_t> extra = DecodeUtf8Bmp("日本語ひらがなカタカナ未婚妻");
        jp_cps.insert(jp_cps.end(), extra.begin(), extra.end());
    }
    assert(WriteSyntheticTtf(jp_only_path, "OnsAsciiJpGame", jp_cps));

    // Determine CJK fallback font path: use real NotoSansSC-Regular.otf when provided,
    // otherwise synthesize a full-SC fallback font that also includes U+9F99 ('龙').
    std::string cjk_path;
    bool created_synth_cjk = false;
    if (external_cjk_font_path && *external_cjk_font_path) {
        cjk_path = external_cjk_font_path;
    } else {
        std::vector<uint16_t> cjk_cps = full_sc_cps;
        cjk_cps.push_back(0x9F99); // 龙
        assert(WriteSyntheticTtf(synth_cjk_path, "OnsSynthNotoSC", cjk_cps));
        cjk_path = synth_cjk_path;
        created_synth_cjk = true;
    }

    // Obtain baseline FontContainer TTF_Font* handles for pointer identity assertions.
    FontInfo::cjk_font_path = cjk_path;
    FontInfo::cjk_font_priority = false;

    FontInfo ref_cjk = MakeHorizontalFont(25, 26, 28, 40, 4);
    assert(ref_cjk.openFont(const_cast<char *>(cjk_path.c_str()), 1, 1) != NULL);
    void *expected_cjk_font = ref_cjk.ttf_font[0];
    assert(expected_cjk_font != NULL);

    FontInfo ref_full = MakeHorizontalFont(25, 26, 28, 40, 4);
    assert(ref_full.openFont(const_cast<char *>(full_sc_path.c_str()), 1, 1) != NULL);
    void *expected_full_font = ref_full.ttf_font[0];
    assert(expected_full_font != NULL && expected_full_font != expected_cjk_font);

    FontInfo ref_subset = MakeHorizontalFont(25, 26, 28, 40, 4);
    assert(ref_subset.openFont(const_cast<char *>(subset_sc_path.c_str()), 1, 1) != NULL);
    void *expected_subset_font = ref_subset.ttf_font[0];
    assert(expected_subset_font != NULL && expected_subset_font != expected_cjk_font);
    // Confirm subsetted font has 鱼烧 but lacks 鲷/邋/遢.
    assert(TestGlyphProvided(static_cast<TTF_Font *>(expected_subset_font), 0x9C7C)); // 鱼
    assert(TestGlyphProvided(static_cast<TTF_Font *>(expected_subset_font), 0x70E7)); // 烧
    assert(!TestGlyphProvided(static_cast<TTF_Font *>(expected_subset_font), 0x9CB7)); // 鲷
    assert(!TestGlyphProvided(static_cast<TTF_Font *>(expected_subset_font), 0x908B)); // 邋
    assert(!TestGlyphProvided(static_cast<TTF_Font *>(expected_subset_font), 0x9062)); // 遢

    // (a) Full-SC game font preserved under cjk_font_priority=true.
    FontInfo::cjk_font_priority = true;
    FontInfo full_fi = MakeHorizontalFont(25, 26, 28, 40, 4);
    assert(full_fi.openFont(const_cast<char *>(full_sc_path.c_str()), 1, 1) != NULL);
    assert(full_fi.ttf_font[0] == expected_full_font);
    assert(full_fi.fallback_font_path == cjk_path);
    assert(full_fi.ttf_fallback[0] == expected_cjk_font);
    // Rare glyph U+9F99 ('龙') absent from game font resolves through cjk fallback.
    assert(!TestGlyphProvided(static_cast<TTF_Font *>(full_fi.ttf_font[0]), 0x9F99));
    assert(TestGlyphProvided(static_cast<TTF_Font *>(full_fi.ttf_fallback[0]), 0x9F99));
    VerifyAnomalyStringsLayoutNoOverlap(full_fi, kAnomalies, sizeof(kAnomalies) / sizeof(kAnomalies[0]));

    // Repeated openFont hits cached FontContainer probe decision cleanly.
    FontInfo full_fi_cached = MakeHorizontalFont(25, 26, 28, 40, 4);
    assert(full_fi_cached.openFont(const_cast<char *>(full_sc_path.c_str()), 1, 1) != NULL);
    assert(full_fi_cached.ttf_font[0] == expected_full_font);
    assert(full_fi_cached.ttf_fallback[0] == expected_cjk_font);

    // (b) Synthetic subsetted SC TTF rejected under cjk_font_priority=true -> switches to cjk_font_path.
    FontInfo subset_fi = MakeHorizontalFont(25, 26, 28, 40, 4);
    assert(subset_fi.openFont(const_cast<char *>(subset_sc_path.c_str()), 1, 1) != NULL);
    assert(subset_fi.ttf_font[0] == expected_cjk_font);
    assert(subset_fi.fallback_font_path == subset_sc_path);
    // '鲷鱼烧' renders with non-zero glyphs from cjk_font_path!
    assert(TestGlyphProvided(static_cast<TTF_Font *>(subset_fi.ttf_font[0]), 0x9CB7)); // 鲷
    assert(TestGlyphProvided(static_cast<TTF_Font *>(subset_fi.ttf_font[0]), 0x9C7C)); // 鱼
    assert(TestGlyphProvided(static_cast<TTF_Font *>(subset_fi.ttf_font[0]), 0x70E7)); // 烧
    VerifyAnomalyStringsLayoutNoOverlap(subset_fi, kAnomalies, sizeof(kAnomalies) / sizeof(kAnomalies[0]));

    // (c) Synthetic ASCII/JP-only TTF rejected under cjk_font_priority=true -> switches to cjk_font_path.
    FontInfo jp_fi = MakeHorizontalFont(25, 26, 28, 40, 4);
    assert(jp_fi.openFont(const_cast<char *>(jp_only_path.c_str()), 1, 1) != NULL);
    assert(jp_fi.ttf_font[0] == expected_cjk_font);
    assert(jp_fi.fallback_font_path == jp_only_path);
    VerifyAnomalyStringsLayoutNoOverlap(jp_fi, kAnomalies, sizeof(kAnomalies) / sizeof(kAnomalies[0]));

    // Missing requested font file under cjk_font_priority=true still switches to cjk_font_path.
    FontInfo missing_fi = MakeHorizontalFont(25, 26, 28, 40, 4);
    assert(missing_fi.openFont(const_cast<char *>(missing_path.c_str()), 1, 1) != NULL);
    assert(missing_fi.ttf_font[0] == expected_cjk_font);

    // Empty requested path or requested_path == cjk_font_path opens cjk_font_path directly.
    FontInfo empty_fi = MakeHorizontalFont(25, 26, 28, 40, 4);
    assert(empty_fi.openFont(NULL, 1, 1) != NULL);
    assert(empty_fi.ttf_font[0] == expected_cjk_font);

    FontInfo::cjk_font_priority = false;
    std::remove(full_sc_path.c_str());
    std::remove(subset_sc_path.c_str());
    std::remove(jp_only_path.c_str());
    if (created_synth_cjk) std::remove(synth_cjk_path.c_str());

    std::printf("Real libSDL2_ttf SC coverage probe tests passed (cjk=%s)!\n", cjk_path.c_str());
    TTF_Quit();
}

#endif // __ONS_TEST_STUB_SDL_TTF_H__

} // namespace

int main(int argc, char **argv) {
    TestScaledGlyphWidthAndLogicalConversion();
    TestClassificationAndAdvanceCalculation();
    TestAdvanceCharOddPitchZeroDriftAndSetXY();
    TestWrappingEndOfLineAndOverflow();
    TestCalcUpdatedAreaProportionalAndMultiLine();
    TestInitRubyPreservesLineOffset();
    TestTateModePreservesVerticalGrid();
    TestMixedSentenceZeroOverlap();
#ifndef __ONS_TEST_STUB_SDL_TTF_H__
    TestRealSdlTtfScCoverageProbe(argc > 1 ? argv[1] : NULL);
#else
    (void)argc;
    (void)argv;
#endif
    std::printf("All FontInfo proportional layout C++11 unit tests passed!\n");
    return 0;
}

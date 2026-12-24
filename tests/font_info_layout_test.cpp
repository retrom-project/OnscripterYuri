/* -*- C++ -*-
 *
 *  font_info_layout_test.cpp - Host C++11 unit tests for FontInfo proportional
 *  character advance, line wrapping, dirty rect / updated area, ruby, and
 *  TATE_MODE preservation.
 */

#include "FontInfo.h"

#include <cassert>
#include <cstdio>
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

} // namespace

int main() {
    TestScaledGlyphWidthAndLogicalConversion();
    TestClassificationAndAdvanceCalculation();
    TestAdvanceCharOddPitchZeroDriftAndSetXY();
    TestWrappingEndOfLineAndOverflow();
    TestCalcUpdatedAreaProportionalAndMultiLine();
    TestInitRubyPreservesLineOffset();
    TestTateModePreservesVerticalGrid();
    TestMixedSentenceZeroOverlap();
    std::printf("All FontInfo proportional layout C++11 unit tests passed!\n");
    return 0;
}

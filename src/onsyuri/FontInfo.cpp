/* -*- C++ -*-
 * 
 *  FontInfo.cpp - Font information storage class of ONScripter
 *
 *  Copyright (c) 2001-2013 Ogapee. All rights reserved.
 *            (c) 2014 jh10001 <jh10001@live.cn>
 *
 *  ogapee@aqua.dti2.ne.jp
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "FontInfo.h"
#include "Utils.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(ANDROID)
#include "SDL.h"
#include "SDL_ttf.h"
#else
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#endif

#if defined(PSP)
#include <string.h>
#include <stdlib.h>
extern int psp_power_resume_number;
#endif

static constexpr uint32_t kScCoverageProbe[] = {
    0x8FD9, /* 这 */ 0x4EEC, /* 们 */ 0x8BF4, /* 说 */ 0x6CA1, /* 没 */
    0x5BF9, /* 对 */ 0x8BA9, /* 让 */ 0x8FD8, /* 还 */ 0x8FDB, /* 进 */
    0x7ED9, /* 给 */ 0x8FC7, /* 过 */ 0x4F1A, /* 会 */ 0x6765, /* 来 */
    0x7740, /* 着 */ 0x91CC, /* 里 */ 0x4E48, /* 么 */ 0x4E3A, /* 为 */
    0x79CD, /* 种 */ 0x6837, /* 样 */ 0x70B9, /* 点 */ 0x5934, /* 头 */
    0x9CB7, /* 鲷 */ 0x908B, /* 邋 */ 0x9062, /* 遢 */ 0x9AA4, /* 骤 */
};

static bool fontGlyphIsProvided(TTF_Font *font, uint32_t cp)
{
    if (!font) return false;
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

static struct FontContainer{
    FontContainer *next;
    int size;
    std::string path;
    TTF_Font *font[2];
    bool sc_coverage_probed;
    bool sc_coverage_ok;
#if defined(PSP)
    SDL_RWops *rw_ops;
    int power_resume_number;
    char name[256];
#endif

    FontContainer(){
        size = 0;
        next = NULL;
        font[0] = font[1] = NULL;
        sc_coverage_probed = false;
        sc_coverage_ok = false;
#if defined(PSP)
        rw_ops = NULL;
        power_resume_number = 0;
#endif
    };
} root_font_container;

static bool fontContainerCoversSimplifiedChinese(FontContainer *fc)
{
    if (!fc || !fc->font[0]) return false;
    if (fc->sc_coverage_probed) return fc->sc_coverage_ok;
    bool ok = true;
    for (size_t i = 0; i < sizeof(kScCoverageProbe) / sizeof(kScCoverageProbe[0]); ++i) {
        if (!fontGlyphIsProvided(fc->font[0], kScCoverageProbe[i])) {
            ok = false;
            break;
        }
    }
    fc->sc_coverage_ok = ok;
    fc->sc_coverage_probed = true;
    return ok;
}

char *FontInfo::cache_font_file = NULL;
void *FontInfo::font_cache = NULL;
int FontInfo::font_cache_size = 0;
std::string FontInfo::cjk_font_path;
bool FontInfo::cjk_font_priority = false;

static FontContainer *openOrGetFontContainer(const std::string &font_path_str, int font_size)
{
    if (font_size <= 0 || font_path_str.empty()) return NULL;
    const char *font_file = font_path_str.c_str();
    FontContainer *fc = &root_font_container;
    while (fc->next) {
        if (fc->next->size == font_size && fc->next->path == font_path_str) break;
        fc = fc->next;
    }
    if (!fc->next) {
        SDL_RWops *rwops = NULL;
        bool useFile = (FontInfo::cache_font_file == NULL || strcmp(FontInfo::cache_font_file, font_file) != 0);
        if (useFile) {
#if defined(ANDROID) || defined(WEB)
            FILE *fp = fopen(font_file, "rb");
            if (fp) rwops = SDL_RWFromFP(fp, SDL_TRUE);
            // utils::printInfo("## onsyuri FontInfo::openFont %s, fp=%p, rwops=%p\n", font_file, fp, rwops);
#else
            rwops = SDL_RWFromFile(font_file, "rb");
            // utils::printInfo("## onsyuri FontInfo::openFont %s, useFile=%d, rwops=%p\n", font_file, useFile, rwops);
#endif
        } else {
            rwops = SDL_RWFromConstMem(FontInfo::font_cache, FontInfo::font_cache_size);
        }
        if (rwops == NULL) return NULL;

        FontContainer *node = new FontContainer();
        node->size = font_size;
        node->path = font_path_str;
#if defined(PSP)
        SDL_RWclose(rwops);
        node->rw_ops = SDL_RWFromFile(font_file, "r");
        node->font[0] = TTF_OpenFontRW(node->rw_ops, SDL_TRUE, font_size);
#if (SDL_TTF_MAJOR_VERSION>=2) && (SDL_TTF_MINOR_VERSION>=0) && (SDL_TTF_PATCHLEVEL>=10)
        node->font[1] = TTF_OpenFontRW(node->rw_ops, SDL_TRUE, font_size);
        if (node->font[1]) TTF_SetFontOutline(node->font[1], 1);
#endif
        node->power_resume_number = psp_power_resume_number;
        strcpy(node->name, font_file);
#else
        if (useFile) node->font[0] = TTF_OpenFontRW(rwops, SDL_TRUE, font_size);
        else {
            SDL_RWclose(rwops);
            node->font[0] = TTF_OpenFontRW(SDL_RWFromConstMem(FontInfo::font_cache, FontInfo::font_cache_size), 1, font_size);
        }
        FILE *outline_fp = useFile ? fopen(font_file, "rb") : NULL;
        SDL_RWops *outline_rw = outline_fp ? SDL_RWFromFP(outline_fp, SDL_TRUE) : NULL;
        if (useFile) node->font[1] = outline_rw ? TTF_OpenFontRW(outline_rw, SDL_TRUE, font_size) : NULL;
        else node->font[1] = TTF_OpenFontRW(SDL_RWFromConstMem(FontInfo::font_cache, FontInfo::font_cache_size), 1, font_size);

        if (node->font[1] == nullptr) {
            utils::printError("Open font failed: %s\n", TTF_GetError());
        } else {
            TTF_SetFontOutline(node->font[1], 1);
        }
#endif
        if (!node->font[0]) {
            if (node->font[1]) TTF_CloseFont(node->font[1]);
            delete node;
            return NULL;
        }
        fc->next = node;
    }
#if defined(PSP)
    else if (fc->next->power_resume_number != psp_power_resume_number) {
        FILE *fp = fopen(fc->next->name, "r");
        fc->next->rw_ops->hidden.stdio.fp = fp;
        fc->next->power_resume_number = psp_power_resume_number;
    }
#endif
    return fc->next;
}

FontInfo::FontInfo()
{
    ttf_font[0] = ttf_font[1] = NULL;
    ttf_fallback[0] = ttf_fallback[1] = NULL;
    fallback_font_size = 0;
    fallback_attempted = false;

    color[0]        = color[1]        = color[2]        = 0xff;
    on_color[0]     = on_color[1]     = on_color[2]     = 0xff;
    off_color[0]    = off_color[1]    = off_color[2]    = 0xaa;
    nofile_color[0] = 0x55;
    nofile_color[1] = 0x55;
    nofile_color[2] = 0x99;
    rubyon_flag = false;

    reset();
}

void FontInfo::invalidateFont()
{
    ttf_font[0] = ttf_font[1] = NULL;
    ttf_fallback[0] = ttf_fallback[1] = NULL;
    fallback_font_path.clear();
    fallback_font_size = 0;
    fallback_attempted = false;
}

void FontInfo::reset()
{
    font_path.clear();
    invalidateFont();
    tateyoko_mode = YOKO_MODE;
    clear();

    is_bold = true;
    is_shadow = true;
    is_transparent = true;
    is_newline_accepted = false;
}

bool FontInfo::ensureFallbackFont()
{
    if (ttf_fallback[0] != NULL) return true;
    if (fallback_attempted || fallback_font_path.empty() || fallback_font_size <= 0) {
        return false;
    }
    fallback_attempted = true;
    FontContainer *fc = openOrGetFontContainer(fallback_font_path, fallback_font_size);
    if (!fc || !fc->font[0]) return false;
    ttf_fallback[0] = (void*)fc->font[0];
    ttf_fallback[1] = (void*)fc->font[1];
    return true;
}

void *FontInfo::openFont( char *font_file, int ratio1, int ratio2 )
{
    std::string requested_path = !font_path.empty()
        ? font_path
        : (font_file ? std::string(font_file) : std::string());

    int font_size;
    if ( font_size_xy[0] < font_size_xy[1] )
        font_size = font_size_xy[0];
    else
        font_size = font_size_xy[1];

    font_size = font_size * ratio1 / ratio2;
    invalidateFont();
    if (font_size <= 0) return NULL;
    fallback_font_size = font_size;

    FontContainer *requested_fc = NULL;
    if (cjk_font_priority && !cjk_font_path.empty()) {
        if (!requested_path.empty() && requested_path != cjk_font_path) {
            requested_fc = openOrGetFontContainer(requested_path, font_size);
            if (requested_fc && requested_fc->font[0] &&
                fontContainerCoversSimplifiedChinese(requested_fc)) {
                ttf_font[0] = (void*)requested_fc->font[0];
                ttf_font[1] = (void*)requested_fc->font[1];
                fallback_font_path = cjk_font_path;
                ensureFallbackFont();
                return requested_fc->font;
            }
        }

        FontContainer *cjk_fc = openOrGetFontContainer(cjk_font_path, font_size);
        if (cjk_fc && cjk_fc->font[0]) {
            ttf_font[0] = (void*)cjk_fc->font[0];
            ttf_font[1] = (void*)cjk_fc->font[1];
            if (!requested_path.empty() && requested_path != cjk_font_path) {
                fallback_font_path = requested_path;
            }
            return cjk_fc->font;
        }
    }

    if (!requested_path.empty()) {
        FontContainer *primary_fc = requested_fc
            ? requested_fc
            : openOrGetFontContainer(requested_path, font_size);
        if (primary_fc && primary_fc->font[0]) {
            ttf_font[0] = (void*)primary_fc->font[0];
            ttf_font[1] = (void*)primary_fc->font[1];
            if (!cjk_font_path.empty() && cjk_font_path != requested_path) {
                fallback_font_path = cjk_font_path;
                ensureFallbackFont();
            }
            return primary_fc->font;
        }
    }

    if (!cjk_font_priority && !cjk_font_path.empty() && cjk_font_path != requested_path) {
        FontContainer *cjk_fc = openOrGetFontContainer(cjk_font_path, font_size);
        if (cjk_fc && cjk_fc->font[0]) {
            ttf_font[0] = (void*)cjk_fc->font[0];
            ttf_font[1] = (void*)cjk_fc->font[1];
            return cjk_fc->font;
        }
    }

    return NULL;
}

void FontInfo::setTateyokoMode( int tateyoko_mode )
{
    this->tateyoko_mode = tateyoko_mode;
    clear();
}

int FontInfo::getTateyokoMode()
{
    return tateyoko_mode;
}

int FontInfo::getRemainingLine()
{
    if (tateyoko_mode == YOKO_MODE)
        return num_xy[1] - xy[1]/2;
    else
        return num_xy[1] - num_xy[0] + xy[0]/2 + 1;
}

int FontInfo::x(bool use_ruby_offset)
{
    int x = xy[0]*pitch_xy[0]/2 + top_xy[0] + line_offset_xy[0];
    if (use_ruby_offset && rubyon_flag && tateyoko_mode == TATE_MODE) 
        x += font_size_xy[0] - pitch_xy[0];
    return x;
}

int FontInfo::y(bool use_ruby_offset)
{
    int y = xy[1]*pitch_xy[1]/2 + top_xy[1] + line_offset_xy[1];
    if (use_ruby_offset && rubyon_flag && tateyoko_mode == YOKO_MODE) 
        y += pitch_xy[1] - font_size_xy[1];
    return y;
}

void FontInfo::setXY( int x, int y )
{
    if ( x != -1 ){
        xy[0] = x*2;
        line_offset_xy[0] = 0;
    }
    if ( y != -1 ){
        xy[1] = y*2;
        line_offset_xy[1] = 0;
    }
}

void FontInfo::clear()
{
    if (tateyoko_mode == YOKO_MODE)
        setXY(0, 0);
    else
        setXY(num_xy[0]-1, 0);
    line_offset_xy[0] = line_offset_xy[1] = 0;
}

void FontInfo::newLine()
{
    if (tateyoko_mode == YOKO_MODE){
        xy[0] = 0;
        xy[1] += 2;
    }
    else{
        xy[0] -= 2;
        xy[1] = 0;
    }
    line_offset_xy[0] = line_offset_xy[1] = 0;
}

void FontInfo::setLineArea(int num)
{
    num_xy[tateyoko_mode] = num;
    num_xy[1-tateyoko_mode] = 1;
}

bool FontInfo::isEndOfLine(int margin)
{
    const int axis = tateyoko_mode;
    if (pitch_xy[axis] <= 0) {
        return xy[axis] + margin >= num_xy[axis]*2;
    }
    const int limit = num_xy[axis] * pitch_xy[axis];
    const int pos = (xy[axis] + margin) * pitch_xy[axis] / 2 + line_offset_xy[axis];
    return pos >= limit;
}

bool FontInfo::willOverflowLine(int advance_px)
{
    const int axis = tateyoko_mode;
    if (pitch_xy[axis] <= 0 || num_xy[axis] <= 0) return false;
    const int limit = num_xy[axis] * pitch_xy[axis];
    const int cur_px = xy[axis] * pitch_xy[axis] / 2 + line_offset_xy[axis];
    if (cur_px >= limit) return true;
    if (xy[axis] == 0 && line_offset_xy[axis] <= 0) return false;
    return (advance_px > 0) && (cur_px + advance_px > limit);
}

bool FontInfo::isLineEmpty()
{
    if (xy[tateyoko_mode] == 0) return true;

    return false;
}

void FontInfo::advanceCharInHankaku(int offset)
{
    xy[tateyoko_mode] += offset;
}

void FontInfo::advanceChar(int hankaku_step, int target_step_px)
{
    const int axis = tateyoko_mode;
    const int prev_grid = xy[axis] * pitch_xy[axis] / 2;
    xy[axis] += hankaku_step;
    const int next_grid = xy[axis] * pitch_xy[axis] / 2;
    const int grid_step = next_grid - prev_grid;
    line_offset_xy[axis] += (target_step_px - grid_step);
}

int FontInfo::calcScaledGlyphWidth(int minx, int maxx, int advanced)
{
    const int minx_neg = (minx < 0) ? minx : 0;
    const int bbox_w = maxx - minx_neg;
    const int glyph_w = (advanced > bbox_w) ? advanced : bbox_w;
    return (glyph_w > 0) ? glyph_w : 0;
}

int FontInfo::scaleGlyphWidthToLogical(int glyph_w_scaled, int ratio1, int ratio2)
{
    if (glyph_w_scaled <= 0 || ratio1 <= 0 || ratio2 <= 0) return 0;
    return (glyph_w_scaled * ratio2 + ratio1 - 1) / ratio1;
}

void FontInfo::computeCharAdvance(unsigned short unicode,
                                  bool is_single_byte,
                                  int logical_glyph_w,
                                  int &hankaku_step,
                                  int &target_step_px) const
{
    const int axis = tateyoko_mode;
    if (axis == TATE_MODE) {
        // Preserve existing vertical layout advancement in TATE_MODE.
        hankaku_step = is_single_byte ? 1 : 2;
        const int prev_grid = xy[axis] * pitch_xy[axis] / 2;
        const int next_grid = (xy[axis] + hankaku_step) * pitch_xy[axis] / 2;
        target_step_px = next_grid - prev_grid;
        return;
    }

    int em_size = font_size_xy[0];
    if (font_size_xy[1] > 0 && (em_size <= 0 || font_size_xy[1] < em_size)) {
        em_size = font_size_xy[1];
    }

    const bool is_ascii = is_single_byte || (unicode >= 0x0020 && unicode <= 0x007E);
    const bool is_halfwidth_kana = (unicode >= 0xFF61 && unicode <= 0xFF9F);
    const bool is_narrow_script =
        (unicode < 0x1100) && (logical_glyph_w > 0) && (logical_glyph_w < em_size);

    if (is_ascii || is_halfwidth_kana || is_narrow_script) {
        hankaku_step = 1;
        if (logical_glyph_w > 0) {
            const int char_spacing = pitch_xy[0] - font_size_xy[0];
            const int half_spacing = (char_spacing > 0) ? ((char_spacing + 1) / 2) : 0;
            target_step_px = logical_glyph_w + half_spacing;
            if (target_step_px < 1) target_step_px = 1;
        } else {
            const int fallback = pitch_xy[0] / 2;
            target_step_px = (fallback > 0) ? fallback : 1;
        }
        return;
    }

    // Full-width classification: CJK ideographs, Kana, Hangul, CJK/fullwidth
    // punctuation (U+3000.., U+FF01..U+FF60, U+FFE0..U+FFE6), and full-em symbols.
    hankaku_step = 2;
    if (pitch_xy[0] >= font_size_xy[0] && logical_glyph_w > pitch_xy[0]) {
        target_step_px = logical_glyph_w;
    } else {
        target_step_px = pitch_xy[0];
    }
}

void FontInfo::addLineOffset(int offset)
{
    line_offset_xy[tateyoko_mode] += offset;
}

SDL_Rect FontInfo::calcUpdatedArea(int start_xy[2], int ratio1, int ratio2, const int start_offset_xy[2])
{
    (void)ratio1;
    (void)ratio2;
    const int start_ox = start_offset_xy ? start_offset_xy[0] : 0;
    const int start_oy = start_offset_xy ? start_offset_xy[1] : 0;
    SDL_Rect rect;
    
    if (tateyoko_mode == YOKO_MODE){
        if (start_xy[1] == xy[1]){
            const int start_x = top_xy[0] + pitch_xy[0]*start_xy[0]/2 + start_ox;
            const int end_x = top_xy[0] + pitch_xy[0]*xy[0]/2 + line_offset_xy[0];
            rect.x = start_x;
            rect.w = end_x - start_x + 1;
            if (rect.w < 0) rect.w = 0;
        }
        else{
            rect.x = top_xy[0];
            const int end_w = pitch_xy[0]*xy[0]/2 + line_offset_xy[0] + 1;
            const int line_w = pitch_xy[0]*num_xy[0];
            rect.w = (end_w > line_w) ? end_w : line_w;
        }
        rect.y = top_xy[1] + start_xy[1]*pitch_xy[1]/2 + start_oy;
        rect.h = font_size_xy[1] + pitch_xy[1]*(xy[1]-start_xy[1])/2 + (line_offset_xy[1] - start_oy);
        if (rubyon_flag) rect.h += pitch_xy[1] - font_size_xy[1];
    }
    else{
        rect.x = top_xy[0] + pitch_xy[0]*xy[0]/2 + line_offset_xy[0];
        rect.w = font_size_xy[0] + pitch_xy[0]*(start_xy[0]-xy[0])/2 + (start_ox - line_offset_xy[0]);
        if (rubyon_flag) rect.w += font_size_xy[0]-pitch_xy[0];
        if (start_xy[0] == xy[0]){
            const int start_y = top_xy[1] + pitch_xy[1]*start_xy[1]/2 + start_oy;
            const int end_y = top_xy[1] + pitch_xy[1]*xy[1]/2 + line_offset_xy[1];
            rect.y = start_y;
            rect.h = end_y - start_y + 1;
            if (rect.h < 0) rect.h = 0;
        }
        else{
            rect.y = top_xy[1];
            const int end_h = pitch_xy[1]*xy[1]/2 + line_offset_xy[1] + 1;
            const int line_h = pitch_xy[1]*num_xy[1];
            rect.h = (end_h > line_h) ? end_h : line_h;
        }
        num_xy[0] = (xy[0]-start_xy[0])/2+1;
    }

    return rect;
}

void FontInfo::addShadeArea(SDL_Rect &rect, int dx, int dy, int dw, int dh)
{
    rect.x += dx;
    rect.y += dy;
    rect.w += dw;
    rect.h += dh;
}

int FontInfo::initRuby(FontInfo &body_info, int body_count, int ruby_count)
{
    bool need_newline = false;
    if (tateyoko_mode == YOKO_MODE) {
        if (body_info.pitch_xy[0] > 0) {
            const int cur_px = body_info.xy[0] * body_info.pitch_xy[0] / 2 + body_info.line_offset_xy[0];
            need_newline = (cur_px + body_count * body_info.pitch_xy[0] >=
                            (body_info.num_xy[0] - 1) * body_info.pitch_xy[0]);
        } else {
            need_newline = (body_count + body_info.xy[0] / 2 >= body_info.num_xy[0] - 1);
        }
    } else {
        if (body_info.pitch_xy[1] > 0) {
            const int cur_px = body_info.xy[1] * body_info.pitch_xy[1] / 2 + body_info.line_offset_xy[1];
            need_newline = (cur_px + body_count * body_info.pitch_xy[1] >
                            body_info.num_xy[1] * body_info.pitch_xy[1]);
        } else {
            need_newline = (body_count + body_info.xy[1] / 2 > body_info.num_xy[1]);
        }
    }
    if (need_newline)
        body_info.newLine();

    top_xy[0] = body_info.x();
    top_xy[1] = body_info.y();
    pitch_xy[0] = font_size_xy[0];
    pitch_xy[1] = font_size_xy[1];

    int margin=0;
    
    if (tateyoko_mode == YOKO_MODE){
        top_xy[1] -= font_size_xy[1];
        num_xy[0] = ruby_count;
        num_xy[1] = 1;
    }
    else{
        top_xy[0] += body_info.font_size_xy[0];
        num_xy[0] = 1;
        num_xy[1] = ruby_count;
    }
    
    if (ruby_count*font_size_xy[tateyoko_mode] >= body_count*body_info.pitch_xy[tateyoko_mode]){
        margin = (ruby_count*font_size_xy[tateyoko_mode] - body_count*body_info.pitch_xy[tateyoko_mode] + 1)/2;
    }
    else{
        int offset = 0;
        if (ruby_count > 0) 
            offset = (body_count*body_info.pitch_xy[tateyoko_mode] - ruby_count*font_size_xy[tateyoko_mode] + ruby_count) / (ruby_count*2);
        top_xy[tateyoko_mode] += offset;
        pitch_xy[tateyoko_mode] += offset*2;
    }
    body_info.line_offset_xy[tateyoko_mode] += margin;
    
    clear();

    return margin;
}

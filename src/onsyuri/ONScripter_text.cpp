/* -*- C++ -*-
 * 
 *  ONScripter_text.cpp - Text parser of ONScripter
 *
 *  Copyright (c) 2001-2018 Ogapee. All rights reserved.
 *            (c) 2014-2019 jh10001 <jh10001@live.cn>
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

#include "ONScripter.h"
#include "coding2utf16.h"
#include "Utils.h"

extern Coding2UTF16 *coding2utf16;

#define IS_ROTATION_REQUIRED(x)	\
    (!IS_TWO_BYTE(*(x)) ||                                              \
     (*(x) == (char)0x81 && *((x)+1) == (char)0x50) ||                  \
     (*(x) == (char)0x81 && *((x)+1) == (char)0x51) ||                  \
     (*(x) == (char)0x81 && *((x)+1) >= 0x5b && *((x)+1) <= 0x5d) ||    \
     (*(x) == (char)0x81 && *((x)+1) >= 0x60 && *((x)+1) <= 0x64) ||    \
     (*(x) == (char)0x81 && *((x)+1) >= 0x69 && *((x)+1) <= 0x7a) ||    \
     (*(x) == (char)0x81 && *((x)+1) == (char)0x80) )

#define IS_TRANSLATION_REQUIRED(x)	\
        ( *(x) == (char)0x81 && *((x)+1) >= 0x41 && *((x)+1) <= 0x44 )

void ONScripter::shiftHalfPixelX(SDL_Surface *surface)
{
    SDL_LockSurface( surface );
    unsigned char *buf = (unsigned char*)surface->pixels;
    for (int i=surface->h ; i!=0 ; i--){
        unsigned char c = buf[0];
        for (int j=1 ; j<surface->w ; j++){
            buf[j-1] = (buf[j]+c)>>1;
            c = buf[j];
        }
        buf[surface->w-1] = c>>1;
        buf += surface->pitch;
    }
    SDL_UnlockSurface( surface );
}

void ONScripter::shiftHalfPixelY(SDL_Surface *surface)
{
    SDL_LockSurface( surface );
    for (int j=surface->w-1 ; j>=0 ; j--){
        unsigned char *buf = (unsigned char*)surface->pixels + j;
        unsigned char c = buf[0];
        for (int i=1 ; i<surface->h ; i++){
            buf += surface->pitch;
            *(buf-surface->pitch) = (*buf+c)>>1;
            c = *buf;
        }
        *buf = c>>1;
    }
    SDL_UnlockSurface( surface );
}

static unsigned short decodeGlyphUnicode(const char *text, bool use_utf8, bool &is_single_byte)
{
    if (!text || text[0] == '\0') {
        is_single_byte = true;
        return 0;
    }
    if (use_utf8) {
        int n = UTF8_N_BYTE(text[0]);
        if (n <= 0 || n > 4) n = 1;
        is_single_byte = (n == 1);
        const char *p = text;
        return coding2utf16->convUTF8ToUTF16(&p);
    }
    if (IS_TWO_BYTE(text[0])) {
        is_single_byte = false;
        unsigned index = ((unsigned char*)text)[0];
        index = (index << 8) | ((unsigned char*)text)[1];
        return coding2utf16->conv2UTF16(index);
    }
    is_single_byte = true;
    if ((text[0] & 0xe0) == 0xa0 || (text[0] & 0xe0) == 0xc0)
        return ((unsigned char*)text)[0] - 0xa0 + 0xff60;
    return (unsigned char)text[0];
}

static void selectGlyphFonts(FontInfo *info, unsigned short unicode,
                             TTF_Font *&render_font, TTF_Font *&outline_font)
{
    render_font = (TTF_Font *)info->ttf_font[0];
    outline_font = (TTF_Font *)info->ttf_font[1];
    if (render_font && unicode != 0 && !TTF_GlyphIsProvided(render_font, unicode)) {
        if (info->ensureFallbackFont() &&
            info->ttf_fallback[0] &&
            TTF_GlyphIsProvided((TTF_Font *)info->ttf_fallback[0], unicode)) {
            render_font = (TTF_Font *)info->ttf_fallback[0];
            outline_font = (TTF_Font *)info->ttf_fallback[1];
        }
    }
}

void ONScripter::measureCharAdvance( const char *text, FontInfo *info, bool use_utf8, int &hankaku_step, int &target_step_px )
{
    bool is_single_byte = false;
    const unsigned short unicode = decodeGlyphUnicode( text, use_utf8, is_single_byte );

    TTF_Font *render_font = NULL;
    TTF_Font *outline_font = NULL;
    selectGlyphFonts( info, unicode, render_font, outline_font );
    (void)outline_font;

    int minx = 0, maxx = 0, miny = 0, maxy = 0, advanced = 0;
    if (render_font &&
        TTF_GlyphMetrics(render_font, unicode, &minx, &maxx, &miny, &maxy, &advanced) != 0) {
        minx = maxx = miny = maxy = advanced = 0;
    }

    const int glyph_w_scaled = FontInfo::calcScaledGlyphWidth(minx, maxx, advanced);
    const int logical_glyph_w =
        FontInfo::scaleGlyphWidthToLogical(glyph_w_scaled, screen_ratio1, screen_ratio2);
    info->computeCharAdvance(unicode, is_single_byte, logical_glyph_w, hankaku_step, target_step_px);
}

void ONScripter::drawGlyph( SDL_Surface *dst_surface, FontInfo *info, SDL_Color &color, char* text, int xy[2], AnimationInfo *cache_info, SDL_Rect *clip, SDL_Rect &dst_rect, bool utf8_mode )
{
    const bool use_utf8 = utf8_mode || coding2utf16->force_utf8;
    bool is_single_byte = false;
    const unsigned short unicode = decodeGlyphUnicode( text, use_utf8, is_single_byte );
    (void)is_single_byte;

    TTF_Font *render_font = NULL;
    TTF_Font *outline_font = NULL;
    selectGlyphFonts( info, unicode, render_font, outline_font );

    int minx = 0, maxx = 0, miny = 0, maxy = 0, advanced = 0;
#if 0
    if (TTF_GetFontStyle( render_font ) !=
        (info->is_bold?TTF_STYLE_BOLD:TTF_STYLE_NORMAL) )
        TTF_SetFontStyle( render_font, (info->is_bold?TTF_STYLE_BOLD:TTF_STYLE_NORMAL));
#endif    
    if (render_font &&
        TTF_GlyphMetrics( render_font, unicode,
                          &minx, &maxx, &miny, &maxy, &advanced ) != 0) {
        minx = maxx = miny = maxy = advanced = 0;
    }
    const int glyph_w_scaled = FontInfo::calcScaledGlyphWidth( minx, maxx, advanced );
    const int font_h_scaled = render_font ? TTF_FontHeight(render_font) : 0;
    //utils::printInfo("min %d %d %d %d %d %d\n", minx, maxx, miny, maxy, advanced,TTF_FontAscent(render_font)  );

    bool rotate_flag = false;
    if ( info->getTateyokoMode() == FontInfo::TATE_MODE &&
         (use_utf8 ? !IS_TWO_BYTE(text[0]) : IS_ROTATION_REQUIRED(text)) ) rotate_flag = true;
    
    dst_rect.x = xy[0];
    dst_rect.y = xy[1];

    dst_rect.y -= (font_h_scaled - info->font_size_xy[1]*screen_ratio1/screen_ratio2)/2;

    if ( rotate_flag ) dst_rect.x += miny - minx;
        
    if ( !use_utf8 && info->getTateyokoMode() == FontInfo::TATE_MODE && IS_TRANSLATION_REQUIRED(text) ){
        dst_rect.x += info->font_size_xy[0]/2;
        dst_rect.y -= info->font_size_xy[0]/2;
    }

    if ( !dst_surface && !cache_info ) {
        if ( rotate_flag ) {
            dst_rect.w = font_h_scaled;
            dst_rect.h = glyph_w_scaled;
        }
        else {
            dst_rect.w = glyph_w_scaled;
            dst_rect.h = font_h_scaled;
        }
        return;
    }

    if ( !render_font ) {
        dst_rect.w = 0;
        dst_rect.h = 0;
        return;
    }

    static SDL_Color fcol={0xff, 0xff, 0xff, 0}, bcol={0, 0, 0, 0};
    SDL_Surface *tmp_surface = TTF_RenderGlyph_Shaded(render_font, unicode, fcol, bcol);
    
    SDL_Color scolor = {0, 0, 0, 0};
    SDL_Surface *tmp_surface_s = tmp_surface;
    if (info->is_shadow && render_font_outline && outline_font){
        unsigned char max_color = color.r;
        if (max_color < color.g) max_color = color.g;
        if (max_color < color.b) max_color = color.b;
        if (max_color < 0x80) scolor.r = 0xff;
        else                  scolor.r = 0;
        scolor.g = scolor.b = scolor.r;

        tmp_surface_s = TTF_RenderGlyph_Shaded(outline_font, unicode, fcol, bcol);
        if (tmp_surface && tmp_surface_s){
            if ((tmp_surface_s->w-tmp_surface->w) & 1) shiftHalfPixelX(tmp_surface_s);
            if ((tmp_surface_s->h-tmp_surface->h) & 1) shiftHalfPixelY(tmp_surface_s);
        }
    }

    if (info->is_shadow && tmp_surface_s){
        SDL_Rect dst_rect_s = dst_rect;
        if (render_font_outline){
            dst_rect_s.x -= (tmp_surface_s->w - tmp_surface->w)/2;
            dst_rect_s.y -= (tmp_surface_s->h - tmp_surface->h)/2;
        }
        else{
            dst_rect_s.x += shade_distance[0];
            dst_rect_s.y += shade_distance[1];
        }

        if (rotate_flag){
            dst_rect_s.w = tmp_surface_s->h;
            dst_rect_s.h = tmp_surface_s->w;
        }
        else{
            dst_rect_s.w = tmp_surface_s->w;
            dst_rect_s.h = tmp_surface_s->h;
        }

        if (cache_info)
            cache_info->blendText( tmp_surface_s, dst_rect_s.x, dst_rect_s.y, scolor, clip, rotate_flag );
        
        if (dst_surface)
            alphaBlendText( dst_surface, dst_rect_s, tmp_surface_s, scolor, clip, rotate_flag );
    }

    if ( tmp_surface ){
        if (rotate_flag){
            dst_rect.w = tmp_surface->h;
            dst_rect.h = tmp_surface->w;
        }
        else{
            dst_rect.w = tmp_surface->w;
            dst_rect.h = tmp_surface->h;
        }

        if (cache_info)
            cache_info->blendText( tmp_surface, dst_rect.x, dst_rect.y, color, clip, rotate_flag );
        
        if (dst_surface)
            alphaBlendText( dst_surface, dst_rect, tmp_surface, color, clip, rotate_flag );
    }

    if (tmp_surface_s && tmp_surface_s != tmp_surface)
        SDL_FreeSurface(tmp_surface_s);
    if (tmp_surface)
        SDL_FreeSurface(tmp_surface);
}

void ONScripter::drawChar( char* text, FontInfo *info, bool flush_flag, bool lookback_flag, SDL_Surface *surface, AnimationInfo *cache_info, SDL_Rect *clip, bool utf8_mode )
{
    //utils::printInfo("draw %x-%x[%s] %d, %d\n", text[0], text[1], text, info->xy[0], info->xy[1] );
    
    if ( info->ttf_font[0] == NULL ){
        if ( info->openFont( font_file, screen_ratio1, screen_ratio2 ) == NULL ){
            utils::printError("can't open font file: %s\n", font_file );
            quit();
            exit(-1);
        }
    }
#if defined(PSP)
    else
        info->openFont( font_file, screen_ratio1, screen_ratio2 );
#endif

    const bool use_utf8 = utf8_mode || coding2utf16->force_utf8;
    char text2[5] = {0, 0, 0, 0, 0};
    int utf8_len = 0;
    if (use_utf8) {
        utf8_len = UTF8_N_BYTE(text[0]);
        if (utf8_len <= 0 || utf8_len > 4) utf8_len = 1;
        for (int k = 0; k < utf8_len; ++k) {
            if (text[k] == '\0') {
                utf8_len = k > 0 ? k : 1;
                break;
            }
            text2[k] = text[k];
        }
    } else {
        text2[0] = text[0];
        if (IS_TWO_BYTE(text[0])) text2[1] = text[1];
    }

    // draw 2 char or 1 wide char
    for (int i=0 ; i<2 ; i++){
        int hankaku_step = 2;
        int target_step_px = info->pitch_xy[info->getTateyokoMode()];
        measureCharAdvance( text2, info, use_utf8, hankaku_step, target_step_px );

        bool wrapped = false;
        if ( info->isEndOfLine() || info->willOverflowLine(target_step_px) ){
            wrapped = true;
            info->newLine();
            for (int k=0 ; k<indent_offset ; k++){
                if (lookback_flag){
                    current_page->add(0x81);
                    current_page->add(0x40);
                }
                info->advanceCharInHankaku(2);
            }
        }

        if (i == 0 || wrapped) {
            info->old_xy[0] = info->x(false);
            info->old_xy[1] = info->y(false);
        }

        int xy[2];
        xy[0] = info->x() * screen_ratio1 / screen_ratio2;
        xy[1] = info->y() * screen_ratio1 / screen_ratio2;
    
        SDL_Color color = {info->color[0], info->color[1], info->color[2], 0};
        SDL_Rect dst_rect;
        drawGlyph( surface, info, color, text2, xy, cache_info, clip, dst_rect, use_utf8 );

        if ( surface == accumulation_surface &&
             !flush_flag &&
             (!clip || AnimationInfo::doClipping( &dst_rect, clip ) == 0) ){
            dirty_rect.add( dst_rect );
        }
        else if ( flush_flag ){
            if (info->is_shadow){
                if (render_font_outline)
                    info->addShadeArea(dst_rect, -1, -1, 2, 2);
                else
                    info->addShadeArea(dst_rect, 0, 0, shade_distance[0], shade_distance[1]);
            }
            flushDirect( dst_rect, REFRESH_NONE_MODE );
        }

        if (info->getTateyokoMode() == FontInfo::TATE_MODE) {
            info->advanceCharInHankaku(hankaku_step);
        } else {
            info->advanceChar(hankaku_step, target_step_px);
        }

        if ( lookback_flag ){
            if ( utf8_mode && !coding2utf16->force_utf8 ){
                current_page->add( OnsTextHook::kUtf8ShiftOut );
                for ( int k = 0; k < utf8_len; ++k )
                    current_page->add( text2[k] );
                current_page->add( OnsTextHook::kUtf8ShiftIn );
            }
            else if ( coding2utf16->force_utf8 ){
                int n = (i == 0) ? utf8_len : 1;
                for ( int k = 0; k < n; ++k )
                    current_page->add( text2[k] );
            }
            else {
                if (IS_TWO_BYTE(text[0])){
                    current_page->add( text[0] );
                    if (text[1]) current_page->add( text[1] );
                    if (text[2]) current_page->add( text[2] );
                }
                else {
                    current_page->add( text2[0] );
                    if (i == 1 && text[2]) current_page->add( text[2] );
                }
            }
        }

        if (use_utf8) {
            if (utf8_len > 1 || utf8_mode) break;
            text2[0] = text[1];
            text2[1] = 0;
            if (text2[0] == 0) break;
        }
        else {
            if (IS_TWO_BYTE(text[0])) break;
            text2[0] = text[1];
            text2[1] = 0;
            if (text2[0] == 0) break;
        }
    }
}

void ONScripter::drawString( const char *str, uchar3 color, FontInfo *info, bool flush_flag, SDL_Surface *surface, SDL_Rect *rect, AnimationInfo *cache_info, bool pack_hankaku)
{
    int i;

    int start_xy[2];
    start_xy[0] = info->xy[0];
    start_xy[1] = info->xy[1];
    int start_offset_xy[2];
    start_offset_xy[0] = info->line_offset_xy[0];
    start_offset_xy[1] = info->line_offset_xy[1];

    /* ---------------------------------------- */
    /* Draw selected characters */
    uchar3 org_color;
    for ( i=0 ; i<3 ; i++ ) org_color[i] = info->color[i];
    for ( i=0 ; i<3 ; i++ ) info->color[i] = color[i];

    bool skip_whitespace_flag = true;
    bool in_utf8_span = false;
    char text[5] = { '\0', '\0', '\0', '\0', '\0' };
    while( *str ){
        if (!in_utf8_span) {
            while (*str == ' ' && skip_whitespace_flag) str++;
        }
        if (!*str) break;

        if (*str == OnsTextHook::kUtf8ShiftOut) {
            in_utf8_span = true;
            str++;
            continue;
        }
        if (*str == OnsTextHook::kUtf8ShiftIn) {
            in_utf8_span = false;
            str++;
            continue;
        }

        if (in_utf8_span) {
            if (*str == 0x0a) {
                info->newLine();
                str++;
                continue;
            }
            memset(text, 0, sizeof(text));
            int leading = UTF8_N_BYTE(*str);
            if (leading <= 0 || leading > 4) leading = 1;
            if (leading > 1 && checkLineBreak(str, info, true)) {
                info->newLine();
                for (int k = 0; k < indent_offset; k++)
                    info->advanceCharInHankaku(2);
            }
            for (int j = 0; j < leading && *str &&
                 *str != OnsTextHook::kUtf8ShiftIn &&
                 *str != OnsTextHook::kUtf8ShiftOut; j++) {
                text[j] = *str++;
            }
            drawChar( text, info, false, false, surface, cache_info, NULL, true );
            continue;
        }

#ifdef ENABLE_1BYTE_CHAR
        if ( *str == '`' ){
            str++;
            skip_whitespace_flag = false;
            continue;
        }
#endif            

#ifndef FORCE_1BYTE_CHAR            
        if (cache_info && !cache_info->is_tight_region){
            if (*str == '('){
                startRuby(str+1, *info);
                str++;
                continue;
            }
            else if (*str == '/' && ruby_struct.stage == RubyStruct::BODY ){
                info->addLineOffset(ruby_struct.margin);
                str = ruby_struct.ruby_end;
                if (*ruby_struct.ruby_end == ')'){
                    endRuby(false, false, NULL, cache_info);
                    str++;
                }
                continue;
            }
            else if (*str == ')' && ruby_struct.stage == RubyStruct::BODY ){
                ruby_struct.stage = RubyStruct::NONE;
                str++;
                continue;
            }
            else if (*str == '<'){
                str++;
                int no = 0;
                while(*str>='0' && *str<='9')
                    no=no*10+(*str++)-'0';
                in_textbtn_flag = true;
                continue;
            }
            else if (*str == '>' && in_textbtn_flag){
                str++;
                in_textbtn_flag = false;
                continue;
            }
        }
#endif

        if ( IS_TWO_BYTE(*str) ){
            if ( checkLineBreak( str, info, coding2utf16->force_utf8 ) ){
                info->newLine();
                for (int k=0 ; k<indent_offset ; k++)
                    info->advanceCharInHankaku(2);
            }
            memset(text, 0, sizeof(text));
            if (coding2utf16->force_utf8) {
                int leading = UTF8_N_BYTE(*str);
                if (leading <= 0 || leading > 4) leading = 1;
                for(int j=0; j<leading && *str; j++) {
                    text[j] = *str++;
                }
            }
            else {
                text[0] = *str++;
                if (*str) text[1] = *str++;
            }
            drawChar( text, info, false, false, surface, cache_info );
        }
        else if (*str == 0x0a || (*str == '\\' && info->is_newline_accepted)){
            info->newLine();
            str++;
        }
        else if (*str){
            memset(text, 0, sizeof(text));
            text[0] = *str++;
            if (*str && *str != 0x0a &&
                *str != OnsTextHook::kUtf8ShiftOut &&
                *str != OnsTextHook::kUtf8ShiftIn &&
                !IS_TWO_BYTE(*str) &&
                !(*str == '\\' && info->is_newline_accepted) &&
                pack_hankaku)
                text[1] = *str++;
            else
                text[1] = 0;
            drawChar( text, info, false, false, surface, cache_info );
        }
    }
    for ( i=0 ; i<3 ; i++ ) info->color[i] = org_color[i];

    /* ---------------------------------------- */
    /* Calculate the area of selection */
    SDL_Rect clipped_rect = info->calcUpdatedArea(start_xy, screen_ratio1, screen_ratio2, start_offset_xy);

    SDL_Rect scaled_clipped_rect;
    scaled_clipped_rect.x = clipped_rect.x * screen_ratio1 / screen_ratio2;
    scaled_clipped_rect.y = clipped_rect.y * screen_ratio1 / screen_ratio2;
    scaled_clipped_rect.w = clipped_rect.w * screen_ratio1 / screen_ratio2;
    scaled_clipped_rect.h = clipped_rect.h * screen_ratio1 / screen_ratio2;

    if (info->is_shadow){
        if (render_font_outline)
            info->addShadeArea(scaled_clipped_rect, -1, -1, 2, 2);
        else
            info->addShadeArea(scaled_clipped_rect, 0, 0, shade_distance[0], shade_distance[1]);
    }
    
    if ( flush_flag )
        flush( refresh_shadow_text_mode, &scaled_clipped_rect );
    
    if ( rect ) *rect = clipped_rect;
}

void ONScripter::restoreTextBuffer(SDL_Surface *surface, bool sync_cursor)
{
    text_info.fill( 0, 0, 0, 0 );

    char out_text[5] = { '\0','\0','\0', '\0', '\0' };
    FontInfo f_info = sentence_font;
    f_info.clear();
    const char *text_end = current_page->text + current_page->text_count;
    bool in_utf8_span = false;
    for ( int i=0 ; i<current_page->text_count ; i++ ){
        if ( current_page->text[i] == OnsTextHook::kUtf8ShiftOut ){
            in_utf8_span = true;
            continue;
        }
        if ( current_page->text[i] == OnsTextHook::kUtf8ShiftIn ){
            in_utf8_span = false;
            continue;
        }
        if ( current_page->text[i] == 0x0a ){
            f_info.newLine();
        }
        else if ( in_utf8_span ){
            memset( out_text, 0, sizeof(out_text) );
            int leading = UTF8_N_BYTE(current_page->text[i]);
            if (leading <= 0 || leading > 4) leading = 1;
            if ( leading > 1 && checkLineBreak( current_page->text + i, &f_info, true, text_end ) )
                f_info.newLine();
            int copied = 0;
            for ( int j = 0; j < leading && (i + j) < current_page->text_count; ++j ){
                char b = current_page->text[i + j];
                if (b == OnsTextHook::kUtf8ShiftIn || b == OnsTextHook::kUtf8ShiftOut) break;
                out_text[copied++] = b;
            }
            if (copied > 0) {
                i += copied - 1;
                drawChar( out_text, &f_info, false, false, surface, &text_info, NULL, true );
            }
        }
        else{
            memset( out_text, 0, sizeof(out_text) );
            out_text[0] = current_page->text[i];
#ifndef FORCE_1BYTE_CHAR            
            if (out_text[0] == '('){
                startRuby(current_page->text + i + 1, f_info);
                continue;
            }
            else if (out_text[0] == '/' && ruby_struct.stage == RubyStruct::BODY ){
                f_info.addLineOffset(ruby_struct.margin);
                i = ruby_struct.ruby_end - current_page->text - 1;
                if (*ruby_struct.ruby_end == ')'){
                    endRuby(false, false, surface, &text_info);
                    i++;
                }
                continue;
            }
            else if (out_text[0] == ')' && ruby_struct.stage == RubyStruct::BODY ){
                ruby_struct.stage = RubyStruct::NONE;
                continue;
            }
            else if (out_text[0] == '<'){
                int no = 0;
                while(current_page->text[i+1]>='0' && current_page->text[i+1]<='9')
                    no=no*10+current_page->text[(i++)+1]-'0';
                in_textbtn_flag = true;
                continue;
            }
            else if (out_text[0] == '>' && in_textbtn_flag){
                in_textbtn_flag = false;
                continue;
            }
#endif

            if (IS_TWO_BYTE(out_text[0])){
                int additional_bytes;
                if (coding2utf16->force_utf8) {
                    int n = UTF8_N_BYTE(out_text[0]);
                    if (n <= 0 || n > 4) n = 1;
                    additional_bytes = 0;
                    for (int j = 1; j < n && (i + j) < current_page->text_count; ++j) {
                        out_text[j] = current_page->text[i + j];
                        additional_bytes++;
                    }
                }
                else {
                    additional_bytes = (i + 1 < current_page->text_count) ? 1 : 0;
                    if (additional_bytes) out_text[1] = current_page->text[i+1];
                }
                
                if ( checkLineBreak( current_page->text+i, &f_info, coding2utf16->force_utf8, text_end ) )
                    f_info.newLine();
                i += additional_bytes;
            }
            else{
                out_text[1] = 0;
                
                if (i+1 != current_page->text_count &&
                    current_page->text[i+1] != 0x0a &&
                    current_page->text[i+1] != OnsTextHook::kUtf8ShiftOut &&
                    current_page->text[i+1] != OnsTextHook::kUtf8ShiftIn &&
                    !IS_TWO_BYTE(current_page->text[i+1])){
                    out_text[1] = current_page->text[i+1];
                    i++;
                }
            }
            drawChar( out_text, &f_info, false, false, surface, &text_info );
        }
    }

    if (sync_cursor) {
        if (f_info.xy[0] == sentence_font.xy[0] &&
            f_info.xy[1] == sentence_font.xy[1]) {
            sentence_font.line_offset_xy[0] = f_info.line_offset_xy[0];
            sentence_font.line_offset_xy[1] = f_info.line_offset_xy[1];
            sentence_font.old_xy[0] = f_info.old_xy[0];
            sentence_font.old_xy[1] = f_info.old_xy[1];
        } else {
            sentence_font.line_offset_xy[0] = 0;
            sentence_font.line_offset_xy[1] = 0;
        }
    }
}

void ONScripter::enterTextDisplayMode(bool text_flag)
{
    if (line_enter_status <= 1 && (!pretextgosub_label || saveon_flag) && internal_saveon_flag && text_flag){
        storeSaveFile();
        internal_saveon_flag = false;
    }
    
    if (!(display_mode & DISPLAY_MODE_TEXT)){
        dirty_rect.clear();
        dirty_rect.add( sentence_font_info.pos );
        display_mode = DISPLAY_MODE_TEXT;

        if (setEffect(&window_effect)) return;
        while(doEffect(&window_effect, false));

        text_on_flag = true;
    }
}

void ONScripter::leaveTextDisplayMode(bool force_leave_flag)
{
    if (display_mode & DISPLAY_MODE_TEXT &&
        (force_leave_flag || erase_text_window_mode != 0)){

        dirty_rect.add(sentence_font_info.pos);
        display_mode = DISPLAY_MODE_NORMAL;
            
        if (setEffect(&window_effect)) return;
        while(doEffect(&window_effect, false));
    }
}

bool ONScripter::doClickEnd()
{
    bool ret = false;
    
    draw_cursor_flag = true;

    if ( automode_flag ){
        event_mode =  WAIT_TEXT_MODE | WAIT_INPUT_MODE | WAIT_VOICE_MODE | WAIT_TIMER_MODE;
        if ( automode_time < 0 )
            ret = waitEvent( -automode_time * num_chars_in_sentence );
        else
            ret = waitEvent( automode_time );
    }
    else if ( autoclick_time > 0 ){
        event_mode = WAIT_TIMER_MODE;
        ret = waitEvent( autoclick_time );
    }
    else{
        event_mode = WAIT_TEXT_MODE | WAIT_INPUT_MODE | WAIT_TIMER_MODE;
        // Only an indefinite user text wait has a serializable continuation.
        // Capture is synchronous; no native execution can advance between its
        // readiness check and serialization.
        host_text_wait = true;
        host_wait_kind = 1;
        ret = waitEvent(-1);
        host_text_wait = false;
        host_wait_kind = 0;
    }

    num_chars_in_sentence = 0;
    draw_cursor_flag = false;

    return ret;
}

bool ONScripter::clickWait( char *out_text, bool utf8_mode, int advance_bytes )
{
    flush( REFRESH_NONE_MODE );
    skip_mode &= ~SKIP_TO_EOL;

    if (advance_bytes > 0) {
        string_buffer_offset += advance_bytes;
    } else {
        if (script_h.checkClickstr(script_h.getStringBuffer() + string_buffer_offset) != 1) string_buffer_offset++;
        string_buffer_offset++;
    }
    if (utf8_mode && script_h.getStringBuffer()[string_buffer_offset] == OnsTextHook::kUtf8ShiftIn) {
        string_buffer_offset++;
        text_in_utf8_span = false;
    }

    if ( (skip_mode & (SKIP_NORMAL | SKIP_TO_EOP) || ctrl_pressed_status) && !textgosub_label ){
        clickstr_state = CLICK_NONE;
        if ( out_text ){
            drawChar( out_text, &sentence_font, false, true, accumulation_surface, &text_info, NULL, utf8_mode );
        }
        else{ // called on '@'
            flush(refreshMode());
        }
        num_chars_in_sentence = 0;

        event_mode = IDLE_EVENT_MODE;
        if ( waitEvent(0) ) return false;
    }
    else{
        if ( out_text ){
            drawChar( out_text, &sentence_font, true, true, accumulation_surface, &text_info, NULL, utf8_mode );
            num_chars_in_sentence++;
        }

        while( !text_in_utf8_span &&
               ((!(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR) &&
                 script_h.getStringBuffer()[ string_buffer_offset ] == ' ') ||
                script_h.getStringBuffer()[ string_buffer_offset ] == '\t') ) string_buffer_offset ++;

        if ( textgosub_label ){
            saveon_flag = false;

            textgosub_clickstr_state = CLICK_WAIT;
            if (script_h.getStringBuffer()[string_buffer_offset] == 0x0)
                textgosub_clickstr_state |= CLICK_EOL;
            gosubReal( textgosub_label, script_h.getWait(), true );

            event_mode = IDLE_EVENT_MODE;
            waitEvent(0);

            return false;
        }

        // if this is the end of the line, pretext becomes enabled
        if (script_h.getStringBuffer()[string_buffer_offset] == 0x0)
            line_enter_status = 0;

        clickstr_state = CLICK_WAIT;
        if (doClickEnd()) return false;

        clickstr_state = CLICK_NONE;

        if (pagetag_flag) processEOT();
        page_enter_status = 0;
    }

    return true;
}

bool ONScripter::clickNewPage( char *out_text, bool utf8_mode, int advance_bytes )
{
    if ( out_text ){
        drawChar( out_text, &sentence_font, true, true, accumulation_surface, &text_info, NULL, utf8_mode );
        num_chars_in_sentence++;
    }

    flush( REFRESH_NONE_MODE );
    skip_mode &= ~SKIP_TO_EOL;
    
    if (advance_bytes > 0) {
        string_buffer_offset += advance_bytes;
    } else {
        if (script_h.checkClickstr(script_h.getStringBuffer() + string_buffer_offset) != 1) string_buffer_offset++;
        string_buffer_offset++;
    }
    if (utf8_mode && script_h.getStringBuffer()[string_buffer_offset] == OnsTextHook::kUtf8ShiftIn) {
        string_buffer_offset++;
        text_in_utf8_span = false;
    }

    if ( (skip_mode & SKIP_NORMAL || ctrl_pressed_status) && !textgosub_label  ){
        num_chars_in_sentence = 0;
        clickstr_state = CLICK_NEWPAGE;

        event_mode = IDLE_EVENT_MODE;
        if (waitEvent(0)) return false;
    }
    else{
        while( !text_in_utf8_span &&
               ((!(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR) &&
                 script_h.getStringBuffer()[ string_buffer_offset ] == ' ') ||
                script_h.getStringBuffer()[ string_buffer_offset ] == '\t') ) string_buffer_offset ++;

        if ( textgosub_label ){
            saveon_flag = false;

            textgosub_clickstr_state = CLICK_NEWPAGE;
            gosubReal( textgosub_label, script_h.getWait(), true );

            event_mode = IDLE_EVENT_MODE;
            waitEvent(0);

            return false;
        }

        // if this is the end of the line, pretext becomes enabled
        if (script_h.getStringBuffer()[string_buffer_offset] == 0x0)
            line_enter_status = 0;

        clickstr_state = CLICK_NEWPAGE;
        if (doClickEnd()) return false;
    }

    newPage();
    clickstr_state = CLICK_NONE;

    return true;
}

void ONScripter::startRuby(const char *buf, FontInfo &info)
{
    ruby_struct.stage = RubyStruct::BODY;
    ruby_font = info;
    ruby_font.invalidateFont();
    if ( ruby_struct.font_size_xy[0] != -1 )
        ruby_font.font_size_xy[0] = ruby_struct.font_size_xy[0];
    else
        ruby_font.font_size_xy[0] = info.font_size_xy[0]/2;
    if ( ruby_struct.font_size_xy[1] != -1 )
        ruby_font.font_size_xy[1] = ruby_struct.font_size_xy[1];
    else
        ruby_font.font_size_xy[1] = info.font_size_xy[1]/2;
                
    ruby_struct.body_count = 0;
    ruby_struct.ruby_count = 0;

    while(1){
        if ( *buf == '/' ){
            ruby_struct.stage = RubyStruct::RUBY;
            ruby_struct.ruby_start = buf+1;
        }
        else if ( *buf == ')' || *buf == '\0' ){
            break;
        }
        else{
            if ( ruby_struct.stage == RubyStruct::BODY )
                ruby_struct.body_count++;
            else if ( ruby_struct.stage == RubyStruct::RUBY )
                ruby_struct.ruby_count++;
        }
        buf++;
    }
    ruby_struct.ruby_end = buf;
    ruby_struct.stage = RubyStruct::BODY;
    ruby_struct.margin = ruby_font.initRuby(info, ruby_struct.body_count/2, ruby_struct.ruby_count/2);
}

void ONScripter::endRuby(bool flush_flag, bool lookback_flag, SDL_Surface *surface, AnimationInfo *cache_info)
{
    char out_text[3]= {'\0', '\0', '\0'};
    if ( sentence_font.rubyon_flag ){
        ruby_font.clear();
        const char *buf = ruby_struct.ruby_start;
        while( buf < ruby_struct.ruby_end ){
            out_text[0] = *buf;
            out_text[1] = *(buf+1);
            drawChar( out_text, &ruby_font, flush_flag, lookback_flag, surface, cache_info );
            buf+=2;
        }
    }
    ruby_struct.stage = RubyStruct::NONE;
}

int ONScripter::textCommand()
{
    // Deterministically rewrite string_buffer at entry so WTXT host
    // checkpoints and pretextgosub re-entries observe identical byte offsets.
    rewriteTextBufferForHook();

    if (host_text_resume) {
        // The saved current page is already rendered. Resume the saved wait
        // before consuming the next character, rather than replaying this line.
        host_text_resume = false;
        string_buffer_offset = host_text_offset;
        clickstr_state = host_text_click;
        if (string_buffer_offset < 0 ||
            string_buffer_offset > (int)strlen(script_h.getStringBuffer()))
            errorAndExit("Invalid host text checkpoint offset");
        syncTextUtf8Span();
        if (doClickEnd()) return RET_CONTINUE;
        if (host_text_click == CLICK_NEWPAGE) newPage();
        else {
            if (pagetag_flag) processEOT();
            page_enter_status = 0;
        }
        clickstr_state = CLICK_NONE;
        syncTextUtf8Span();
        while (processText());
        return RET_CONTINUE;
    }
    if (line_enter_status <= 1 && (!pretextgosub_label || saveon_flag) && internal_saveon_flag){
        storeSaveFile();
        internal_saveon_flag = false;
    }

    char *buf = script_h.getStringBuffer();

    bool tag_flag = true;
    if (buf[string_buffer_offset] == '[')
        string_buffer_offset++;
    else if (zenkakko_flag && 
             buf[string_buffer_offset  ] == coding2utf16->bracket[0] &&
             buf[string_buffer_offset+1] == coding2utf16->bracket[1])
        string_buffer_offset += 2;
    else
        tag_flag = false;

    int start_offset = string_buffer_offset;
    int end_offset = start_offset;
    bool tag_in_utf8 = false;
    while (tag_flag && buf[string_buffer_offset]){
        if (buf[string_buffer_offset] == OnsTextHook::kUtf8ShiftOut) {
            tag_in_utf8 = true;
            string_buffer_offset++;
        }
        else if (buf[string_buffer_offset] == OnsTextHook::kUtf8ShiftIn) {
            tag_in_utf8 = false;
            string_buffer_offset++;
        }
        else if (!tag_in_utf8 && zenkakko_flag && 
            buf[string_buffer_offset  ] == coding2utf16->bracket[2] && 
            buf[string_buffer_offset+1] == coding2utf16->bracket[3]){
            end_offset = string_buffer_offset;
            string_buffer_offset += 2;
            break;
        }
        else if (!tag_in_utf8 && buf[string_buffer_offset] == ']'){
            end_offset = string_buffer_offset;
            string_buffer_offset++;
            break;
        }
        else {
            if (tag_in_utf8 || coding2utf16->force_utf8) {
                int n = UTF8_N_BYTE(buf[string_buffer_offset]);
                if (n <= 0 || n > 4) n = 1;
                for (int k = 0; k < n && buf[string_buffer_offset]; ++k)
                    string_buffer_offset++;
            }
            else {
                if (IS_TWO_BYTE(buf[string_buffer_offset]) && buf[string_buffer_offset+1])
                    string_buffer_offset += 2;
                else
                    string_buffer_offset++;
            }
        } 
    }

    char *current_script = script_h.getCurrent();
    if (pretextgosub_label &&
        (*(current_script-1) == 0x0a || *(current_script-1) == 0x0d) &&
        (!pagetag_flag || page_enter_status == 0) &&
        line_enter_status == 0){

        if (current_page->tag) delete[] current_page->tag;
        if (end_offset > start_offset){
            int len = end_offset - start_offset;
            current_page->tag = new char[len+1];
            memcpy(current_page->tag, buf + start_offset, len);
            current_page->tag[len] = 0;
        }
        else{
            current_page->tag = NULL;
        }

        saveon_flag = false;
        pretext_buf = script_h.getCurrent();
        gosubReal( pretextgosub_label, script_h.getCurrent() );
        line_enter_status = 1;

        return RET_CONTINUE;
    }

    enterTextDisplayMode();

#ifdef USE_LUA
    if (lua_handler.isCallbackEnabled(LUAHandler::LUA_TEXT))
    {
        if (lua_handler.callFunction(true, "text"))
            errorAndExit( lua_handler.error_str );
        processEOT();
    }
    else
#endif
    {
        syncTextUtf8Span();
        while(processText());
    }

    return RET_CONTINUE;
}

static int kinsokuCharBytes(const char *p, const char *end, bool in_utf8)
{
    if (!p || (end && p >= end) || *p == '\0' || *p == 0x0a) return 0;
    if (in_utf8 || (coding2utf16 && coding2utf16->force_utf8)) {
        int n = UTF8_N_BYTE(*p);
        if (n <= 0 || n > 4) n = 1;
        for (int k = 1; k < n; ++k) {
            if ((end && p + k >= end) || p[k] == '\0' ||
                p[k] == OnsTextHook::kUtf8ShiftOut ||
                p[k] == OnsTextHook::kUtf8ShiftIn) {
                return k;
            }
        }
        return n;
    }
    if (IS_TWO_BYTE(*p)) {
        return ((!end || p + 1 < end) && p[1] != '\0') ? 2 : 1;
    }
    return 1;
}

static const char *skipShiftMarkers(const char *p, const char *end, bool &in_utf8)
{
    while (p && (!end || p < end)) {
        if (*p == OnsTextHook::kUtf8ShiftOut) {
            in_utf8 = true;
            ++p;
        } else if (*p == OnsTextHook::kUtf8ShiftIn) {
            in_utf8 = false;
            ++p;
        } else {
            break;
        }
    }
    return p;
}

bool ONScripter::checkLineBreak(const char *buf, FontInfo *fi, bool utf8_mode, const char *end)
{
    if (!is_kinsoku || !buf) return false;

    bool cur_u = utf8_mode || coding2utf16->force_utf8;
    int cur_bytes = kinsokuCharBytes(buf, end, cur_u);
    if (cur_bytes <= 0) return false;

    bool next_u = cur_u;
    const char *next = skipShiftMarkers(buf + cur_bytes, end, next_u);

    // check start kinsoku
    bool probe_u = next_u;
    const char *probe = next;
    if (!probe_u && (!end || probe < end) && *probe == '_') {
        probe = skipShiftMarkers(probe + 1, end, probe_u);
    }
    if (isStartKinsoku(probe, probe_u, end)) {
        int first_len = kinsokuCharBytes(probe, end, probe_u);
        probe = skipShiftMarkers(probe + first_len, end, probe_u);
        int cols = 2;
        while (!fi->isEndOfLine(cols)) {
            probe = skipShiftMarkers(probe, end, probe_u);
            if ((end && probe >= end) || *probe == 0x0a || *probe == '\0') break;
            int n = kinsokuCharBytes(probe, end, probe_u);
            if (n <= 0) break;
            if (!probe_u && !IS_TWO_BYTE(*probe)) {
                probe += n;
            } else if (isStartKinsoku(probe, probe_u, end)) {
                cols += 2;
                probe += n;
            } else {
                break;
            }
        }
        if (fi->isEndOfLine(cols)) return true;
    }

    // check end kinsoku
    if (isEndKinsoku(buf, cur_u, end)) {
        int cols = 2;
        probe = next;
        probe_u = next_u;
        while (!fi->isEndOfLine(cols)) {
            probe = skipShiftMarkers(probe, end, probe_u);
            if ((end && probe >= end) || *probe == 0x0a || *probe == '\0') break;
            int n = kinsokuCharBytes(probe, end, probe_u);
            if (n <= 0) break;
            if (!probe_u && !IS_TWO_BYTE(*probe)) {
                probe += n;
            } else if (isEndKinsoku(probe, probe_u, end)) {
                cols += 2;
                probe += n;
            } else {
                break;
            }
        }
        if (fi->isEndOfLine(cols)) return true;
    }

    return false;
}

void ONScripter::processEOT()
{
    if ( skip_mode & SKIP_TO_EOL ){
        flush( refreshMode() );
        skip_mode &= ~SKIP_TO_EOL;
    }

    if (!sentence_font.isLineEmpty() && !new_line_skip_flag){
        // if sentence_font.isLineEmpty() is true, newPage() might be already issued
        if (!sentence_font.isEndOfLine()) current_page->add( 0x0a );
        sentence_font.newLine();
    }

    if (!new_line_skip_flag && !pagetag_flag && line_enter_status == 2) line_enter_status = 0;
}

bool ONScripter::processText()
{
    //utils::printInfo("textCommand %c %d %d %d\n", script_h.getStringBuffer()[ string_buffer_offset ], string_buffer_offset, event_mode, line_enter_status);
    char out_text[5]= {'\0', '\0', '\0', '\0', '\0'};

    //utils::printInfo("*** textCommand %d (%d,%d)\n", string_buffer_offset, sentence_font.xy[0], sentence_font.xy[1]);

    while( !text_in_utf8_span &&
           ((!(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR) &&
             script_h.getStringBuffer()[ string_buffer_offset ] == ' ') ||
            script_h.getStringBuffer()[ string_buffer_offset ] == '\t') ) string_buffer_offset ++;

    if (script_h.getStringBuffer()[string_buffer_offset] == 0x00){
        text_in_utf8_span = false;
        processEOT();
        return false;
    }

    char ch = script_h.getStringBuffer()[string_buffer_offset];
    if ( ch == OnsTextHook::kUtf8ShiftOut ){
        text_in_utf8_span = true;
        string_buffer_offset++;
        return true;
    }
    if ( ch == OnsTextHook::kUtf8ShiftIn ){
        text_in_utf8_span = false;
        string_buffer_offset++;
        return true;
    }

    line_enter_status = 2;
    if (pagetag_flag) page_enter_status = 1;

    new_line_skip_flag = false;

    if ( text_in_utf8_span ){
        const char *sbuf = script_h.getStringBuffer() + string_buffer_offset;
        int nbytes = UTF8_N_BYTE(ch);
        if (nbytes <= 0 || nbytes > 4) nbytes = 1;
        int actual_bytes = 0;
        for (int j = 0; j < nbytes; ++j) {
            char b = sbuf[j];
            if (b == '\0' || b == OnsTextHook::kUtf8ShiftIn || b == OnsTextHook::kUtf8ShiftOut) break;
            out_text[actual_bytes++] = b;
        }
        if (actual_bytes <= 0) {
            string_buffer_offset++;
            return true;
        }

        if (actual_bytes > 1) {
            if ( checkLineBreak( sbuf, &sentence_font, true ) ){
                sentence_font.newLine();
                for (int i=0 ; i<indent_offset ; i++){
                    current_page->add(0x81);
                    current_page->add(0x40);
                    sentence_font.advanceCharInHankaku(2);
                }
            }
        }

        int click_len = script_h.checkClickstrUtf8(sbuf);
        if (click_len > 0) {
            if (sentence_font.getRemainingLine() <= clickstr_line)
                return clickNewPage( out_text, true, actual_bytes );
            else
                return clickWait( out_text, true, actual_bytes );
        }
        else {
            clickstr_state = CLICK_NONE;
        }

        int wait_time = sentence_font.wait_time == -1 ? default_text_speed[text_speed_no] : sentence_font.wait_time;
        if ( skip_mode || ctrl_pressed_status || wait_time == 0 ){
            drawChar( out_text, &sentence_font, false, true, accumulation_surface, &text_info, NULL, true );
        }
        else {
            drawChar( out_text, &sentence_font, true, true, accumulation_surface, &text_info, NULL, true );

            event_mode = WAIT_TIMER_MODE | WAIT_INPUT_MODE;
            waitEvent( wait_time );
        }

        num_chars_in_sentence++;
        string_buffer_offset += actual_bytes;

        return true;
    }

    if ( IS_TWO_BYTE(ch) ){ // Shift jis / GBK / force_utf8
        /* ---------------------------------------- */
        /* Kinsoku process */
        if ( checkLineBreak( script_h.getStringBuffer() + string_buffer_offset, &sentence_font, coding2utf16->force_utf8 ) ){
            sentence_font.newLine();
            for (int i=0 ; i<indent_offset ; i++){
                current_page->add(0x81);
                current_page->add(0x40);
                sentence_font.advanceCharInHankaku(2);
            }
        }

        int char_bytes = 2;
        if (coding2utf16->force_utf8) {
            int n = UTF8_N_BYTE(ch);
            if (n <= 0 || n > 4) n = 1;
            char_bytes = 0;
            for (int j = 0; j < n && script_h.getStringBuffer()[string_buffer_offset + j] != '\0'; ++j) {
                out_text[char_bytes++] = script_h.getStringBuffer()[string_buffer_offset + j];
            }
            if (char_bytes <= 0) char_bytes = 1;
        }
        else {
            out_text[0] = script_h.getStringBuffer()[string_buffer_offset];
            out_text[1] = script_h.getStringBuffer()[string_buffer_offset+1];
        }

        int click_len = coding2utf16->force_utf8
            ? script_h.checkClickstrUtf8(&script_h.getStringBuffer()[string_buffer_offset])
            : script_h.checkClickstr(&script_h.getStringBuffer()[string_buffer_offset]);
        if (click_len > 0){
            if (sentence_font.getRemainingLine() <= clickstr_line)
                return clickNewPage( out_text, coding2utf16->force_utf8, coding2utf16->force_utf8 ? char_bytes : 0 );
            else
                return clickWait( out_text, coding2utf16->force_utf8, coding2utf16->force_utf8 ? char_bytes : 0 );
        }
        else{
            clickstr_state = CLICK_NONE;
        }

        int wait_time = sentence_font.wait_time == -1 ? default_text_speed[text_speed_no] : sentence_font.wait_time;
        if ( skip_mode || ctrl_pressed_status || wait_time == 0 ){
            drawChar( out_text, &sentence_font, false, true, accumulation_surface, &text_info );
        }
        else{
            drawChar( out_text, &sentence_font, true, true, accumulation_surface, &text_info );

            event_mode = WAIT_TIMER_MODE | WAIT_INPUT_MODE;
            waitEvent( wait_time );
        }
        
        num_chars_in_sentence++;
        string_buffer_offset += char_bytes;

        return true;
    }
    else if ( ch == '@' ){ // wait for click
        return clickWait( NULL );
    }
    else if ( ch == '\\' ){ // new page
        return clickNewPage( NULL );
    }
    else if ( ch == '_' ){ // Ignore an immediate click wait
        string_buffer_offset++;

        int matched_len = coding2utf16->force_utf8
            ? script_h.checkClickstrUtf8(script_h.getStringBuffer() + string_buffer_offset, true)
            : script_h.checkClickstr(script_h.getStringBuffer() + string_buffer_offset, true);
        if (matched_len > 0){
            out_text[0] = script_h.getStringBuffer()[string_buffer_offset];
            if (out_text[0] != '@' && out_text[0] != '\\'){
                int copy_len = matched_len < 4 ? matched_len : 4;
                for (int k = 1; k < copy_len; ++k)
                    out_text[k] = script_h.getStringBuffer()[string_buffer_offset + k];
                bool flush_flag = true;
                if ( skip_mode || ctrl_pressed_status ) flush_flag = false;
                drawChar( out_text, &sentence_font, flush_flag, true, accumulation_surface, &text_info, NULL, coding2utf16->force_utf8 );
            }
            string_buffer_offset += matched_len;
        }
        
        return true;
    }
    else if ( ch == '!' && !(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR) ){
        string_buffer_offset++;
        if ( script_h.getStringBuffer()[ string_buffer_offset ] == 's' ){
            string_buffer_offset++;
            if ( script_h.getStringBuffer()[ string_buffer_offset ] == 'd' ){
                sentence_font.wait_time = -1;
                string_buffer_offset++;
            }
            else{
                int t = 0;
                while( script_h.getStringBuffer()[ string_buffer_offset ] >= '0' &&
                       script_h.getStringBuffer()[ string_buffer_offset ] <= '9' ){
                    t = t*10 + script_h.getStringBuffer()[ string_buffer_offset ] - '0';
                    string_buffer_offset++;
                }
                sentence_font.wait_time = t;
                while (script_h.getStringBuffer()[ string_buffer_offset ] == ' ' ||
                       script_h.getStringBuffer()[ string_buffer_offset ] == '\t') string_buffer_offset++;
            }
        }
        else if ( script_h.getStringBuffer()[ string_buffer_offset ] == 'w' ||
                  script_h.getStringBuffer()[ string_buffer_offset ] == 'd' ){
            bool flag = false;
            if ( script_h.getStringBuffer()[ string_buffer_offset ] == 'd' ) flag = true;
            string_buffer_offset++;
            int t = 0;
            while( script_h.getStringBuffer()[ string_buffer_offset ] >= '0' &&
                   script_h.getStringBuffer()[ string_buffer_offset ] <= '9' ){
                t = t*10 + script_h.getStringBuffer()[ string_buffer_offset ] - '0';
                string_buffer_offset++;
            }
            while (script_h.getStringBuffer()[ string_buffer_offset ] == ' ' ||
                   script_h.getStringBuffer()[ string_buffer_offset ] == '\t') string_buffer_offset++;
            if (!skip_mode && !ctrl_pressed_status){
                event_mode = WAIT_TIMER_MODE;
                if (flag) event_mode |= WAIT_INPUT_MODE;
                waitEvent(t);
            }
        }
        return true;
    }
    else if ( ch == '#' && !(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR) ){
        readColor( &sentence_font.color, script_h.getStringBuffer() + string_buffer_offset );
        readColor( &ruby_font.color, script_h.getStringBuffer() + string_buffer_offset );
        string_buffer_offset += 7;
        return true;
    }
    else if ( ch == '(' && 
              (!english_mode ||
               !(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR)) ){
        current_page->add('(');
        startRuby( script_h.getStringBuffer() + string_buffer_offset + 1, sentence_font );
        
        string_buffer_offset++;
        return true;
    }
    else if ( ch == '/' && !(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR) ){
        if ( ruby_struct.stage == RubyStruct::BODY ){
            current_page->add('/');
            sentence_font.addLineOffset(ruby_struct.margin);
            string_buffer_offset = ruby_struct.ruby_end - script_h.getStringBuffer();
            if (*ruby_struct.ruby_end == ')'){
                if ( skip_mode || ctrl_pressed_status )
                    endRuby(false, true, accumulation_surface, &text_info);
                else
                    endRuby(true, true, accumulation_surface, &text_info);
                current_page->add(')');
                string_buffer_offset++;
            }

            return true;
        }
        else{ // skip new line
            new_line_skip_flag = true;
            string_buffer_offset++;
            if (script_h.getStringBuffer()[string_buffer_offset] != 0x00)
                errorAndExit( "'new line' must follow '/'." );
            return true; // skip the following eol
        }
    }
    else if ( ch == ')' && !(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR) &&
              ruby_struct.stage == RubyStruct::BODY ){
        current_page->add(')');
        string_buffer_offset++;
        ruby_struct.stage = RubyStruct::NONE;
        return true;
    }
    else if ( ch == '<' && 
              (!english_mode ||
               !(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR)) ){
        current_page->add('<');
        string_buffer_offset++;
        int no = 0;
        while(script_h.getStringBuffer()[string_buffer_offset]>='0' &&
              script_h.getStringBuffer()[string_buffer_offset]<='9'){
            current_page->add(script_h.getStringBuffer()[string_buffer_offset]);
            no=no*10+script_h.getStringBuffer()[string_buffer_offset++]-'0';
        }
        in_textbtn_flag = true;
        return true;
    }
    else if ( ch == '>' && in_textbtn_flag &&
              (!english_mode ||
               !(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR)) ){
        current_page->add('>');
        string_buffer_offset++;
        in_textbtn_flag = false;
        return true;
    }
    else{
        out_text[0] = ch;
        
        int matched_len = script_h.checkClickstr(script_h.getStringBuffer() + string_buffer_offset);

        if (matched_len > 0){
            if (matched_len == 2) out_text[1] = script_h.getStringBuffer()[ string_buffer_offset + 1 ];
            if (sentence_font.getRemainingLine() <= clickstr_line)
                return clickNewPage( out_text );
            else
                return clickWait( out_text );
        }
        else if (script_h.getStringBuffer()[ string_buffer_offset + 1 ] &&
                 script_h.checkClickstr(&script_h.getStringBuffer()[string_buffer_offset+1]) == 1 &&
                 script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR){
            if ( script_h.getStringBuffer()[ string_buffer_offset + 2 ] &&
                 script_h.checkClickstr(&script_h.getStringBuffer()[string_buffer_offset+2]) > 0){
                clickstr_state = CLICK_NONE;
            }
            else if (script_h.getStringBuffer()[ string_buffer_offset + 1 ] == '@'){
                return clickWait( out_text );
            }
            else if (script_h.getStringBuffer()[ string_buffer_offset + 1 ] == '\\'){
                return clickNewPage( out_text );
            }
            else{
                out_text[1] = script_h.getStringBuffer()[ string_buffer_offset + 1 ];
                if (sentence_font.getRemainingLine() <= clickstr_line)
                    return clickNewPage( out_text );
                else
                    return clickWait( out_text );
            }
        }
        else{
            clickstr_state = CLICK_NONE;
        }
        
        bool flush_flag = true;
        if ( skip_mode || ctrl_pressed_status )
            flush_flag = false;
        char next_ch = script_h.getStringBuffer()[ string_buffer_offset + 1 ];
        bool pair_next = next_ch != '\0' &&
                         next_ch != OnsTextHook::kUtf8ShiftOut &&
                         next_ch != OnsTextHook::kUtf8ShiftIn &&
                         !IS_TWO_BYTE(next_ch) &&
                         !(script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR);
        if ( pair_next ){
            out_text[1] = next_ch;
            drawChar( out_text, &sentence_font, flush_flag, true, accumulation_surface, &text_info );
            num_chars_in_sentence++;
        }
        else if (script_h.getEndStatus() & ScriptHandler::END_1BYTE_CHAR){
            drawChar( out_text, &sentence_font, flush_flag, true, accumulation_surface, &text_info );
            num_chars_in_sentence++;
        }

        int wait_time = sentence_font.wait_time == -1 ? default_text_speed[text_speed_no] : sentence_font.wait_time;
        if (!skip_mode && !ctrl_pressed_status && wait_time != 0){
            event_mode = WAIT_TIMER_MODE | WAIT_INPUT_MODE;
            waitEvent( wait_time );
        }

        if ( pair_next )
            string_buffer_offset++;
        string_buffer_offset++;

        return true;
    }

    return false;
}



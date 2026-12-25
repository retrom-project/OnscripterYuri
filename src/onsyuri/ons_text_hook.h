/* -*- C++ -*-
 *
 *  ons_text_hook.h - External RTXTTHK1 text translation hook for ONScripterYuri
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

#ifndef __ONS_TEXT_HOOK_H__
#define __ONS_TEXT_HOOK_H__

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

class Coding2UTF16;

namespace OnsTextHook {

// ISO-2022 Shift-Out / Shift-In markers used to frame inline UTF-8 spans
// inside legacy Shift-JIS / GBK script buffers and lookback pages.
static const char kUtf8ShiftOut = '\x0E';
static const char kUtf8ShiftIn = '\x0F';

static const std::size_t kMaxPayloadBytes = 64u * 1024u * 1024u;
static const std::uint32_t kMaxSectionEntries = 2000000u;
static const std::uint32_t kMaxStringBytes = 1048576u;
static const std::uint32_t kFormatVersion = 1u;
static const std::uint32_t kFlagFontPriority = 1u << 0;

class TextHookTable {
public:
    TextHookTable();

    bool Load(const std::uint8_t *data, std::size_t size);
    void Clear();

    bool IsActive() const { return active_; }
    bool FontPriority() const { return active_ && font_priority_; }
    bool HasTextMappings() const {
        return active_ && (!speakers_.empty() || !by_text_.empty());
    }

    std::size_t SpeakerCount() const { return speakers_.size(); }
    std::size_t ByIdCount() const { return by_id_.size(); }
    std::size_t ByTextCount() const { return by_text_.size(); }

    bool ResolveText(const std::string &utf8, std::string &out) const;
    bool ResolveSpeaker(const std::string &utf8, std::string &out) const;
    bool ResolveById(const std::string &id, std::string &out) const;

    bool IsTranslatedOutput(const std::string &utf8) const;
    void RecordTranslatedOutput(const std::string &utf8);

    // Rewrites a single ONS dialogue line in UTF-8, preserving leading
    // [tag] / 【tag】, leading/inline #rrggbb, !s<n>/!sd, !w<n>, !d<n>,
    // trailing @ / \ / /, with (base/ruby) fallback stripping, mid-line
    // segment fallback, and double-translation guard.
    bool RewriteDialogueLine(const std::string &utf8_line, std::string &out);

    // Rewrites a raw ONS script string_buffer (SJIS/GBK/UTF-8) using `coding`,
    // emitting inline \x0E...\x0F UTF-8 frames when !coding->force_utf8 and
    // raw UTF-8 when coding->force_utf8. Returns true only when rewritten.
    bool RewriteScriptDialogueLine(const char *raw_script_line,
                                   const Coding2UTF16 *coding,
                                   bool zenkakko_flag,
                                   std::string &out);

    // Translates a plain UI/choice/sprite string from raw script encoding,
    // preserving newlines (\n and optionally \ when allow_backslash_newline).
    // Emits \x0E...\x0F framed UTF-8 when !coding->force_utf8, raw UTF-8
    // when coding->force_utf8. Skips strings already containing \x0E or
    // recorded as translated outputs.
    bool TranslatePlainForScript(const char *raw_script_text,
                                 const Coding2UTF16 *coding,
                                 bool allow_backslash_newline,
                                 std::string &out);

private:
    bool active_;
    bool font_priority_;
    std::unordered_map<std::string, std::string> speakers_;
    std::unordered_map<std::string, std::string> by_id_;
    std::unordered_map<std::string, std::string> by_text_;
    std::unordered_set<std::string> translated_outputs_;

    bool ResolveTextCore(const std::string &utf8, std::string &out) const;
    bool ResolveSpeakerCore(const std::string &utf8, std::string &out) const;
    void InsertTranslatedOutput(const std::string &utf8);
};

// Decodes legacy SJIS/GBK script bytes to UTF-8 via `coding` (preserving
// ASCII, SJIS halfwidth katakana, and any already-framed \x0E...\x0F spans).
std::string DecodeScriptBytesToUtf8(const char *data, std::size_t len,
                                    const Coding2UTF16 *coding);

// Wraps UTF-8 text in \x0E...\x0F when !force_utf8, stripping any stray
// \x0E/\x0F bytes from the payload and keeping \n (and optionally \) outside
// the frames so drawString newline handling works.
std::string FramePlainUtf8ForScript(const std::string &utf8, bool force_utf8,
                                    bool preserve_backslash_newline);

// Strips ONS (base/ruby) annotations into `base`, leaving non-ruby
// parentheticals intact.
std::string StripOnsRuby(const std::string &utf8);

#if defined(WEB)
// Loads RTXTTHK1 payload bytes from Module['_textHookBytes'] supplied by the
// browser host. Returns true if valid bytes were loaded.
bool LoadFromWebHost(TextHookTable &table);
#endif

} // namespace OnsTextHook

#endif // __ONS_TEXT_HOOK_H__

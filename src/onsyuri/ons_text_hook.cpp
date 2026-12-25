/* -*- C++ -*-
 *
 *  ons_text_hook.cpp - External RTXTTHK1 text translation hook for ONScripterYuri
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

#include "ons_text_hook.h"
#include "coding2utf16.h"

#include <cstring>
#include <vector>

#if defined(WEB)
#include <emscripten.h>
#endif

namespace OnsTextHook {

namespace {

static const char kMagic[8] = {'R', 'T', 'X', 'T', 'T', 'H', 'K', '1'};
static const char kFullwidthSpace[] = "\xE3\x80\x80";
static const std::size_t kFullwidthSpaceLen = 3u;
static const char kLeftBracket[] = "\xE3\x80\x90";  // 【
static const char kRightBracket[] = "\xE3\x80\x91"; // 】
static const std::size_t kBracketLen = 3u;

inline std::uint32_t ReadU32LE(const std::uint8_t *p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8u) |
           (static_cast<std::uint32_t>(p[2]) << 16u) |
           (static_cast<std::uint32_t>(p[3]) << 24u);
}

inline bool IsAsciiWhitespace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline bool IsAsciiDigit(char c) {
    return c >= '0' && c <= '9';
}

inline bool IsHexDigit(char c) {
    return (c >= '0' && c <= '9') ||
           (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

inline bool StartsWith(const std::string &s, const char *prefix,
                       std::size_t prefix_len) {
    return s.size() >= prefix_len &&
           s.compare(0, prefix_len, prefix, prefix_len) == 0;
}

inline bool EndsWith(const std::string &s, const char *suffix,
                     std::size_t suffix_len) {
    return s.size() >= suffix_len &&
           s.compare(s.size() - suffix_len, suffix_len, suffix, suffix_len) == 0;
}

void SplitTrimWhitespace(const std::string &s, std::string &prefix,
                         std::string &core, std::string &suffix) {
    std::size_t start = 0;
    while (start < s.size()) {
        if (IsAsciiWhitespace(s[start])) {
            ++start;
        } else if (s.size() - start >= kFullwidthSpaceLen &&
                   s.compare(start, kFullwidthSpaceLen, kFullwidthSpace,
                             kFullwidthSpaceLen) == 0) {
            start += kFullwidthSpaceLen;
        } else {
            break;
        }
    }
    std::size_t end = s.size();
    while (end > start) {
        if (IsAsciiWhitespace(s[end - 1])) {
            --end;
        } else if (end - start >= kFullwidthSpaceLen &&
                   s.compare(end - kFullwidthSpaceLen, kFullwidthSpaceLen,
                             kFullwidthSpace, kFullwidthSpaceLen) == 0) {
            end -= kFullwidthSpaceLen;
        } else {
            break;
        }
    }
    prefix.assign(s, 0, start);
    core.assign(s, start, end - start);
    suffix.assign(s, end, s.size() - end);
}

bool UnwrapLenticularBrackets(const std::string &s, std::string &inner) {
    if (s.size() <= kBracketLen * 2u) return false;
    if (!StartsWith(s, kLeftBracket, kBracketLen) ||
        !EndsWith(s, kRightBracket, kBracketLen)) {
        return false;
    }
    std::string candidate = s.substr(kBracketLen, s.size() - kBracketLen * 2u);
    if (candidate.empty() ||
        candidate.find(kRightBracket) != std::string::npos) {
        return false;
    }
    inner = candidate;
    return true;
}

std::string WrapLenticularIfNeeded(const std::string &s) {
    std::string existing_inner;
    if (UnwrapLenticularBrackets(s, existing_inner)) {
        return s;
    }
    std::string wrapped;
    wrapped.reserve(kBracketLen * 2u + s.size());
    wrapped.append(kLeftBracket, kBracketLen);
    wrapped.append(s);
    wrapped.append(kRightBracket, kBracketLen);
    return wrapped;
}

std::string StripShiftControls(const std::string &s) {
    if (s.find(kUtf8ShiftOut) == std::string::npos &&
        s.find(kUtf8ShiftIn) == std::string::npos) {
        return s;
    }
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != kUtf8ShiftOut && s[i] != kUtf8ShiftIn) {
            out.push_back(s[i]);
        }
    }
    return out;
}

bool FindInMap(const std::unordered_map<std::string, std::string> &table,
               const std::string &key, std::string &out) {
    if (table.empty() || key.empty()) return false;
    std::unordered_map<std::string, std::string>::const_iterator it =
        table.find(key);
    if (it == table.end() || it->second.empty()) return false;
    out = it->second;
    return true;
}

enum ControlKind {
    CTRL_NONE = 0,
    CTRL_COLOR = 1, // #rrggbb
    CTRL_SPEED = 2, // !s<n>, !sd
    CTRL_WAIT = 4,  // !w<n>, !d<n>
    CTRL_CLICK = 8, // @, \ (mid-line or trailing)
    CTRL_EOL_SLASH = 16 // trailing /
};

ControlKind MatchInlineControlAt(const std::string &s, std::size_t pos,
                                 bool allow_eol_slash, std::size_t &len) {
    len = 0;
    if (pos >= s.size()) return CTRL_NONE;
    char c = s[pos];
    if (c == '#' && pos + 7u <= s.size()) {
        bool all_hex = true;
        for (std::size_t i = 1; i < 7u; ++i) {
            if (!IsHexDigit(s[pos + i])) {
                all_hex = false;
                break;
            }
        }
        if (all_hex) {
            len = 7u;
            return CTRL_COLOR;
        }
    } else if (c == '!' && pos + 2u < s.size()) {
        char kind = s[pos + 1u];
        if (kind == 's') {
            if (s[pos + 2u] == 'd') {
                len = 3u;
                return CTRL_SPEED;
            }
            if (IsAsciiDigit(s[pos + 2u])) {
                std::size_t j = pos + 2u;
                while (j < s.size() && IsAsciiDigit(s[j])) ++j;
                len = j - pos;
                return CTRL_SPEED;
            }
        } else if ((kind == 'w' || kind == 'd') && IsAsciiDigit(s[pos + 2u])) {
            std::size_t j = pos + 2u;
            while (j < s.size() && IsAsciiDigit(s[j])) ++j;
            len = j - pos;
            return CTRL_WAIT;
        }
    } else if (c == '@' || c == '\\') {
        len = 1u;
        return CTRL_CLICK;
    } else if (allow_eol_slash && c == '/' && pos + 1u == s.size()) {
        len = 1u;
        return CTRL_EOL_SLASH;
    }
    return CTRL_NONE;
}

unsigned int DetectControlMask(const std::string &s) {
    unsigned int mask = 0u;
    std::size_t i = 0;
    while (i < s.size()) {
        std::size_t len = 0;
        ControlKind kind = MatchInlineControlAt(s, i, true, len);
        if (kind != CTRL_NONE) {
            mask |= static_cast<unsigned int>(kind);
            i += len;
        } else {
            ++i;
        }
    }
    return mask;
}

bool MatchTrailingControlEnd(const std::string &s, std::size_t end,
                             std::size_t &start, bool allow_slash) {
    if (end == 0) return false;
    char last = s[end - 1u];
    if (last == '@' || last == '\\' || last == '\n' || last == '\r') {
        start = end - 1u;
        return true;
    }
    if (allow_slash && last == '/') {
        start = end - 1u;
        return true;
    }
    if (end >= 3u && s[end - 3u] == '!' && s[end - 2u] == 's' &&
        s[end - 1u] == 'd') {
        start = end - 3u;
        return true;
    }
    if (IsAsciiDigit(last)) {
        std::size_t j = end;
        while (j > 0 && IsAsciiDigit(s[j - 1u])) --j;
        if (j >= 2u && s[j - 2u] == '!' &&
            (s[j - 1u] == 's' || s[j - 1u] == 'w' || s[j - 1u] == 'd')) {
            start = j - 2u;
            return true;
        }
    }
    if (end >= 7u && s[end - 7u] == '#') {
        bool all_hex = true;
        for (std::size_t i = end - 6u; i < end; ++i) {
            if (!IsHexDigit(s[i])) {
                all_hex = false;
                break;
            }
        }
        if (all_hex) {
            start = end - 7u;
            return true;
        }
    }
    return false;
}

struct OutputSegment {
    enum Kind {
        SEG_TEXT = 0,
        SEG_CONTROL = 1,
        SEG_NATIVE_BRACKET_OPEN = 2,
        SEG_NATIVE_BRACKET_CLOSE = 3
    };
    Kind kind;
    std::string text;

    OutputSegment(Kind k, const std::string &t) : kind(k), text(t) {}
};

void AppendSegment(std::vector<OutputSegment> &segs, OutputSegment::Kind kind,
                   const std::string &text) {
    if (text.empty()) return;
    if (kind == OutputSegment::SEG_TEXT && !segs.empty() &&
        segs.back().kind == OutputSegment::SEG_TEXT) {
        segs.back().text.append(text);
        return;
    }
    segs.push_back(OutputSegment(kind, text));
}

void AppendControlRun(std::vector<OutputSegment> &segs, const std::string &s) {
    if (!s.empty()) {
        segs.push_back(OutputSegment(OutputSegment::SEG_CONTROL, s));
    }
}

// Splits a translated string into text and control segments, promoting ONLY
// control token classes that also existed in `matched_source`. This keeps
// tag-preserving translations working while ensuring literal '!', '/', '@'
// inside ordinary translations stay safely inside \x0E...\x0F text spans.
void AppendTranslatedForSource(std::vector<OutputSegment> &segs,
                               const std::string &matched_source,
                               const std::string &translated) {
    const unsigned int allowed_mask = DetectControlMask(matched_source);
    if (allowed_mask == 0u) {
        AppendSegment(segs, OutputSegment::SEG_TEXT, translated);
        return;
    }
    std::size_t i = 0;
    std::size_t plain_start = 0;
    while (i < translated.size()) {
        std::size_t len = 0;
        ControlKind kind = MatchInlineControlAt(
            translated, i, (allowed_mask & CTRL_EOL_SLASH) != 0u, len);
        if (kind != CTRL_NONE &&
            (allowed_mask & static_cast<unsigned int>(kind)) != 0u) {
            if (i > plain_start) {
                AppendSegment(segs, OutputSegment::SEG_TEXT,
                              translated.substr(plain_start, i - plain_start));
            }
            AppendControlRun(segs, translated.substr(i, len));
            i += len;
            plain_start = i;
        } else {
            ++i;
        }
    }
    if (plain_start < translated.size()) {
        AppendSegment(segs, OutputSegment::SEG_TEXT,
                      translated.substr(plain_start));
    }
}

struct Token {
    bool is_control;
    ControlKind ctrl_kind;
    std::string text;

    Token(bool ctrl, ControlKind ck, const std::string &t)
        : is_control(ctrl), ctrl_kind(ck), text(t) {}
};

std::vector<Token> TokenizeControls(const std::string &s,
                                    unsigned int split_mask) {
    std::vector<Token> tokens;
    std::size_t i = 0;
    std::size_t plain_start = 0;
    while (i < s.size()) {
        std::size_t len = 0;
        ControlKind kind = MatchInlineControlAt(s, i, false, len);
        if (kind != CTRL_NONE &&
            (split_mask & static_cast<unsigned int>(kind)) != 0u) {
            if (i > plain_start) {
                tokens.push_back(
                    Token(false, CTRL_NONE, s.substr(plain_start, i - plain_start)));
            }
            tokens.push_back(Token(true, kind, s.substr(i, len)));
            i += len;
            plain_start = i;
        } else {
            ++i;
        }
    }
    if (plain_start < s.size()) {
        tokens.push_back(Token(false, CTRL_NONE, s.substr(plain_start)));
    }
    return tokens;
}

bool SplitLeadingBracketTag(const std::string &s, bool &is_lenticular,
                            std::string &open_tok, std::string &inner,
                            std::string &close_tok, std::string &rest) {
    if (s.empty()) return false;
    if (s[0] == '[') {
        for (std::size_t i = 1; i < s.size(); ++i) {
            char c = s[i];
            if (c == ']') {
                if (i == 1) return false;
                is_lenticular = false;
                open_tok = "[";
                inner = s.substr(1, i - 1);
                close_tok = "]";
                rest = s.substr(i + 1);
                return true;
            }
            if (c == '[' || c == '@' || c == '\\' || c == '\n' || c == '\r') {
                return false;
            }
        }
        return false;
    }
    if (StartsWith(s, kLeftBracket, kBracketLen)) {
        std::size_t pos = kBracketLen;
        while (pos < s.size()) {
            if (s.size() - pos >= kBracketLen &&
                s.compare(pos, kBracketLen, kRightBracket, kBracketLen) == 0) {
                if (pos == kBracketLen) return false;
                is_lenticular = true;
                open_tok.assign(kLeftBracket, kBracketLen);
                inner = s.substr(kBracketLen, pos - kBracketLen);
                close_tok.assign(kRightBracket, kBracketLen);
                rest = s.substr(pos + kBracketLen);
                return true;
            }
            if (s.size() - pos >= kBracketLen &&
                s.compare(pos, kBracketLen, kLeftBracket, kBracketLen) == 0) {
                return false;
            }
            char c = s[pos];
            if (c == '@' || c == '\\' || c == '\n' || c == '\r') {
                return false;
            }
            ++pos;
        }
    }
    return false;
}

bool ResolveWithRubyFallback(const TextHookTable &table,
                             const std::string &text,
                             std::string &translated) {
    if (text.empty() || table.IsTranslatedOutput(text)) return false;
    if (table.ResolveText(text, translated) && translated != text) {
        return true;
    }
    if (text.find('(') != std::string::npos &&
        text.find('/') != std::string::npos) {
        std::string stripped = StripOnsRuby(text);
        if (stripped != text && !stripped.empty() &&
            !table.IsTranslatedOutput(stripped) &&
            table.ResolveText(stripped, translated) && translated != stripped) {
            return true;
        }
    }
    return false;
}

// Rewrites a dialogue body (no leading speaker tag, no trailing controls).
bool RewriteDialogueChunk(TextHookTable &table, const std::string &chunk,
                          std::vector<OutputSegment> &out_segs) {
    if (chunk.empty() || table.IsTranslatedOutput(chunk)) return false;

    std::string translated;
    if (ResolveWithRubyFallback(table, chunk, translated)) {
        table.RecordTranslatedOutput(translated);
        AppendTranslatedForSource(out_segs, chunk, translated);
        return true;
    }

    // Peel leading and trailing style controls (#rrggbb, !s<n>, !sd).
    std::size_t lead_end = 0;
    while (lead_end < chunk.size()) {
        std::size_t len = 0;
        ControlKind kind = MatchInlineControlAt(chunk, lead_end, false, len);
        if (kind == CTRL_COLOR || kind == CTRL_SPEED) {
            lead_end += len;
        } else {
            break;
        }
    }
    std::size_t trail_start = chunk.size();
    while (trail_start > lead_end) {
        std::size_t ctrl_start = 0;
        if (MatchTrailingControlEnd(chunk, trail_start, ctrl_start, false) &&
            ctrl_start >= lead_end) {
            std::size_t check_len = 0;
            ControlKind k =
                MatchInlineControlAt(chunk, ctrl_start, false, check_len);
            if ((k == CTRL_COLOR || k == CTRL_SPEED) &&
                ctrl_start + check_len == trail_start) {
                trail_start = ctrl_start;
                continue;
            }
        }
        break;
    }

    if (lead_end > 0 || trail_start < chunk.size()) {
        std::string inner = chunk.substr(lead_end, trail_start - lead_end);
        if (!inner.empty() && ResolveWithRubyFallback(table, inner, translated)) {
            table.RecordTranslatedOutput(translated);
            AppendControlRun(out_segs, chunk.substr(0, lead_end));
            AppendTranslatedForSource(out_segs, inner, translated);
            AppendControlRun(out_segs, chunk.substr(trail_start));
            return true;
        }
    }

    // Coarse split around mid-line @, \, !w<n>, !d<n>.
    const unsigned int wait_mask = CTRL_WAIT | CTRL_CLICK;
    std::vector<Token> coarse = TokenizeControls(chunk, wait_mask);
    if (coarse.size() > 1u) {
        bool any_changed = false;
        std::vector<OutputSegment> rebuilt;
        for (std::size_t i = 0; i < coarse.size(); ++i) {
            if (coarse[i].is_control) {
                AppendControlRun(rebuilt, coarse[i].text);
                continue;
            }
            std::vector<OutputSegment> sub_segs;
            if (RewriteDialogueChunk(table, coarse[i].text, sub_segs)) {
                any_changed = true;
                for (std::size_t j = 0; j < sub_segs.size(); ++j) {
                    AppendSegment(rebuilt, sub_segs[j].kind, sub_segs[j].text);
                }
            } else {
                // Keep untranslated inline controls outside text spans.
                std::vector<Token> sub_tokens =
                    TokenizeControls(coarse[i].text, CTRL_COLOR | CTRL_SPEED);
                for (std::size_t j = 0; j < sub_tokens.size(); ++j) {
                    AppendSegment(rebuilt,
                                  sub_tokens[j].is_control
                                      ? OutputSegment::SEG_CONTROL
                                      : OutputSegment::SEG_TEXT,
                                  sub_tokens[j].text);
                }
            }
        }
        if (any_changed) {
            for (std::size_t i = 0; i < rebuilt.size(); ++i) {
                AppendSegment(out_segs, rebuilt[i].kind, rebuilt[i].text);
            }
            return true;
        }
        return false;
    }

    // Fine split around inline #rrggbb and !s<n>/!sd.
    std::vector<Token> fine = TokenizeControls(chunk, CTRL_COLOR | CTRL_SPEED);
    if (fine.size() > 1u) {
        bool any_changed = false;
        std::vector<OutputSegment> rebuilt;
        for (std::size_t i = 0; i < fine.size(); ++i) {
            if (fine[i].is_control) {
                AppendControlRun(rebuilt, fine[i].text);
                continue;
            }
            std::string sub_trans;
            if (ResolveWithRubyFallback(table, fine[i].text, sub_trans)) {
                any_changed = true;
                table.RecordTranslatedOutput(sub_trans);
                AppendTranslatedForSource(rebuilt, fine[i].text, sub_trans);
            } else {
                AppendSegment(rebuilt, OutputSegment::SEG_TEXT, fine[i].text);
            }
        }
        if (any_changed) {
            for (std::size_t i = 0; i < rebuilt.size(); ++i) {
                AppendSegment(out_segs, rebuilt[i].kind, rebuilt[i].text);
            }
            return true;
        }
    }

    return false;
}

bool IsAllAscii(const std::string &s) {
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (static_cast<unsigned char>(s[i]) >= 0x80u) return false;
    }
    return true;
}

bool RewriteSpeakerTagInner(TextHookTable &table, const std::string &inner,
                            std::string &out, std::size_t &param_offset) {
    param_offset = std::string::npos;
    if (inner.empty() || table.IsTranslatedOutput(inner)) return false;

    std::string translated;
    if (table.ResolveSpeaker(inner, translated)) {
        std::string unwrapped;
        if (UnwrapLenticularBrackets(translated, unwrapped)) {
            translated = unwrapped;
        }
        if (!translated.empty() && translated != inner) {
            table.RecordTranslatedOutput(translated);
            table.RecordTranslatedOutput(WrapLenticularIfNeeded(translated));
            out = translated;
            return true;
        }
    }

    const std::size_t delim = inner.find_first_of("/|");
    if (delim != std::string::npos && delim > 0) {
        std::string name = inner.substr(0, delim);
        std::string params = inner.substr(delim);
        if (!table.IsTranslatedOutput(name) &&
            table.ResolveSpeaker(name, translated)) {
            std::string unwrapped;
            if (UnwrapLenticularBrackets(translated, unwrapped)) {
                translated = unwrapped;
            }
            if (!translated.empty() && translated != name) {
                table.RecordTranslatedOutput(translated);
                table.RecordTranslatedOutput(WrapLenticularIfNeeded(translated));
                param_offset = translated.size();
                out = translated + params;
                return true;
            }
        }
    }
    return false;
}

bool FindRawLeadingTagSpan(const char *raw, std::size_t raw_len,
                           std::size_t start_offset,
                           const Coding2UTF16 *coding,
                           bool expect_lenticular,
                           std::size_t &raw_close_end,
                           std::size_t &raw_param_delim) {
    raw_close_end = 0;
    raw_param_delim = std::string::npos;
    if (!raw || !coding || start_offset >= raw_len) return false;
    if (!expect_lenticular) {
        if (raw[start_offset] != '[') return false;
        std::size_t i = start_offset + 1u;
        while (i < raw_len) {
            char c = raw[i];
            if (c == ']') {
                raw_close_end = i + 1u;
                return true;
            }
            unsigned char b = static_cast<unsigned char>(c);
            if (b > 0x80u && b != 0xFFu &&
                !coding->isHalfwidthKatakana(b) && i + 1u < raw_len) {
                i += 2u;
                continue;
            }
            if ((c == '/' || c == '|') &&
                raw_param_delim == std::string::npos) {
                raw_param_delim = i;
            }
            ++i;
        }
        return false;
    }

    if (start_offset + 2u > raw_len ||
        raw[start_offset] != Coding2UTF16::bracket[0] ||
        raw[start_offset + 1u] != Coding2UTF16::bracket[1]) {
        return false;
    }
    std::size_t i = start_offset + 2u;
    while (i + 1u < raw_len) {
        if (raw[i] == Coding2UTF16::bracket[2] &&
            raw[i + 1u] == Coding2UTF16::bracket[3]) {
            raw_close_end = i + 2u;
            return true;
        }
        unsigned char b = static_cast<unsigned char>(raw[i]);
        if (b > 0x80u && b != 0xFFu &&
            !coding->isHalfwidthKatakana(b) && i + 1u < raw_len) {
            i += 2u;
        } else {
            ++i;
        }
    }
    return false;
}

struct RewriteMeta {
    bool body_changed;
    bool tag_only_changed;
    bool has_leading_tag;
    bool leading_tag_changed;
    bool leading_tag_is_lenticular;
    bool translated_tag_has_params;
    std::size_t leading_pre_ctrl_len;
    std::size_t leading_tag_param_seg_index;
    std::size_t leading_tag_end_seg_index;

    RewriteMeta()
        : body_changed(false),
          tag_only_changed(false),
          has_leading_tag(false),
          leading_tag_changed(false),
          leading_tag_is_lenticular(false),
          translated_tag_has_params(false),
          leading_pre_ctrl_len(0),
          leading_tag_param_seg_index(0),
          leading_tag_end_seg_index(0) {}
};

std::string FlattenSegmentsToUtf8(const std::vector<OutputSegment> &segs) {
    std::string out;
    std::size_t total = 0;
    for (std::size_t i = 0; i < segs.size(); ++i) total += segs[i].text.size();
    out.reserve(total);
    for (std::size_t i = 0; i < segs.size(); ++i) {
        out.append(segs[i].text);
    }
    return out;
}

std::string FrameSegmentsForScript(const std::vector<OutputSegment> &segs,
                                   const Coding2UTF16 *coding) {
    if (!coding || coding->force_utf8) {
        std::string out;
        for (std::size_t i = 0; i < segs.size(); ++i) {
            out.append(segs[i].kind == OutputSegment::SEG_TEXT
                           ? StripShiftControls(segs[i].text)
                           : segs[i].text);
        }
        return out;
    }

    std::string out;
    for (std::size_t i = 0; i < segs.size(); ++i) {
        const OutputSegment &seg = segs[i];
        if (seg.kind == OutputSegment::SEG_NATIVE_BRACKET_OPEN) {
            out.push_back(Coding2UTF16::bracket[0]);
            out.push_back(Coding2UTF16::bracket[1]);
        } else if (seg.kind == OutputSegment::SEG_NATIVE_BRACKET_CLOSE) {
            out.push_back(Coding2UTF16::bracket[2]);
            out.push_back(Coding2UTF16::bracket[3]);
        } else if (seg.kind == OutputSegment::SEG_CONTROL) {
            out.append(seg.text);
        } else {
            std::string clean = StripShiftControls(seg.text);
            if (!clean.empty()) {
                out.push_back(kUtf8ShiftOut);
                out.append(clean);
                out.push_back(kUtf8ShiftIn);
            }
        }
    }
    return out;
}

bool RewriteDialogueStructured(TextHookTable &table,
                               const std::string &utf8_line,
                               bool preserve_native_lenticular,
                               std::vector<OutputSegment> &segs,
                               RewriteMeta &meta) {
    meta = RewriteMeta();
    segs.clear();

    if (!table.HasTextMappings() || utf8_line.empty()) return false;
    if (table.IsTranslatedOutput(utf8_line)) return false;

    // Step 1: Exact full-line match (tag-preserving translation).
    std::string full_translated;
    if (ResolveWithRubyFallback(table, utf8_line, full_translated)) {
        table.RecordTranslatedOutput(full_translated);
        bool orig_is_lent = false;
        std::string o_open, o_inner, o_close, o_rest;
        bool trans_is_lent = false;
        std::string t_open, t_inner, t_close, t_rest;
        if (preserve_native_lenticular &&
            SplitLeadingBracketTag(utf8_line, orig_is_lent, o_open, o_inner,
                                   o_close, o_rest) &&
            orig_is_lent &&
            SplitLeadingBracketTag(full_translated, trans_is_lent, t_open,
                                   t_inner, t_close, t_rest) &&
            trans_is_lent) {
            segs.push_back(
                OutputSegment(OutputSegment::SEG_NATIVE_BRACKET_OPEN, t_open));
            AppendSegment(segs, OutputSegment::SEG_TEXT, t_inner);
            segs.push_back(
                OutputSegment(OutputSegment::SEG_NATIVE_BRACKET_CLOSE, t_close));
            AppendTranslatedForSource(segs, o_rest, t_rest);
        } else {
            AppendTranslatedForSource(segs, utf8_line, full_translated);
        }
        meta.body_changed = true;
        return true;
    }

    // Step 2: Peel trailing controls (@, \, /, !w<n>, !d<n>, !s<n>, !sd, #rrggbb).
    std::size_t body_end = utf8_line.size();
    bool allow_slash = true;
    while (body_end > 0) {
        std::size_t ctrl_start = 0;
        if (MatchTrailingControlEnd(utf8_line, body_end, ctrl_start,
                                    allow_slash)) {
            char c = utf8_line[ctrl_start];
            if (c != '\n' && c != '\r') {
                // Only allow '/' at the very end (before optional \r/\n).
                allow_slash = false;
            }
            body_end = ctrl_start;
            continue;
        }
        break;
    }

    const std::string body = utf8_line.substr(0, body_end);
    const std::string trailing = utf8_line.substr(body_end);

    if (body.empty()) return false;
    if (table.IsTranslatedOutput(body)) return false;

    // Step 3: Try full body match before splitting leading speaker tags
    // (supports tables keyed on "【アリス】おはよう").
    std::string body_translated;
    if (body_end < utf8_line.size() &&
        ResolveWithRubyFallback(table, body, body_translated)) {
        table.RecordTranslatedOutput(body_translated);
        bool orig_is_lent = false;
        std::string o_open, o_inner, o_close, o_rest;
        bool trans_is_lent = false;
        std::string t_open, t_inner, t_close, t_rest;
        if (preserve_native_lenticular &&
            SplitLeadingBracketTag(body, orig_is_lent, o_open, o_inner,
                                   o_close, o_rest) &&
            orig_is_lent &&
            SplitLeadingBracketTag(body_translated, trans_is_lent, t_open,
                                   t_inner, t_close, t_rest) &&
            trans_is_lent) {
            segs.push_back(
                OutputSegment(OutputSegment::SEG_NATIVE_BRACKET_OPEN, t_open));
            AppendSegment(segs, OutputSegment::SEG_TEXT, t_inner);
            segs.push_back(
                OutputSegment(OutputSegment::SEG_NATIVE_BRACKET_CLOSE, t_close));
            AppendTranslatedForSource(segs, o_rest, t_rest);
        } else {
            AppendTranslatedForSource(segs, body, body_translated);
        }
        AppendControlRun(segs, trailing);
        meta.body_changed = true;
        return true;
    }

    // Step 4: Check leading speaker tag [tag] or 【tag】 (possibly preceded
    // by leading style controls like #rrggbb).
    std::size_t pre_ctrl_end = 0;
    while (pre_ctrl_end < body.size()) {
        std::size_t len = 0;
        ControlKind kind = MatchInlineControlAt(body, pre_ctrl_end, false, len);
        if (kind == CTRL_COLOR || kind == CTRL_SPEED || kind == CTRL_WAIT) {
            pre_ctrl_end += len;
        } else {
            break;
        }
    }

    const std::string pre_ctrl = body.substr(0, pre_ctrl_end);
    const std::string after_pre_ctrl = body.substr(pre_ctrl_end);

    bool is_lenticular = false;
    std::string open_tok, tag_inner, close_tok, rest;
    if (SplitLeadingBracketTag(after_pre_ctrl, is_lenticular, open_tok,
                               tag_inner, close_tok, rest)) {
        std::string new_inner = tag_inner;
        std::size_t param_offset = std::string::npos;
        bool tag_changed =
            RewriteSpeakerTagInner(table, tag_inner, new_inner, param_offset);

        std::vector<OutputSegment> rest_segs;
        bool rest_changed = RewriteDialogueChunk(table, rest, rest_segs);

        if (tag_changed || rest_changed) {
            meta.has_leading_tag = true;
            meta.leading_tag_changed = tag_changed;
            meta.leading_tag_is_lenticular = is_lenticular;
            meta.leading_pre_ctrl_len = pre_ctrl.size();

            AppendControlRun(segs, pre_ctrl);
            if (is_lenticular && preserve_native_lenticular) {
                segs.push_back(OutputSegment(
                    OutputSegment::SEG_NATIVE_BRACKET_OPEN, open_tok));
            } else if (!is_lenticular) {
                AppendControlRun(segs, open_tok);
            } else {
                AppendSegment(segs, OutputSegment::SEG_TEXT, open_tok);
            }

            if (!tag_changed) {
                // Keep unchanged tag unframed in fallback paths; legacy
                // RewriteScriptDialogueLine emits the raw original tag bytes.
                AppendControlRun(segs, tag_inner);
            } else if (!is_lenticular) {
                // Preserve "/params" or "|params" outside \x0E...\x0F spans.
                std::size_t split_pos = param_offset;
                if (split_pos == std::string::npos) {
                    const std::size_t delim = new_inner.find_first_of("/|");
                    if (delim != std::string::npos &&
                        IsAllAscii(new_inner.substr(delim))) {
                        split_pos = delim;
                    }
                }
                if (split_pos != std::string::npos) {
                    AppendSegment(segs, OutputSegment::SEG_TEXT,
                                  new_inner.substr(0, split_pos));
                    meta.translated_tag_has_params =
                        (param_offset != std::string::npos);
                    meta.leading_tag_param_seg_index = segs.size();
                    AppendControlRun(segs, new_inner.substr(split_pos));
                } else {
                    AppendSegment(segs, OutputSegment::SEG_TEXT, new_inner);
                }
            } else {
                AppendSegment(segs, OutputSegment::SEG_TEXT, new_inner);
            }

            if (is_lenticular && preserve_native_lenticular) {
                segs.push_back(OutputSegment(
                    OutputSegment::SEG_NATIVE_BRACKET_CLOSE, close_tok));
            } else if (!is_lenticular) {
                AppendControlRun(segs, close_tok);
            } else {
                AppendSegment(segs, OutputSegment::SEG_TEXT, close_tok);
            }

            meta.leading_tag_end_seg_index = segs.size();

            if (rest_changed) {
                for (std::size_t i = 0; i < rest_segs.size(); ++i) {
                    AppendSegment(segs, rest_segs[i].kind, rest_segs[i].text);
                }
                meta.body_changed = true;
            } else {
                if (!rest.empty()) {
                    AppendSegment(segs, OutputSegment::SEG_TEXT, rest);
                }
                meta.tag_only_changed = true;
            }
            AppendControlRun(segs, trailing);
            return true;
        }
        return false;
    }

    // Step 5: Rewrite body chunk (leading/inline controls, mid-line @/\/!w/!d,
    // ruby stripping fallback).
    std::vector<OutputSegment> chunk_segs;
    if (RewriteDialogueChunk(table, body, chunk_segs)) {
        for (std::size_t i = 0; i < chunk_segs.size(); ++i) {
            AppendSegment(segs, chunk_segs[i].kind, chunk_segs[i].text);
        }
        AppendControlRun(segs, trailing);
        meta.body_changed = true;
        return true;
    }

    return false;
}

} // namespace

TextHookTable::TextHookTable() : active_(false), font_priority_(false) {}

void TextHookTable::Clear() {
    active_ = false;
    font_priority_ = false;
    speakers_.clear();
    by_id_.clear();
    by_text_.clear();
    translated_outputs_.clear();
}

bool TextHookTable::Load(const std::uint8_t *data, std::size_t size) {
    Clear();
    if (!data || size < 16u || size > kMaxPayloadBytes) return false;
    if (std::memcmp(data, kMagic, sizeof(kMagic)) != 0) return false;

    const std::uint32_t version = ReadU32LE(data + 8u);
    const std::uint32_t flags = ReadU32LE(data + 12u);
    if (version != kFormatVersion) return false;

    std::size_t offset = 16u;
    std::unordered_map<std::string, std::string> speakers;
    std::unordered_map<std::string, std::string> by_id;
    std::unordered_map<std::string, std::string> by_text;

    std::unordered_map<std::string, std::string> *targets[3] = {
        &speakers, &by_id, &by_text
    };

    for (int s = 0; s < 3; ++s) {
        if (size - offset < 4u) {
            Clear();
            return false;
        }
        const std::uint32_t count = ReadU32LE(data + offset);
        offset += 4u;
        if (count > kMaxSectionEntries ||
            static_cast<std::size_t>(count) > (size - offset) / 8u) {
            Clear();
            return false;
        }
        targets[s]->reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            if (size - offset < 4u) {
                Clear();
                return false;
            }
            const std::uint32_t key_len = ReadU32LE(data + offset);
            offset += 4u;
            if (key_len > kMaxStringBytes || size - offset < key_len) {
                Clear();
                return false;
            }
            std::string key(reinterpret_cast<const char *>(data + offset),
                            key_len);
            offset += key_len;

            if (size - offset < 4u) {
                Clear();
                return false;
            }
            const std::uint32_t val_len = ReadU32LE(data + offset);
            offset += 4u;
            if (val_len > kMaxStringBytes || size - offset < val_len) {
                Clear();
                return false;
            }
            std::string val(reinterpret_cast<const char *>(data + offset),
                            val_len);
            offset += val_len;

            if (!key.empty()) {
                (*targets[s])[key] = val;
            }
        }
    }

    if (offset != size) {
        Clear();
        return false;
    }

    speakers_.swap(speakers);
    by_id_.swap(by_id);
    by_text_.swap(by_text);
    font_priority_ = (flags & kFlagFontPriority) != 0u;
    active_ = font_priority_ || !speakers_.empty() || !by_id_.empty() ||
              !by_text_.empty();
    return true;
}

bool TextHookTable::ResolveById(const std::string &id, std::string &out) const {
    if (!active_ || id.empty()) return false;
    return FindInMap(by_id_, id, out);
}

bool TextHookTable::ResolveTextCore(const std::string &utf8,
                                    std::string &out) const {
    if (utf8.empty()) return false;
    if (FindInMap(by_text_, utf8, out)) return true;
    if (FindInMap(speakers_, utf8, out)) return true;

    std::string inner;
    if (UnwrapLenticularBrackets(utf8, inner)) {
        std::string translated;
        if (FindInMap(speakers_, inner, translated) ||
            FindInMap(by_text_, inner, translated)) {
            out = WrapLenticularIfNeeded(translated);
            return true;
        }
    } else if (!speakers_.empty()) {
        std::string wrapped = WrapLenticularIfNeeded(utf8);
        std::string translated;
        if (FindInMap(speakers_, wrapped, translated)) {
            std::string unwrapped;
            out = UnwrapLenticularBrackets(translated, unwrapped) ? unwrapped
                                                                  : translated;
            return true;
        }
    }
    return false;
}

bool TextHookTable::ResolveSpeakerCore(const std::string &utf8,
                                       std::string &out) const {
    if (utf8.empty()) return false;
    if (FindInMap(speakers_, utf8, out)) return true;
    if (FindInMap(by_text_, utf8, out)) return true;

    std::string inner;
    if (UnwrapLenticularBrackets(utf8, inner)) {
        std::string translated;
        if (FindInMap(speakers_, inner, translated) ||
            FindInMap(by_text_, inner, translated)) {
            out = WrapLenticularIfNeeded(translated);
            return true;
        }
    } else if (!speakers_.empty()) {
        std::string wrapped = WrapLenticularIfNeeded(utf8);
        std::string translated;
        if (FindInMap(speakers_, wrapped, translated)) {
            std::string unwrapped;
            out = UnwrapLenticularBrackets(translated, unwrapped) ? unwrapped
                                                                  : translated;
            return true;
        }
    }
    return false;
}

bool TextHookTable::ResolveText(const std::string &utf8,
                                std::string &out) const {
    if (!HasTextMappings() || utf8.empty()) return false;
    if (ResolveTextCore(utf8, out)) return true;

    std::string prefix, core, suffix;
    SplitTrimWhitespace(utf8, prefix, core, suffix);
    if (core.empty() || core.size() == utf8.size()) return false;

    std::string translated;
    if (!ResolveTextCore(core, translated)) return false;
    out.clear();
    out.reserve(prefix.size() + translated.size() + suffix.size());
    out.append(prefix);
    out.append(translated);
    out.append(suffix);
    return true;
}

bool TextHookTable::ResolveSpeaker(const std::string &utf8,
                                   std::string &out) const {
    if (!HasTextMappings() || utf8.empty()) return false;
    if (ResolveSpeakerCore(utf8, out)) return true;

    std::string prefix, core, suffix;
    SplitTrimWhitespace(utf8, prefix, core, suffix);
    if (core.empty() || core.size() == utf8.size()) return false;

    std::string translated;
    if (!ResolveSpeakerCore(core, translated)) return false;
    out.clear();
    out.reserve(prefix.size() + translated.size() + suffix.size());
    out.append(prefix);
    out.append(translated);
    out.append(suffix);
    return true;
}

void TextHookTable::InsertTranslatedOutput(const std::string &utf8) {
    if (utf8.empty()) return;
    translated_outputs_.insert(utf8);
}

void TextHookTable::RecordTranslatedOutput(const std::string &utf8) {
    if (utf8.empty()) return;
    InsertTranslatedOutput(utf8);

    std::string prefix, core, suffix;
    SplitTrimWhitespace(utf8, prefix, core, suffix);
    if (!core.empty() && core.size() != utf8.size()) {
        InsertTranslatedOutput(core);
    }

    std::string inner;
    if (UnwrapLenticularBrackets(core, inner)) {
        InsertTranslatedOutput(inner);
    }
}

bool TextHookTable::IsTranslatedOutput(const std::string &utf8) const {
    if (translated_outputs_.empty() || utf8.empty()) return false;
    if (translated_outputs_.find(utf8) != translated_outputs_.end()) {
        return true;
    }
    std::string prefix, core, suffix;
    SplitTrimWhitespace(utf8, prefix, core, suffix);
    if (!core.empty() && core.size() != utf8.size() &&
        translated_outputs_.find(core) != translated_outputs_.end()) {
        return true;
    }
    return false;
}

bool TextHookTable::RewriteDialogueLine(const std::string &utf8_line,
                                        std::string &out) {
    std::vector<OutputSegment> segs;
    RewriteMeta meta;
    if (!RewriteDialogueStructured(*this, utf8_line, false, segs, meta)) {
        return false;
    }
    out = FlattenSegmentsToUtf8(segs);
    if (out == utf8_line) return false;
    RecordTranslatedOutput(out);
    return true;
}

bool TextHookTable::RewriteScriptDialogueLine(const char *raw_script_line,
                                              const Coding2UTF16 *coding,
                                              bool zenkakko_flag,
                                              std::string &out) {
    if (!HasTextMappings() || !raw_script_line || !raw_script_line[0]) {
        return false;
    }
    if (std::strchr(raw_script_line, kUtf8ShiftOut) != NULL) {
        return false;
    }

    const std::size_t raw_len = std::strlen(raw_script_line);
    const bool force_utf8 = !coding || coding->force_utf8;
    const std::string utf8_line =
        force_utf8 ? std::string(raw_script_line, raw_len)
                   : DecodeScriptBytesToUtf8(raw_script_line, raw_len, coding);

    const bool raw_has_native_lenticular =
        !force_utf8 && raw_len >= 2u &&
        raw_script_line[0] == Coding2UTF16::bracket[0] &&
        raw_script_line[1] == Coding2UTF16::bracket[1];
    const bool preserve_native_lenticular =
        !force_utf8 && (zenkakko_flag || raw_has_native_lenticular);

    std::vector<OutputSegment> segs;
    RewriteMeta meta;
    if (!RewriteDialogueStructured(*this, utf8_line, preserve_native_lenticular,
                                   segs, meta)) {
        return false;
    }

    const std::string flat_utf8 = FlattenSegmentsToUtf8(segs);
    if (flat_utf8 == utf8_line) return false;
    RecordTranslatedOutput(flat_utf8);

    if (!force_utf8 && meta.has_leading_tag) {
        std::size_t raw_close_end = 0;
        std::size_t raw_param_delim = std::string::npos;
        if (FindRawLeadingTagSpan(raw_script_line, raw_len,
                                  meta.leading_pre_ctrl_len, coding,
                                  meta.leading_tag_is_lenticular,
                                  raw_close_end, raw_param_delim) &&
            raw_close_end > 0) {
            if (!meta.leading_tag_changed) {
                // Unchanged leading speaker tag: emit original raw bytes
                // without \x0E...\x0F framing so *pretext split/comparisons
                // receive exact native bytes, and frame only the rewritten tail.
                std::vector<OutputSegment> tail_segs(
                    segs.begin() + meta.leading_tag_end_seg_index, segs.end());
                out.assign(raw_script_line, raw_close_end);
                out.append(FrameSegmentsForScript(tail_segs, coding));
                return true;
            }

            if (meta.tag_only_changed ||
                (meta.translated_tag_has_params &&
                 raw_param_delim != std::string::npos &&
                 raw_param_delim < raw_close_end)) {
                if (meta.translated_tag_has_params &&
                    raw_param_delim != std::string::npos &&
                    raw_param_delim < raw_close_end) {
                    std::vector<OutputSegment> head_segs(
                        segs.begin(),
                        segs.begin() + meta.leading_tag_param_seg_index);
                    out = FrameSegmentsForScript(head_segs, coding);
                    out.append(raw_script_line + raw_param_delim,
                               raw_close_end - raw_param_delim);
                } else {
                    std::vector<OutputSegment> tag_segs(
                        segs.begin(),
                        segs.begin() + meta.leading_tag_end_seg_index);
                    out = FrameSegmentsForScript(tag_segs, coding);
                }

                if (meta.tag_only_changed) {
                    out.append(raw_script_line + raw_close_end,
                               raw_len - raw_close_end);
                } else {
                    std::vector<OutputSegment> tail_segs(
                        segs.begin() + meta.leading_tag_end_seg_index,
                        segs.end());
                    out.append(FrameSegmentsForScript(tail_segs, coding));
                }
                return true;
            }
        }
    }

    out = FrameSegmentsForScript(segs, coding);
    return true;
}

bool TextHookTable::TranslatePlainForScript(const char *raw_script_text,
                                            const Coding2UTF16 *coding,
                                            bool allow_backslash_newline,
                                            std::string &out) {
    if (!HasTextMappings() || !raw_script_text || !raw_script_text[0]) {
        return false;
    }
    if (std::strchr(raw_script_text, kUtf8ShiftOut) != NULL) {
        return false;
    }

    const std::size_t raw_len = std::strlen(raw_script_text);
    const bool force_utf8 = !coding || coding->force_utf8;
    const std::string utf8 =
        force_utf8 ? std::string(raw_script_text, raw_len)
                   : DecodeScriptBytesToUtf8(raw_script_text, raw_len, coding);
    if (utf8.empty() || IsTranslatedOutput(utf8)) return false;

    std::string translated;
    if (ResolveText(utf8, translated) && translated != utf8) {
        RecordTranslatedOutput(translated);
        const bool preserve_bs = allow_backslash_newline &&
                                 utf8.find('\\') != std::string::npos;
        out = FramePlainUtf8ForScript(translated, force_utf8, preserve_bs);
        return true;
    }

    // Fallback: line-by-line translation for multi-line strsp/logsp strings.
    bool has_newline = utf8.find('\n') != std::string::npos ||
                       (allow_backslash_newline &&
                        utf8.find('\\') != std::string::npos);
    if (!has_newline) return false;

    bool any_changed = false;
    std::string rebuilt;
    std::size_t pos = 0;
    while (pos < utf8.size()) {
        std::size_t end = pos;
        while (end < utf8.size() && utf8[end] != '\n' &&
               (!allow_backslash_newline || utf8[end] != '\\')) {
            ++end;
        }
        std::string line = utf8.substr(pos, end - pos);
        std::string line_trans;
        if (!line.empty() && !IsTranslatedOutput(line) &&
            ResolveText(line, line_trans) && line_trans != line) {
            any_changed = true;
            RecordTranslatedOutput(line_trans);
            rebuilt.append(FramePlainUtf8ForScript(line_trans, force_utf8,
                                                   false));
        } else if (!line.empty()) {
            rebuilt.append(FramePlainUtf8ForScript(line, force_utf8, false));
        }
        if (end < utf8.size()) {
            rebuilt.push_back(utf8[end]);
            pos = end + 1u;
        } else {
            pos = end;
        }
    }
    if (!any_changed) return false;
    out = rebuilt;
    return true;
}

std::string DecodeScriptBytesToUtf8(const char *data, std::size_t len,
                                    const Coding2UTF16 *coding) {
    if (!data || len == 0) return std::string();
    if (!coding || coding->force_utf8) return std::string(data, len);

    const bool sjis_mode = coding->isHalfwidthKatakana(0xA1u);
    std::string out;
    out.reserve(len + len / 2u);

    bool in_utf8 = false;
    std::size_t i = 0;
    while (i < len) {
        unsigned char b0 = static_cast<unsigned char>(data[i]);
        if (b0 == static_cast<unsigned char>(kUtf8ShiftOut)) {
            in_utf8 = true;
            ++i;
            continue;
        }
        if (b0 == static_cast<unsigned char>(kUtf8ShiftIn)) {
            in_utf8 = false;
            ++i;
            continue;
        }
        if (in_utf8 || b0 < 0x80u) {
            out.push_back(static_cast<char>(b0));
            ++i;
            continue;
        }
        if (coding->isHalfwidthKatakana(b0)) {
            uint16_t unicode = static_cast<uint16_t>(b0 - 0xA0u + 0xFF60u);
            unsigned char utf8_buf[4] = {0, 0, 0, 0};
            int n = coding->convUTF16ToUTF8(utf8_buf, unicode);
            out.append(reinterpret_cast<const char *>(utf8_buf),
                       static_cast<std::size_t>(n));
            ++i;
            continue;
        }
        if (i + 1u < len) {
            unsigned char b1 = static_cast<unsigned char>(data[i + 1u]);
            bool valid_pair = false;
            if (sjis_mode) {
                valid_pair =
                    ((b0 >= 0x81u && b0 <= 0x9Fu) ||
                     (b0 >= 0xE0u && b0 <= 0xFCu)) &&
                    (b1 >= 0x40u && b1 <= 0xFCu && b1 != 0x7Fu);
            } else {
                valid_pair = (b0 >= 0x81u && b0 <= 0xFEu) &&
                             (b1 >= 0x40u && b1 <= 0xFEu && b1 != 0x7Fu);
            }
            if (valid_pair) {
                uint16_t index =
                    static_cast<uint16_t>((static_cast<unsigned int>(b0) << 8u) |
                                          static_cast<unsigned int>(b1));
                uint16_t unicode = coding->conv2UTF16(index);
                if (unicode != 0u && unicode != 0xFFFFu) {
                    unsigned char utf8_buf[4] = {0, 0, 0, 0};
                    int n = coding->convUTF16ToUTF8(utf8_buf, unicode);
                    out.append(reinterpret_cast<const char *>(utf8_buf),
                               static_cast<std::size_t>(n));
                }
                i += 2u;
                continue;
            }
        }
        // Fallback for stray high bytes.
        if ((b0 & 0xE0u) == 0xA0u || (b0 & 0xE0u) == 0xC0u) {
            uint16_t unicode = static_cast<uint16_t>(b0 - 0xA0u + 0xFF60u);
            unsigned char utf8_buf[4] = {0, 0, 0, 0};
            int n = coding->convUTF16ToUTF8(utf8_buf, unicode);
            out.append(reinterpret_cast<const char *>(utf8_buf),
                       static_cast<std::size_t>(n));
        } else {
            out.push_back(static_cast<char>(b0));
        }
        ++i;
    }
    return out;
}

std::string FramePlainUtf8ForScript(const std::string &utf8, bool force_utf8,
                                    bool preserve_backslash_newline) {
    std::string clean = StripShiftControls(utf8);
    if (force_utf8 || clean.empty()) return clean;

    std::string out;
    out.reserve(clean.size() + 4u);
    std::size_t pos = 0;
    while (pos < clean.size()) {
        std::size_t end = pos;
        while (end < clean.size() && clean[end] != '\n' &&
               (!preserve_backslash_newline || clean[end] != '\\')) {
            ++end;
        }
        if (end > pos) {
            out.push_back(kUtf8ShiftOut);
            out.append(clean, pos, end - pos);
            out.push_back(kUtf8ShiftIn);
        }
        if (end < clean.size()) {
            out.push_back(clean[end]);
            pos = end + 1u;
        } else {
            pos = end;
        }
    }
    return out;
}

std::string StripOnsRuby(const std::string &utf8) {
    if (utf8.find('(') == std::string::npos ||
        utf8.find('/') == std::string::npos) {
        return utf8;
    }
    std::string out;
    out.reserve(utf8.size());
    std::size_t i = 0;
    while (i < utf8.size()) {
        if (utf8[i] == '(') {
            std::size_t slash_pos = std::string::npos;
            std::size_t j = i + 1u;
            bool valid = false;
            while (j < utf8.size()) {
                char c = utf8[j];
                if (c == ')') {
                    valid = (slash_pos != std::string::npos &&
                             slash_pos > i + 1u && j > slash_pos + 1u);
                    break;
                }
                if (c == '(' || c == '@' || c == '\\' || c == '\n' || c == '\r') {
                    break;
                }
                if (c == '/' && slash_pos == std::string::npos) {
                    slash_pos = j;
                }
                ++j;
            }
            if (valid) {
                out.append(utf8, i + 1u, slash_pos - (i + 1u));
                i = j + 1u;
                continue;
            }
        }
        out.push_back(utf8[i]);
        ++i;
    }
    return out;
}

#if defined(WEB)
bool LoadFromWebHost(TextHookTable &table);
#endif

} // namespace OnsTextHook

#if defined(WEB)

// Explicit Web boundary: reads optional pre-validated RTXTTHK1 translation
// table bytes from Module['_textHookBytes'] supplied by the browser host.
// Uses cross-realm-safe ArrayBuffer.isView and ArrayBuffer detection.
EM_JS(int, onsyuri_web_text_hook_byte_length, (), {
    var raw = (typeof Module !== 'undefined') ? Module['_textHookBytes'] : null;
    if (!raw || typeof raw.byteLength !== 'number') return 0;
    var isView = ArrayBuffer.isView(raw);
    var isBuf = !isView && (raw instanceof ArrayBuffer || Object.prototype.toString.call(raw) === '[object ArrayBuffer]');
    if (!isView && !isBuf) return 0;
    if (raw.byteLength < 0 || raw.byteLength > 67108864) return -1;
    return raw.byteLength | 0;
});

EM_JS(int, onsyuri_web_text_hook_copy_bytes, (unsigned char *dst, int capacity), {
    var raw = (typeof Module !== 'undefined') ? Module['_textHookBytes'] : null;
    if (!raw || typeof raw.byteLength !== 'number') return 0;
    var view = null;
    if (ArrayBuffer.isView(raw)) {
        view = new Uint8Array(raw.buffer, raw.byteOffset, raw.byteLength);
    } else if (raw instanceof ArrayBuffer || Object.prototype.toString.call(raw) === '[object ArrayBuffer]') {
        view = new Uint8Array(raw);
    }
    if (!view || view.byteLength <= 0 || view.byteLength > capacity) return 0;
    HEAPU8.set(view, dst);
    return view.byteLength | 0;
});

extern "C" EMSCRIPTEN_KEEPALIVE int onsyuri_host_text_hook_abi() {
    return 1;
}

namespace OnsTextHook {

bool LoadFromWebHost(TextHookTable &table) {
    const int len = onsyuri_web_text_hook_byte_length();
    if (len <= 0 || static_cast<std::size_t>(len) > kMaxPayloadBytes) {
        return false;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(len));
    const int copied = onsyuri_web_text_hook_copy_bytes(&bytes[0], len);
    if (copied != len) {
        return false;
    }
    return table.Load(&bytes[0], bytes.size());
}

} // namespace OnsTextHook

#endif

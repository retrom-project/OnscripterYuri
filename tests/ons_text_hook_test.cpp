/* -*- C++ -*-
 *
 *  ons_text_hook_test.cpp - Standalone host C++11 unit tests for OnsTextHook
 */

#include "ons_text_hook.h"
#include "coding2utf16.h"
#include "sjis2utf16.h"
#include "gbk2utf16.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

void PushU32LE(std::vector<std::uint8_t> &buf, std::uint32_t v) {
    buf.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 24u) & 0xFFu));
}

void PushSection(std::vector<std::uint8_t> &buf,
                 const std::vector<std::pair<std::string, std::string> > &entries) {
    PushU32LE(buf, static_cast<std::uint32_t>(entries.size()));
    for (std::size_t i = 0; i < entries.size(); ++i) {
        PushU32LE(buf, static_cast<std::uint32_t>(entries[i].first.size()));
        buf.insert(buf.end(), entries[i].first.begin(), entries[i].first.end());
        PushU32LE(buf, static_cast<std::uint32_t>(entries[i].second.size()));
        buf.insert(buf.end(), entries[i].second.begin(), entries[i].second.end());
    }
}

std::vector<std::uint8_t> BuildPayload(
    std::uint32_t flags,
    const std::vector<std::pair<std::string, std::string> > &speakers,
    const std::vector<std::pair<std::string, std::string> > &by_id,
    const std::vector<std::pair<std::string, std::string> > &by_text,
    std::uint32_t version = OnsTextHook::kFormatVersion) {
    std::vector<std::uint8_t> buf;
    const char magic[8] = {'R', 'T', 'X', 'T', 'T', 'H', 'K', '1'};
    buf.insert(buf.end(), magic, magic + 8);
    PushU32LE(buf, version);
    PushU32LE(buf, flags);
    PushSection(buf, speakers);
    PushSection(buf, by_id);
    PushSection(buf, by_text);
    return buf;
}

std::string EncodeUtf8ToCoding(const std::string &utf8, Coding2UTF16 *coding) {
    std::string out;
    const char *p = utf8.c_str();
    const char *end = p + utf8.size();
    while (p < end) {
        unsigned char b = static_cast<unsigned char>(*p);
        if (b < 0x80u) {
            out.push_back(*p++);
            continue;
        }
        unsigned short u16 = coding->convUTF8ToUTF16(&p);
        if (u16 >= 0xFF61u && u16 <= 0xFF9Fu && coding->isHalfwidthKatakana(0xA1u)) {
            out.push_back(static_cast<char>(u16 - 0xFF60u + 0xA0u));
            continue;
        }
        uint16_t coded = coding->convUTF162Coding(u16);
        assert(coded != 0u);
        out.push_back(static_cast<char>((coded >> 8u) & 0xFFu));
        out.push_back(static_cast<char>(coded & 0xFFu));
    }
    return out;
}

void TestBinaryParsingAndErrorBounds() {
    OnsTextHook::TextHookTable table;

    // Empty / invalid inputs.
    assert(!table.Load(NULL, 0));
    assert(!table.IsActive());
    std::uint8_t tiny[8] = {'R', 'T', 'X', 'T', 'T', 'H', 'K', '1'};
    assert(!table.Load(tiny, sizeof(tiny)));

    // Empty valid payload with flags = 0.
    std::vector<std::pair<std::string, std::string> > empty;
    std::vector<std::uint8_t> empty_payload = BuildPayload(0u, empty, empty, empty);
    assert(table.Load(&empty_payload[0], empty_payload.size()));
    assert(!table.IsActive());
    assert(!table.FontPriority());
    assert(!table.HasTextMappings());

    // Font-priority only payload (flags bit 0 = 1).
    std::vector<std::uint8_t> fp_only =
        BuildPayload(OnsTextHook::kFlagFontPriority, empty, empty, empty);
    assert(table.Load(&fp_only[0], fp_only.size()));
    assert(table.IsActive());
    assert(table.FontPriority());
    assert(!table.HasTextMappings());

    // Bad magic.
    std::vector<std::uint8_t> bad_magic = fp_only;
    bad_magic[7] = '2';
    assert(!table.Load(&bad_magic[0], bad_magic.size()));
    assert(!table.IsActive());

    // Bad version.
    std::vector<std::uint8_t> bad_ver = BuildPayload(0u, empty, empty, empty, 2u);
    assert(!table.Load(&bad_ver[0], bad_ver.size()));

    // Trailing garbage.
    std::vector<std::uint8_t> trailing = fp_only;
    trailing.push_back(0x00u);
    assert(!table.Load(&trailing[0], trailing.size()));

    // Truncated payload.
    assert(!table.Load(&fp_only[0], fp_only.size() - 1u));

    // Overflowing count in section.
    std::vector<std::uint8_t> bad_count = fp_only;
    bad_count[16] = 0xFFu;
    bad_count[17] = 0xFFu;
    bad_count[18] = 0xFFu;
    bad_count[19] = 0x7Fu;
    assert(!table.Load(&bad_count[0], bad_count.size()));

    // Oversized payload limit (> 64 MiB).
    assert(!table.Load(&fp_only[0], OnsTextHook::kMaxPayloadBytes + 1u));

    // Oversized string length (> kMaxStringBytes).
    std::vector<std::uint8_t> bad_strlen;
    const char magic[8] = {'R', 'T', 'X', 'T', 'T', 'H', 'K', '1'};
    bad_strlen.insert(bad_strlen.end(), magic, magic + 8);
    PushU32LE(bad_strlen, 1u);
    PushU32LE(bad_strlen, 0u);
    PushU32LE(bad_strlen, 1u); // 1 speaker
    PushU32LE(bad_strlen, OnsTextHook::kMaxStringBytes + 1u);
    PushU32LE(bad_strlen, 0u);
    assert(!table.Load(&bad_strlen[0], bad_strlen.size()));

    // Valid populated payload with empty key ignored.
    std::vector<std::pair<std::string, std::string> > speakers;
    speakers.push_back(std::make_pair("", "ignored"));
    speakers.push_back(std::make_pair("アリス", "爱丽丝"));
    speakers.push_back(std::make_pair("【ボブ】", "【鲍勃】"));

    std::vector<std::pair<std::string, std::string> > by_id;
    by_id.push_back(std::make_pair("line_001", "第一行"));

    std::vector<std::pair<std::string, std::string> > by_text;
    by_text.push_back(std::make_pair("おはよう", "早上好"));

    std::vector<std::uint8_t> full =
        BuildPayload(OnsTextHook::kFlagFontPriority, speakers, by_id, by_text);
    assert(table.Load(&full[0], full.size()));
    assert(table.IsActive());
    assert(table.FontPriority());
    assert(table.HasTextMappings());
    assert(table.SpeakerCount() == 2u);
    assert(table.ByIdCount() == 1u);
    assert(table.ByTextCount() == 1u);

    std::string out;
    assert(table.ResolveById("line_001", out) && out == "第一行");
    assert(table.ResolveText("おはよう", out) && out == "早上好");
    assert(table.ResolveText("　おはよう  ", out) && out == "　早上好  ");
    assert(table.ResolveSpeaker("アリス", out) && out == "爱丽丝");
    assert(table.ResolveSpeaker("【アリス】", out) && out == "【爱丽丝】");
    assert(table.ResolveSpeaker("ボブ", out) && out == "鲍勃");
    assert(table.ResolveSpeaker("【ボブ】", out) && out == "【鲍勃】");
}

void TestDialogueRewriterAndTags() {
    std::vector<std::pair<std::string, std::string> > speakers;
    speakers.push_back(std::make_pair("アリス", "爱丽丝"));
    speakers.push_back(std::make_pair("ボブ", "鲍勃"));

    std::vector<std::pair<std::string, std::string> > by_id;
    std::vector<std::pair<std::string, std::string> > by_text;
    by_text.push_back(std::make_pair("おはよう", "早上好"));
    by_text.push_back(std::make_pair("こんにちは", "你好"));
    by_text.push_back(std::make_pair("元気？", "还好吗？"));
    by_text.push_back(std::make_pair("ちょっと", "稍微"));
    by_text.push_back(std::make_pair("待って", "等等"));
    by_text.push_back(std::make_pair("よ", "呀"));
    by_text.push_back(std::make_pair("ゆっくり", "慢慢地"));
    by_text.push_back(std::make_pair("話すよ", "说哦"));
    by_text.push_back(std::make_pair("魔法を使うよ！", "要使用魔法了！"));
    by_text.push_back(std::make_pair("覚悟して！", "做好觉悟吧！"));
    by_text.push_back(std::make_pair("こんにちは(笑)", "你好(笑)"));
    by_text.push_back(std::make_pair("#ff0000危険だ！@", "#ff0000危险！@"));
    by_text.push_back(std::make_pair("【ボブ】ただいま", "【鲍勃】我回来了"));

    std::vector<std::uint8_t> payload = BuildPayload(0u, speakers, by_id, by_text);
    OnsTextHook::TextHookTable table;
    assert(table.Load(&payload[0], payload.size()));

    std::string out;

    // 1. Trailing @, \, / preservation.
    assert(table.RewriteDialogueLine("おはよう@", out) && out == "早上好@");
    assert(table.RewriteDialogueLine("おはよう\\", out) && out == "早上好\\");
    assert(table.RewriteDialogueLine("おはよう/", out) && out == "早上好/");

    // 2. Leading [tag], [tag/param], and [tag|param].
    assert(table.RewriteDialogueLine("[アリス]おはよう@", out) &&
           out == "[爱丽丝]早上好@");
    assert(table.RewriteDialogueLine("[アリス/voice01]おはよう\\", out) &&
           out == "[爱丽丝/voice01]早上好\\");
    assert(table.RewriteDialogueLine("[アリス|voice01]おはよう\\", out) &&
           out == "[爱丽丝|voice01]早上好\\");
    assert(table.RewriteDialogueLine("[アリス|]おはよう@", out) &&
           out == "[爱丽丝|]早上好@");
    assert(table.RewriteDialogueLine("[幻世|]おはよう@", out) &&
           out == "[幻世|]早上好@");
    assert(table.RewriteDialogueLine("[幻世|vo001]おはよう@", out) &&
           out == "[幻世|vo001]早上好@");

    // 3. Leading 【tag】 (both separated and full-line key).
    assert(table.RewriteDialogueLine("【アリス】おはよう@", out) &&
           out == "【爱丽丝】早上好@");
    assert(table.RewriteDialogueLine("【ボブ】ただいま\\", out) &&
           out == "【鲍勃】我回来了\\");

    // 4. Leading/trailing/inline #rrggbb and !s<n>/!sd.
    assert(table.RewriteDialogueLine("#ff0000おはよう#ffffff@", out) &&
           out == "#ff0000早上好#ffffff@");
    assert(table.RewriteDialogueLine("!s50ゆっくり!sd話すよ\\", out) &&
           out == "!s50慢慢地!sd说哦\\");

    // 5. Mid-line @, \, !w<n>, !d<n> segment-level fallback.
    assert(table.RewriteDialogueLine("おはよう@元気？\\", out) &&
           out == "早上好@还好吗？\\");
    assert(table.RewriteDialogueLine("ちょっと!w500待って!d200よ/", out) &&
           out == "稍微!w500等等!d200呀/");

    // 6. (base/ruby) fallback stripping (while preserving non-ruby parenthetical).
    assert(OnsTextHook::StripOnsRuby("(魔法/まほう)を使うよ！") == "魔法を使うよ！");
    assert(OnsTextHook::StripOnsRuby("こんにちは(笑)") == "こんにちは(笑)");
    assert(table.RewriteDialogueLine(
               "[アリス]#00ff00(魔法/まほう)を使うよ！!w300覚悟して！\\", out) &&
           out == "[爱丽丝]#00ff00要使用魔法了！!w300做好觉悟吧！\\");
    assert(table.RewriteDialogueLine("こんにちは(笑)@", out) &&
           out == "你好(笑)@");

    // 7. Tag-preserving exact full-line match.
    assert(table.RewriteDialogueLine("#ff0000危険だ！@", out) &&
           out == "#ff0000危险！@");

    // 8. Untranslated line returns false.
    assert(!table.RewriteDialogueLine("翻訳されない文@", out));
}

void TestFramingAndEncodingRoundTrip() {
    SJIS2UTF16 sjis;
    sjis.init();

    // Test SJIS decode including halfwidth katakana (ｱﾘｽ = 0xB1 0xD8 0xBD) + ASCII.
    std::string sjis_hello = EncodeUtf8ToCoding("おはよう", &sjis);
    assert(OnsTextHook::DecodeScriptBytesToUtf8(sjis_hello.data(), sjis_hello.size(), &sjis) ==
           "おはよう");

    std::string sjis_hw = "A";
    sjis_hw.push_back(static_cast<char>(0xB1)); // ｱ U+FF71
    sjis_hw.push_back(static_cast<char>(0xD8)); // ﾘ U+FF98
    sjis_hw.push_back(static_cast<char>(0xBD)); // ｽ U+FF7D
    sjis_hw.append("!");
    assert(OnsTextHook::DecodeScriptBytesToUtf8(sjis_hw.data(), sjis_hw.size(), &sjis) ==
           "Aｱﾘｽ!");

    std::vector<std::pair<std::string, std::string> > speakers;
    speakers.push_back(std::make_pair("アリス", "爱丽丝"));

    std::vector<std::pair<std::string, std::string> > by_id;
    std::vector<std::pair<std::string, std::string> > by_text;
    by_text.push_back(std::make_pair("おはよう", "早上好! 1/2 @home"));
    by_text.push_back(std::make_pair("元気？", "还好吗？"));
    by_text.push_back(std::make_pair("#ff0000危険だ！@", "#ff0000危险！@"));
    by_text.push_back(std::make_pair("選択肢1", "选项一"));
    by_text.push_back(std::make_pair("選択肢2", "选项二"));

    std::vector<std::uint8_t> payload = BuildPayload(0u, speakers, by_id, by_text);
    OnsTextHook::TextHookTable table;
    assert(table.Load(&payload[0], payload.size()));

    // 1. SJIS dialogue line with trailing '/' -> '/' must be OUTSIDE \x0E...\x0F at end.
    std::string raw_slash = EncodeUtf8ToCoding("おはよう/", &sjis);
    std::string framed;
    assert(table.RewriteScriptDialogueLine(raw_slash.c_str(), &sjis, false, framed));
    std::string expected_slash;
    expected_slash.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_slash.append("早上好! 1/2 @home");
    expected_slash.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_slash.push_back('/');
    assert(framed == expected_slash);
    assert(framed[framed.size() - 1] == '/');

    // 2. SJIS leading 【アリス】 preserves native 2-byte SJIS 【 and 】 outside \x0E...\x0F.
    std::string raw_zenkakko = EncodeUtf8ToCoding("【アリス】元気？@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_zenkakko.c_str(), &sjis, true, framed));
    std::string expected_zenkakko;
    expected_zenkakko.push_back(Coding2UTF16::bracket[0]);
    expected_zenkakko.push_back(Coding2UTF16::bracket[1]);
    expected_zenkakko.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_zenkakko.append("爱丽丝");
    expected_zenkakko.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_zenkakko.push_back(Coding2UTF16::bracket[2]);
    expected_zenkakko.push_back(Coding2UTF16::bracket[3]);
    expected_zenkakko.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_zenkakko.append("还好吗？");
    expected_zenkakko.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_zenkakko.push_back('@');
    assert(framed == expected_zenkakko);

    // DecodeScriptBytesToUtf8 round-trip over framed string yields clean UTF-8.
    assert(OnsTextHook::DecodeScriptBytesToUtf8(framed.data(), framed.size(), &sjis) ==
           "【爱丽丝】还好吗？@");

    // 3. Tag-only translation keeps raw untranslated SJIS body untouched.
    std::string raw_tag_only = EncodeUtf8ToCoding("[アリス]未翻訳(漢字/かんじ)@", &sjis);
    std::string raw_tail = EncodeUtf8ToCoding("未翻訳(漢字/かんじ)@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_tag_only.c_str(), &sjis, false, framed));
    std::string expected_tag_only = "[";
    expected_tag_only.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_tag_only.append("爱丽丝");
    expected_tag_only.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_tag_only.append("]");
    expected_tag_only.append(raw_tail);
    assert(framed == expected_tag_only);

    // 4. Tag-preserving match promotes matched #rrggbb and @ outside \x0E...\x0F.
    std::string raw_tp = EncodeUtf8ToCoding("#ff0000危険だ！@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_tp.c_str(), &sjis, false, framed));
    std::string expected_tp = "#ff0000";
    expected_tp.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_tp.append("危险！");
    expected_tp.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_tp.push_back('@');
    assert(framed == expected_tp);

    // 5. TranslatePlainForScript handles single-line and multi-line strings,
    //    and skips strings already containing \x0E.
    std::string raw_choice = EncodeUtf8ToCoding("選択肢1\n選択肢2", &sjis);
    std::string framed_choice;
    assert(table.TranslatePlainForScript(raw_choice.c_str(), &sjis, false, framed_choice));
    std::string expected_choice;
    expected_choice.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_choice.append("选项一");
    expected_choice.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_choice.push_back('\n');
    expected_choice.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_choice.append("选项二");
    expected_choice.push_back(OnsTextHook::kUtf8ShiftIn);
    assert(framed_choice == expected_choice);

    // Already contains \x0E -> skipped!
    std::string ignored;
    assert(!table.TranslatePlainForScript(framed_choice.c_str(), &sjis, false, ignored));
    assert(!table.RewriteScriptDialogueLine(framed.c_str(), &sjis, false, ignored));

    // 6. force_utf8 mode emits raw UTF-8 without \x0E / \x0F.
    GBK2UTF16 utf8_coding;
    utf8_coding.force_utf8 = true;
    utf8_coding.init();
    std::string raw_utf8_out;
    assert(table.RewriteScriptDialogueLine("[アリス]元気？@", &utf8_coding, false, raw_utf8_out));
    assert(raw_utf8_out == "[爱丽丝]还好吗？@");
    assert(raw_utf8_out.find(OnsTextHook::kUtf8ShiftOut) == std::string::npos);
    assert(raw_utf8_out.find(OnsTextHook::kUtf8ShiftIn) == std::string::npos);

    // 7. GBK encoding round-trip.
    GBK2UTF16 gbk;
    gbk.init();
    std::string gbk_choice = EncodeUtf8ToCoding("选项一", &gbk);
    assert(OnsTextHook::DecodeScriptBytesToUtf8(gbk_choice.data(), gbk_choice.size(), &gbk) ==
           "选项一");
}

void TestPipeSpeakerTagsAndUnchangedTagFraming() {
    SJIS2UTF16 sjis;
    sjis.init();

    std::vector<std::pair<std::string, std::string> > speakers;
    speakers.push_back(std::make_pair("アリス", "爱丽丝"));
    speakers.push_back(std::make_pair("幻世", "幻世")); // identity mapping -> unchanged
    speakers.push_back(std::make_pair("ポ", "波"));     // SJIS 0x83 0x7C (2nd byte is '|')

    std::vector<std::pair<std::string, std::string> > by_id;
    std::vector<std::pair<std::string, std::string> > by_text;
    by_text.push_back(std::make_pair("おはよう", "早上好"));
    by_text.push_back(std::make_pair("元気？", "还好吗？"));

    std::vector<std::uint8_t> payload = BuildPayload(0u, speakers, by_id, by_text);
    OnsTextHook::TextHookTable table;
    assert(table.Load(&payload[0], payload.size()));

    std::string framed;

    // 1. Unchanged [幻世|] with translated body: raw SJIS tag emitted verbatim
    //    WITHOUT \x0E...\x0F so *pretext split $0,"|",$name,$voice stays intact.
    std::string raw_pipe_tag = EncodeUtf8ToCoding("[幻世|]", &sjis);
    std::string raw_pipe_line = raw_pipe_tag + EncodeUtf8ToCoding("おはよう@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_pipe_line.c_str(), &sjis, false, framed));
    std::string expected_pipe = raw_pipe_tag;
    expected_pipe.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_pipe.append("早上好");
    expected_pipe.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_pipe.push_back('@');
    assert(framed == expected_pipe);
    assert(framed.find(OnsTextHook::kUtf8ShiftOut) == raw_pipe_tag.size());
    assert(OnsTextHook::DecodeScriptBytesToUtf8(framed.data(), framed.size(), &sjis) ==
           "[幻世|]早上好@");

    // 2. Unchanged [未登録|vo001] with translated body -> no \x0E/\x0F in tag.
    std::string raw_unmapped_tag = EncodeUtf8ToCoding("[未登録|vo001]", &sjis);
    std::string raw_unmapped_line = raw_unmapped_tag + EncodeUtf8ToCoding("元気？\\", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_unmapped_line.c_str(), &sjis, false, framed));
    std::string expected_unmapped = raw_unmapped_tag;
    expected_unmapped.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_unmapped.append("还好吗？");
    expected_unmapped.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_unmapped.push_back('\\');
    assert(framed == expected_unmapped);

    // 3. Empty speaker before '|' ([|vo001]おはよう@) -> unchanged raw tag.
    std::string raw_empty_spk = "[|vo001]" + EncodeUtf8ToCoding("おはよう@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_empty_spk.c_str(), &sjis, false, framed));
    std::string expected_empty_spk = "[|vo001]";
    expected_empty_spk.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_empty_spk.append("早上好");
    expected_empty_spk.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_empty_spk.push_back('@');
    assert(framed == expected_empty_spk);

    // 4. Leading style control + unchanged [幻世|] tag.
    std::string raw_color_tag = "#ff0000" + raw_pipe_tag;
    std::string raw_color_line = raw_color_tag + EncodeUtf8ToCoding("おはよう@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_color_line.c_str(), &sjis, false, framed));
    std::string expected_color = raw_color_tag;
    expected_color.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_color.append("早上好");
    expected_color.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_color.push_back('@');
    assert(framed == expected_color);

    // 5. Unchanged lenticular 【幻世】 with translated body -> raw SJIS 【幻世】 preserved.
    std::string raw_lent_tag = EncodeUtf8ToCoding("【幻世】", &sjis);
    std::string raw_lent_line = raw_lent_tag + EncodeUtf8ToCoding("おはよう@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_lent_line.c_str(), &sjis, true, framed));
    std::string expected_lent = raw_lent_tag;
    expected_lent.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_lent.append("早上好");
    expected_lent.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_lent.push_back('@');
    assert(framed == expected_lent);

    // 6. Translated speaker with '|' param ([アリス|vo001] and [アリス|]):
    //    '|' and params stay OUTSIDE \x0E...\x0F!
    std::string raw_trans_pipe = EncodeUtf8ToCoding("[アリス|vo001]おはよう@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_trans_pipe.c_str(), &sjis, false, framed));
    std::string expected_trans_pipe = "[";
    expected_trans_pipe.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_trans_pipe.append("爱丽丝");
    expected_trans_pipe.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_trans_pipe.append("|vo001]");
    expected_trans_pipe.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_trans_pipe.append("早上好");
    expected_trans_pipe.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_trans_pipe.push_back('@');
    assert(framed == expected_trans_pipe);

    std::string raw_trans_pipe_empty = EncodeUtf8ToCoding("[アリス|]元気？@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_trans_pipe_empty.c_str(), &sjis, false, framed));
    std::string expected_trans_pipe_empty = "[";
    expected_trans_pipe_empty.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_trans_pipe_empty.append("爱丽丝");
    expected_trans_pipe_empty.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_trans_pipe_empty.append("|]");
    expected_trans_pipe_empty.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_trans_pipe_empty.append("还好吗？");
    expected_trans_pipe_empty.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_trans_pipe_empty.push_back('@');
    assert(framed == expected_trans_pipe_empty);

    // 7. Translated speaker with '|' param and untranslated body (tag_only_changed).
    std::string raw_tag_only_tail = EncodeUtf8ToCoding("未翻訳@", &sjis);
    std::string raw_tag_only_pipe = EncodeUtf8ToCoding("[アリス|vo002]", &sjis) + raw_tag_only_tail;
    assert(table.RewriteScriptDialogueLine(raw_tag_only_pipe.c_str(), &sjis, false, framed));
    std::string expected_tag_only_pipe = "[";
    expected_tag_only_pipe.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_tag_only_pipe.append("爱丽丝");
    expected_tag_only_pipe.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_tag_only_pipe.append("|vo002]");
    expected_tag_only_pipe.append(raw_tag_only_tail);
    assert(framed == expected_tag_only_pipe);

    // 8. Translated speaker with non-ASCII SJIS param after '|' ([アリス|笑顔]おはよう@):
    //    raw SJIS param bytes after '|' are preserved verbatim.
    std::string raw_sjis_param = EncodeUtf8ToCoding("|笑顔]", &sjis);
    std::string raw_non_ascii_param = EncodeUtf8ToCoding("[アリス", &sjis) + raw_sjis_param +
                                      EncodeUtf8ToCoding("おはよう@", &sjis);
    assert(table.RewriteScriptDialogueLine(raw_non_ascii_param.c_str(), &sjis, false, framed));
    std::string expected_non_ascii_param = "[";
    expected_non_ascii_param.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_non_ascii_param.append("爱丽丝");
    expected_non_ascii_param.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_non_ascii_param.append(raw_sjis_param);
    expected_non_ascii_param.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_non_ascii_param.append("早上好");
    expected_non_ascii_param.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_non_ascii_param.push_back('@');
    assert(framed == expected_non_ascii_param);

    // 9. SJIS 2-byte character whose trail byte is 0x7C ('|') inside speaker name:
    //    0x83 0x7C ('ポ') must NOT be mistaken for the '|' delimiter.
    std::string raw_7c_line = EncodeUtf8ToCoding("[ポ|vo003]おはよう@", &sjis);
    assert(raw_7c_line.size() >= 3u && static_cast<unsigned char>(raw_7c_line[2]) == 0x7Cu);
    assert(table.RewriteScriptDialogueLine(raw_7c_line.c_str(), &sjis, false, framed));
    std::string expected_7c = "[";
    expected_7c.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_7c.append("波");
    expected_7c.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_7c.append("|vo003]");
    expected_7c.push_back(OnsTextHook::kUtf8ShiftOut);
    expected_7c.append("早上好");
    expected_7c.push_back(OnsTextHook::kUtf8ShiftIn);
    expected_7c.push_back('@');
    assert(framed == expected_7c);
}

void TestDoubleTranslationGuardAndDeterminism() {
    std::vector<std::pair<std::string, std::string> > speakers;
    std::vector<std::pair<std::string, std::string> > by_id;
    std::vector<std::pair<std::string, std::string> > by_text;
    by_text.push_back(std::make_pair("おはよう", "早上好"));
    by_text.push_back(std::make_pair("早上好", "绝不能二次翻译"));
    by_text.push_back(std::make_pair("はい", "是"));
    by_text.push_back(std::make_pair("是", "绝不能二次翻译单字"));

    std::vector<std::uint8_t> payload = BuildPayload(0u, speakers, by_id, by_text);
    OnsTextHook::TextHookTable table;
    assert(table.Load(&payload[0], payload.size()));

    // First rewrite succeeds.
    std::string out1;
    assert(table.RewriteDialogueLine("おはよう@", out1) && out1 == "早上好@");

    // Feeding the translated output back is blocked by double-translation guard.
    std::string out2;
    assert(!table.RewriteDialogueLine(out1, out2));
    assert(!table.RewriteDialogueLine("早上好", out2));

    // Re-translating the original input MUST remain deterministic (WTXT / pretextgosub).
    std::string out3;
    assert(table.RewriteDialogueLine("おはよう@", out3) && out3 == out1);

    // Same check in force_utf8 mode including 1-character choices ("はい" -> "是").
    GBK2UTF16 utf8_coding;
    utf8_coding.force_utf8 = true;
    utf8_coding.init();
    std::string choice1;
    assert(table.TranslatePlainForScript("はい", &utf8_coding, false, choice1) &&
           choice1 == "是");
    std::string choice2;
    assert(!table.TranslatePlainForScript(choice1.c_str(), &utf8_coding, false, choice2));
}

void TestConvUtf8ToUtf16Safety() {
    GBK2UTF16 coding;
    coding.force_utf8 = true;
    coding.init();

    // 1-byte ASCII
    const char *p = "A";
    assert(coding.convUTF8ToUTF16(&p) == 0x0041u);
    assert(*p == '\0');

    // 2-byte UTF-8 (é = U+00E9)
    const char *p2 = "\xC3\xA9";
    assert(coding.convUTF8ToUTF16(&p2) == 0x00E9u);
    assert(*p2 == '\0');

    // 3-byte UTF-8 (中 = U+4E2D)
    const char *p3 = "\xE4\xB8\xAD";
    assert(coding.convUTF8ToUTF16(&p3) == 0x4E2Du);
    assert(*p3 == '\0');

    // 4-byte UTF-8 (😀 = U+1F600) -> consumes all 4 bytes, returns U+FFFD
    const char *p4 = "\xF0\x9F\x98\x80";
    assert(coding.convUTF8ToUTF16(&p4) == 0xFFFDu);
    assert(*p4 == '\0');

    // Truncated 3-byte sequence -> no OOB read, returns U+FFFD
    const char *p5 = "\xE4\xB8";
    assert(coding.convUTF8ToUTF16(&p5) == 0xFFFDu);
}

} // namespace

int main() {
    TestBinaryParsingAndErrorBounds();
    TestDialogueRewriterAndTags();
    TestFramingAndEncodingRoundTrip();
    TestPipeSpeakerTagsAndUnchangedTagFraming();
    TestDoubleTranslationGuardAndDeterminism();
    TestConvUtf8ToUtf16Safety();
    std::printf("All OnsTextHook C++11 unit tests passed!\n");
    return 0;
}

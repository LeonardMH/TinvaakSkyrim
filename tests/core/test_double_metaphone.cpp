// SPDX-License-Identifier: MIT
//
// Unit tests for tvk::phonetics::DoubleMetaphone.
//
// Expectations are written "PRIMARY/ALTERNATE" (both are always shown, so
// "NT/NT" means the word has no alternate encoding). Most words are the
// standard examples used to illustrate Double Metaphone's rules. Values marked
// "(derived)" were worked out by hand from the rules, because no published
// value was at hand.

#include <doctest/doctest.h>

#include "core/phonetics/double_metaphone.h"

#include <cstddef>
#include <limits>
#include <ostream>  // lets doctest print std::string_view in CAPTURE
#include <string>
#include <string_view>
#include <vector>

namespace {

using tvk::phonetics::DoubleMetaphone;
using tvk::phonetics::MetaphoneCodes;

std::string Codes(std::string_view word, std::size_t maxLength = 8) {
    const MetaphoneCodes codes = DoubleMetaphone(word, maxLength);
    return codes.primary + "/" + codes.alternate;
}

bool InCodeAlphabet(const std::string& code) {
    return code.find_first_not_of("0AFHJKLMNPRSTX") == std::string::npos;
}

}  // namespace

TEST_CASE("DoubleMetaphone: silent initial letters and initial X") {
    CHECK(Codes("Knight") == "NT/NT");
    CHECK(Codes("Gnome") == "NM/NM");
    CHECK(Codes("Wright") == "RT/RT");
    CHECK(Codes("Pneumonia") == "NMN/NMN");  // (derived)
    // PS- is silent; CH after a vowel-less start is X/K; "-ogy" ends J/K. (derived)
    CHECK(Codes("Psychology") == "SXLJ/SKLK");
    CHECK(Codes("Xavier") == "SF/SFR");
}

TEST_CASE("DoubleMetaphone: initial vowels, W and H") {
    CHECK(Codes("Edge") == "AJ/AJ");
    CHECK(Codes("Arnoff") == "ARNF/ARNF");
    CHECK(Codes("Arnow") == "ARN/ARNF");
    CHECK(Codes("Island") == "ALNT/ALNT");  // (derived)
    CHECK(Codes("Womo") == "AM/FM");
    CHECK(Codes("Wasserman") == "ASRMN/FSRMN");  // (derived)
    CHECK(Codes("Vasserman") == "FSRMN/FSRMN");  // (derived)
    CHECK(Codes("Hugh") == "H/H");
}

TEST_CASE("DoubleMetaphone: Germanic and Slavic spellings") {
    CHECK(Codes("Smith") == "SM0/XMT");
    CHECK(Codes("Schmidt") == "XMT/SMT");
    CHECK(Codes("Schneider") == "XNTR/SNTR");
    CHECK(Codes("Snider") == "SNTR/XNTR");
    CHECK(Codes("School") == "SKL/SKL");                  // (derived)
    CHECK(Codes("Schermerhorn") == "XRMRRN/SKRMRRN");     // (derived)
    CHECK(Codes("Bacher") == "PKR/PKR");                  // (derived)
    CHECK(Codes("Wachtler") == "AKTLR/FKTLR");            // (derived)
    CHECK(Codes("Wechsler") == "AKSLR/FKSLR");            // (derived)
    CHECK(Codes("Hochmeier") == "HKMR/HKMR");             // (derived)
    CHECK(Codes("Filipowicz") == "FLPTS/FLPFX");
    CHECK(Codes("Jankelowicz") == "JNKLTS/ANKLFX");
    CHECK(Codes("Czerny") == "SRN/XRN");
    CHECK(Codes("Zhao") == "J/J");
}

TEST_CASE("DoubleMetaphone: Spanish, Italian and French spellings") {
    CHECK(Codes("Jose") == "HS/HS");
    CHECK(Codes("Cabrillo") == "KPRL/KPR");
    CHECK(Codes("Gallegos") == "KLKS/KKS");
    CHECK(Codes("Tagliaro") == "TKLR/TLR");
    CHECK(Codes("Biaggi") == "PJ/PK");
    CHECK(Codes("Bellocchio") == "PLX/PLX");
    CHECK(Codes("Chianti") == "KNT/KNT");
    CHECK(Codes("Focaccia") == "FKX/FKX");     // (derived)
    CHECK(Codes("Bertucci") == "PRTX/PRTX");   // (derived)
    CHECK(Codes("Ghiradelli") == "JRTL/JRTL"); // (derived)
    CHECK(Codes("Rogier") == "RJ/RJR");        // (derived)
    CHECK(Codes("Resnais") == "RSN/RSNS");     // (derived)
    CHECK(Codes("Artois") == "ART/ARTS");      // (derived)
    CHECK(Codes("Breaux") == "PR/PR");         // (derived)
}

TEST_CASE("DoubleMetaphone: Greek CH and other CH readings") {
    CHECK(Codes("Chemistry") == "KMSTR/KMSTR");
    CHECK(Codes("Character") == "KRKTR/KRKTR");  // (derived)
    CHECK(Codes("Chorus") == "KRS/KRS");         // (derived)
    CHECK(Codes("Chore") == "XR/XR");            // (derived)
    CHECK(Codes("Orchestra") == "ARKSTR/ARKSTR");
    CHECK(Codes("Architect") == "ARKTKT/ARKTKT");
    CHECK(Codes("Church") == "XRX/XRK");
    CHECK(Codes("Michael") == "MKL/MXL");
    CHECK(Codes("Tichner") == "TXNR/TKNR");  // (derived)
    CHECK(Codes("Bach") == "PK/PK");         // (derived)
    CHECK(Codes("Loch") == "LK/LK");         // (derived)
}

TEST_CASE("DoubleMetaphone: C and CC") {
    CHECK(Codes("Caesar") == "SSR/SSR");
    CHECK(Codes("Bacchus") == "PKS/PKS");
    CHECK(Codes("Accident") == "AKSTNT/AKSTNT");
    CHECK(Codes("Succeed") == "SKST/SKST");  // (derived)
    CHECK(Codes("McClellan") == "MKLLN/MKLLN");
}

TEST_CASE("DoubleMetaphone: G, GH, GN and J") {
    CHECK(Codes("Tough") == "TF/TF");
    CHECK(Codes("Laugh") == "LF/LF");
    CHECK(Codes("Cough") == "KF/KF");             // (derived)
    CHECK(Codes("Bough") == "P/P");               // (derived)
    CHECK(Codes("Broughton") == "PRTN/PRTN");     // (derived)
    CHECK(Codes("McLaughlin") == "MKLFLN/MKLFLN"); // (derived)
    CHECK(Codes("Ghislane") == "JLN/JLN");
    CHECK(Codes("Edgar") == "ATKR/ATKR");
    CHECK(Codes("Agnes") == "AKNS/ANS");          // (derived)
    CHECK(Codes("Cagney") == "KKN/KKN");          // (derived)
    CHECK(Codes("Danger") == "TNJR/TNKR");        // (derived)
    CHECK(Codes("Josef") == "JSF/HSF");           // (derived)
}

TEST_CASE("DoubleMetaphone: TH, S, M, P and doubled letters") {
    // Some lists give TMSN for Thompson, but no rule drops the P after M;
    // the rules as described give TMPSN. (derived)
    CHECK(Codes("Thompson") == "TMPSN/TMPSN");
    CHECK(Codes("Thomas") == "TMS/TMS");    // (derived)
    CHECK(Codes("Thumail") == "0ML/TML");
    CHECK(Codes("Matthew") == "M0/MTF");    // (derived)
    CHECK(Codes("Sugar") == "XKR/SKR");     // (derived)
    CHECK(Codes("Dumb") == "TM/TM");
    CHECK(Codes("Thumb") == "0M/TM");       // (derived)
    CHECK(Codes("Campbell") == "KMPL/KMPL");
    CHECK(Codes("Raspberry") == "RSPR/RSPR");
}

TEST_CASE("DoubleMetaphone: empty and non-letter input") {
    const MetaphoneCodes empty = DoubleMetaphone("");
    CHECK(empty.primary.empty());
    CHECK(empty.alternate.empty());
    CHECK(Codes("!?., -'\"()[]") == "/");
    CHECK(Codes("12345") == "/");
    CHECK(Codes("\xC3\x87\xC3\xA9") == "/");  // UTF-8 bytes only, no ASCII letters
    CHECK(Codes("O'Brien") == Codes("OBrien"));
    CHECK(Codes("Sm1th") == Codes("Smth"));
}

TEST_CASE("DoubleMetaphone: case insensitive") {
    CHECK(Codes("SMITH") == "SM0/XMT");
    CHECK(Codes("smith") == "SM0/XMT");
    CHECK(Codes("sMiTh") == "SM0/XMT");
    CHECK(Codes("fus ro dah") == Codes("FUS RO DAH"));
}

TEST_CASE("DoubleMetaphone: maxLength truncation") {
    CHECK(Codes("Jankelowicz", 4) == "JNKL/ANKL");
    CHECK(Codes("Accident", 4) == "AKST/AKST");
    CHECK(Codes("Schermerhorn", 4) == "XRMR/SKRM");
    CHECK(Codes("Smith", 1) == "S/X");
    CHECK(Codes("Smith", 0) == "/");
    CHECK(Codes("Constantinople") == "KNSTNTNP/KNSTNTNP");  // default 8 (derived)
    CHECK(Codes("Constantinople", 20) == "KNSTNTNPL/KNSTNTNPL");
    CHECK(Codes("Filipowicz", std::numeric_limits<std::size_t>::max()) == "FLPTS/FLPFX");

    // A short limit gives exactly a prefix of the long encoding.
    const std::vector<std::string_view> words = {"Jankelowicz", "Schermerhorn", "Constantinople", "Gallegos",
                                                 "Wasserman", "McLaughlin", "Psychology", "Fus Ro Dah"};
    for (const std::string_view word : words) {
        const MetaphoneCodes full = DoubleMetaphone(word, 64);
        bool prefixes = true;
        for (std::size_t n = 0; n <= 10; ++n) {
            const MetaphoneCodes cut = DoubleMetaphone(word, n);
            prefixes = prefixes && cut.primary == full.primary.substr(0, n) &&
                       cut.alternate == full.alternate.substr(0, n);
        }
        CAPTURE(word);
        CHECK(prefixes);
    }
}

TEST_CASE("DoubleMetaphone: one-letter words") {
    CHECK(Codes("A") == "A/A");
    CHECK(Codes("Y") == "A/A");
    CHECK(Codes("B") == "P/P");
    CHECK(Codes("X") == "S/S");
    CHECK(Codes("J") == "J/A");
    CHECK(Codes("H") == "/");
    CHECK(Codes("W") == "/");
}

TEST_CASE("DoubleMetaphone: Dovahzul words") {
    // All values (derived).
    CHECK(Codes("Fus") == "FS/FS");
    CHECK(Codes("Ro") == "R/R");
    CHECK(Codes("Dah") == "T/T");
    CHECK(Codes("Yol") == "AL/AL");
    CHECK(Codes("Toor") == "TR/TR");
    CHECK(Codes("Shul") == "XL/XL");
    CHECK(Codes("Wuld") == "ALT/FLT");
    CHECK(Codes("Nah") == "N/N");
    CHECK(Codes("Kest") == "KST/KST");
    CHECK(Codes("Zun") == "SN/SN");
    CHECK(Codes("Haal") == "HL/HL");
    CHECK(Codes("Viik") == "FK/FK");

    // Whole shouts are treated as one word (spaces are skipped).
    CHECK(Codes("Fus Ro Dah") == "FSRT/FSRT");
    CHECK(Codes("Yol Toor Shul") == "ALTRXL/ALTRXL");
    CHECK(Codes("Wuld Nah Kest") == "ALTNKST/FLTNKST");
    CHECK(Codes("Zun Haal Viik") == "SNLFK/SNLFK");

    const std::vector<std::string_view> shouts = {"Fus Ro Dah", "Yol Toor Shul", "Wuld Nah Kest", "Zun Haal Viik"};
    for (const std::string_view shout : shouts) {
        const MetaphoneCodes first = DoubleMetaphone(shout);
        const MetaphoneCodes second = DoubleMetaphone(shout);
        CAPTURE(shout);
        CHECK_FALSE(first.primary.empty());
        CHECK_FALSE(first.alternate.empty());
        CHECK(first.primary == second.primary);
        CHECK(first.alternate == second.alternate);
    }
}

TEST_CASE("DoubleMetaphone: arbitrary letter sequences stay well formed") {
    std::size_t failures = 0;
    std::string firstFailure;
    auto probe = [&](const std::string& word, std::size_t maxLength) {
        const MetaphoneCodes codes = DoubleMetaphone(word, maxLength);
        const bool ok = codes.primary.size() <= maxLength && codes.alternate.size() <= maxLength &&
                        InCodeAlphabet(codes.primary) && InCodeAlphabet(codes.alternate);
        if (!ok && failures++ == 0) {
            firstFailure = word;
        }
    };

    // Every word of one to three letters.
    for (char a = 'A'; a <= 'Z'; ++a) {
        probe(std::string{a}, 8);
        for (char b = 'A'; b <= 'Z'; ++b) {
            probe(std::string{a, b}, 8);
            for (char c = 'A'; c <= 'Z'; ++c) {
                probe(std::string{a, b, c}, 8);
            }
        }
    }

    // Every four-letter word over the letters the rules look at most, with
    // short limits so truncation is exercised too.
    constexpr std::string_view kBusy = "ACEGHIJLMNORSTWXYZ";
    std::size_t limit = 0;
    for (const char a : kBusy) {
        for (const char b : kBusy) {
            for (const char c : kBusy) {
                for (const char d : kBusy) {
                    probe(std::string{a, b, c, d}, limit);
                    limit = (limit + 1) % 6;
                }
            }
        }
    }

    // Long, repetitive inputs scanned to the end.
    constexpr std::size_t kNoLimit = std::numeric_limits<std::size_t>::max();
    for (const std::string_view unit : {"C", "H", "W", "GH", "SCH", "WICZ", "CCH", "ACH", "TTH", "ZZ", "XX", "JJ"}) {
        std::string word;
        for (int i = 0; i < 500; ++i) {
            word.append(unit);
        }
        probe(word, kNoLimit);
        probe(word, 8);
    }

    INFO("first failing word: " << firstFailure);
    CHECK(failures == 0);
}

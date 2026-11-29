// SPDX-License-Identifier: MIT
//
// Double Metaphone phonetic encoding.
//
// The algorithm is Lawrence Philips' Double Metaphone ("The Double Metaphone
// Search Algorithm", C/C++ Users Journal, June 2000). This file is an
// independent implementation written from the published description of the
// algorithm's rules. It is not derived from any existing implementation.
//
// How it works: the word is reduced to uppercase ASCII letters and scanned left
// to right. At each position the rule for the current letter inspects nearby
// letters, appends sounds to the primary and/or alternate code, and reports how
// many letters it consumed (always at least one, so the scan always ends). The
// two codes only diverge where a spelling has two plausible pronunciations,
// typically an Anglicised one and a Germanic, Slavic or Romance one.
//
// Code alphabet: A (leading vowel), F, H, J, K, L, M, N, P, R, S, T,
// X ("sh"/"ch" as in "church") and 0 (zero, "th").

#include "core/phonetics/double_metaphone.h"

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace tvk::phonetics {
namespace {

using Offset = std::ptrdiff_t;

// The word with everything but ASCII letters removed, uppercased.
std::string LettersOnly(std::string_view word) {
    std::string letters;
    letters.reserve(word.size());
    for (const char c : word) {
        if (c >= 'A' && c <= 'Z') {
            letters.push_back(c);
        } else if (c >= 'a' && c <= 'z') {
            letters.push_back(static_cast<char>(c - 'a' + 'A'));
        }
    }
    return letters;
}

constexpr bool IsVowelLetter(char c) noexcept {
    switch (c) {
        case 'A':
        case 'E':
        case 'I':
        case 'O':
        case 'U':
        case 'Y':
            return true;
        default:
            return false;
    }
}

// Words containing W, K or CZ (which also covers "-witz") are treated as
// Slavic or Germanic, which switches off several Romance-language readings.
bool LooksSlavoGermanic(std::string_view letters) noexcept {
    return letters.find('W') != std::string_view::npos || letters.find('K') != std::string_view::npos ||
           letters.find("CZ") != std::string_view::npos;
}

class Encoder {
public:
    Encoder(std::string letters, std::size_t maxLength)
        : word_(std::move(letters)),
          size_(static_cast<Offset>(word_.size())),
          maxLength_(maxLength),
          slavoGermanic_(LooksSlavoGermanic(word_)) {}

    MetaphoneCodes Encode();

private:
    // ---- Looking at the word. All offsets are relative to the cursor. ----

    // Letter at cursor + rel, or '\0' outside the word.
    char Peek(Offset rel) const noexcept {
        const Offset i = pos_ + rel;
        return (i >= 0 && i < size_) ? word_[static_cast<std::size_t>(i)] : '\0';
    }

    // Letter at cursor + rel is one of `letters` (never true outside the word).
    bool PeekIn(Offset rel, std::string_view letters) const noexcept {
        const char c = Peek(rel);
        return c != '\0' && letters.find(c) != std::string_view::npos;
    }

    bool VowelAt(Offset rel) const noexcept { return IsVowelLetter(Peek(rel)); }

    // `text` occurs, entirely inside the word, starting at cursor + rel.
    bool Has(Offset rel, std::string_view text) const noexcept {
        const Offset start = pos_ + rel;
        if (start < 0 || start + static_cast<Offset>(text.size()) > size_) {
            return false;
        }
        return std::string_view(word_.data() + start, text.size()) == text;
    }

    bool HasAny(Offset rel, std::initializer_list<std::string_view> options) const noexcept {
        for (const std::string_view option : options) {
            if (Has(rel, option)) {
                return true;
            }
        }
        return false;
    }

    bool WordStartsWith(std::string_view prefix) const noexcept {
        return std::string_view(word_).starts_with(prefix);
    }

    bool WordEndsWith(std::string_view suffix) const noexcept { return std::string_view(word_).ends_with(suffix); }

    bool AtFirst() const noexcept { return pos_ == 0; }
    bool AtLast() const noexcept { return pos_ == size_ - 1; }
    bool PastEnd(Offset rel) const noexcept { return pos_ + rel >= size_; }

    // ---- Writing the codes. ----

    void Both(std::string_view sound) {
        primary_.append(sound);
        alternate_.append(sound);
    }

    void Split(std::string_view primarySound, std::string_view alternateSound) {
        primary_.append(primarySound);
        alternate_.append(alternateSound);
    }

    bool Full() const noexcept { return primary_.size() >= maxLength_ && alternate_.size() >= maxLength_; }

    // ---- Letter rules. Each returns the number of letters consumed. ----

    Offset Step();
    Offset Vowel();
    Offset Plain(std::string_view sound, char letter);
    Offset LetterC();
    Offset DigraphCH();
    Offset DoubleC();
    Offset LetterD();
    Offset LetterG();
    Offset DigraphGH();
    Offset DigraphGN();
    Offset LetterH();
    Offset LetterJ();
    Offset LetterL();
    Offset LetterM();
    Offset LetterP();
    Offset LetterR();
    Offset LetterS();
    Offset DigraphSC();
    Offset LetterT();
    Offset LetterW();
    Offset LetterX();
    Offset LetterZ();

    std::string word_;
    Offset size_;
    std::size_t maxLength_;
    bool slavoGermanic_;
    Offset pos_ = 0;
    std::string primary_;
    std::string alternate_;
};

MetaphoneCodes Encoder::Encode() {
    if (size_ == 0 || maxLength_ == 0) {
        return {};
    }

    if (HasAny(0, {"GN", "KN", "PN", "WR", "PS"})) {
        // The first letter is silent: "gnome", "knight", "pneumonia", "wright", "psychology".
        pos_ = 1;
    } else if (word_.front() == 'X') {
        // A leading X sounds like Z, encoded S: "Xavier".
        Both("S");
        pos_ = 1;
    }

    while (pos_ < size_ && !Full()) {
        const Offset consumed = Step();
        pos_ += consumed > 0 ? consumed : 1;
    }

    if (primary_.size() > maxLength_) {
        primary_.resize(maxLength_);
    }
    if (alternate_.size() > maxLength_) {
        alternate_.resize(maxLength_);
    }
    return MetaphoneCodes{std::move(primary_), std::move(alternate_)};
}

Offset Encoder::Step() {
    switch (Peek(0)) {
        case 'A':
        case 'E':
        case 'I':
        case 'O':
        case 'U':
        case 'Y':
            return Vowel();
        case 'B':
            return Plain("P", 'B');
        case 'C':
            return LetterC();
        case 'D':
            return LetterD();
        case 'F':
            return Plain("F", 'F');
        case 'G':
            return LetterG();
        case 'H':
            return LetterH();
        case 'J':
            return LetterJ();
        case 'K':
            return Plain("K", 'K');
        case 'L':
            return LetterL();
        case 'M':
            return LetterM();
        case 'N':
            return Plain("N", 'N');
        case 'P':
            return LetterP();
        case 'Q':
            return Plain("K", 'Q');
        case 'R':
            return LetterR();
        case 'S':
            return LetterS();
        case 'T':
            return LetterT();
        case 'V':
            return Plain("F", 'V');
        case 'W':
            return LetterW();
        case 'X':
            return LetterX();
        case 'Z':
            return LetterZ();
        default:
            return 1;
    }
}

// Vowels only count at the very start of the word, where they all become A.
Offset Encoder::Vowel() {
    if (AtFirst()) {
        Both("A");
    }
    return 1;
}

// Letters with a single sound; a doubled letter is one sound ("Arnoff").
Offset Encoder::Plain(std::string_view sound, char letter) {
    Both(sound);
    return Peek(1) == letter ? 2 : 1;
}

Offset Encoder::LetterC() {
    // Germanic "-ach-" is a hard K ("Bacher", "Macher", "Wachtler"), except
    // before I, or before E outside the -BACHER/-MACHER endings.
    if (pos_ > 1 && !VowelAt(-2) && Has(-1, "ACH") && Peek(2) != 'I' &&
        (Peek(2) != 'E' || HasAny(-2, {"BACHER", "MACHER"}))) {
        Both("K");
        return 2;
    }
    if (AtFirst() && Has(0, "CAESAR")) {
        Both("S");
        return 2;
    }
    if (Has(0, "CHIA")) {  // Italian: "Chianti"
        Both("K");
        return 2;
    }
    if (Peek(1) == 'H') {
        return DigraphCH();
    }
    if (Peek(1) == 'Z' && !Has(-2, "WICZ")) {  // Slavic: "Czerny"
        Split("S", "X");
        return 2;
    }
    if (Has(1, "CIA")) {  // Italian: "Focaccia"
        Both("X");
        return 3;
    }
    if (Peek(1) == 'C' && !(pos_ == 1 && Peek(-1) == 'M')) {  // CC, but not "McClellan"
        return DoubleC();
    }
    if (PeekIn(1, "KGQ")) {
        Both("K");
        return 2;
    }
    if (PeekIn(1, "IEY")) {
        // Soft C. Before IO/IE/IA it may also be the Italian "ch" sound.
        if (HasAny(1, {"IO", "IE", "IA"})) {
            Split("S", "X");
        } else {
            Both("S");
        }
        return 2;
    }
    Both("K");
    // A following C, K or Q is part of the same K, unless that C is itself soft.
    if (PeekIn(1, "CKQ") && !HasAny(1, {"CE", "CI"})) {
        return 2;
    }
    return 1;
}

Offset Encoder::DigraphCH() {
    if (pos_ > 0 && Has(0, "CHAE")) {  // "Michael"
        Split("K", "X");
        return 2;
    }
    // Greek roots at the start of a word: "character", "charisma", "chorus",
    // "chymist", "chiasmus", "chemistry"; but "chore" is English.
    if (AtFirst() && (HasAny(1, {"HARAC", "HARIS", "HOR", "HYM", "HIA", "HEM"})) && !WordStartsWith("CHORE")) {
        Both("K");
        return 2;
    }
    // Other places where CH is a K (or "kh") sound: Germanic SCH- words,
    // "orchestra", "architect", "orchid", CH before T or S, and CH after a
    // vowel (or at the start) followed by a consonant or the end of the word
    // ("Wachtler", "Wechsler", "Loch"; but not "Tichner").
    const bool hard = WordStartsWith("SCH") || HasAny(-2, {"ORCHES", "ARCHIT", "ORCHID"}) || PeekIn(2, "TS") ||
                      ((AtFirst() || PeekIn(-1, "AOUE")) && (PeekIn(2, "LRNMBHFVW") || PastEnd(2)));
    if (hard) {
        Both("K");
    } else if (AtFirst()) {
        Both("X");
    } else if (WordStartsWith("MC")) {
        Both("K");  // "McHugh"
    } else {
        Split("X", "K");
    }
    return 2;
}

Offset Encoder::DoubleC() {
    // CC before I, E or H, but not "-cchu-" ("Bacchus").
    if (PeekIn(2, "IEH") && !Has(2, "HU")) {
        if ((pos_ == 1 && Peek(-1) == 'A') || HasAny(-1, {"UCCEE", "UCCES"})) {
            Both("KS");  // "accident", "accede", "succeed", "success"
        } else {
            Both("X");  // Italian: "Bacci", "Bertucci", "Bellocchio"
        }
        return 3;
    }
    Both("K");
    return 2;
}

Offset Encoder::LetterD() {
    if (Peek(1) == 'G') {
        if (PeekIn(2, "IEY")) {  // "edge", "judgement"
            Both("J");
            return 3;
        }
        Both("TK");  // "Edgar"
        return 2;
    }
    Both("T");
    return PeekIn(1, "TD") ? 2 : 1;
}

Offset Encoder::LetterG() {
    if (Peek(1) == 'H') {
        return DigraphGH();
    }
    if (Peek(1) == 'N') {
        return DigraphGN();
    }
    if (Has(1, "LI") && !slavoGermanic_) {  // Italian: "Tagliaro"
        Split("KL", "L");
        return 2;
    }
    // Initial "gy-", "ges-", "gep-", "geb-", "gel-", "gey-", "gib-", "gil-",
    // "gin-", "gie-", "gei-", "ger-": hard G, possibly a J sound.
    if (AtFirst() && (Peek(1) == 'Y' || HasAny(1, {"ES", "EP", "EB", "EL", "EY", "IB", "IL", "IN", "IE", "EI", "ER"}))) {
        Split("K", "J");
        return 2;
    }
    // "-ger-" and "-gy-", except in the danger/ranger/manger family, after E or
    // I, and in "-rgy"/"-ogy".
    if ((Has(1, "ER") || Peek(1) == 'Y') && !WordStartsWith("DANGER") && !WordStartsWith("RANGER") &&
        !WordStartsWith("MANGER") && !PeekIn(-1, "EI") && !HasAny(-1, {"RGY", "OGY"})) {
        Split("K", "J");
        return 2;
    }
    // Soft G before E, I, Y, and the Italian "-aggi-"/"-oggi-" ("Biaggi").
    if (PeekIn(1, "EIY") || HasAny(-1, {"AGGI", "OGGI"})) {
        if (WordStartsWith("SCH") || Has(1, "ET")) {
            Both("K");  // Germanic, and "-get-"
        } else if (Has(1, "IER") && PastEnd(4)) {
            Both("J");  // final "-gier"
        } else {
            Split("J", "K");
        }
        return 2;
    }
    Both("K");
    return Peek(1) == 'G' ? 2 : 1;
}

Offset Encoder::DigraphGH() {
    if (pos_ > 0 && !VowelAt(-1)) {
        Both("K");
        return 2;
    }
    if (AtFirst()) {
        Both(Peek(2) == 'I' ? "J" : "K");  // "Ghislane", "Ghiradelli"; otherwise "ghost"
        return 2;
    }
    // Silent when B, H or D sits two or three letters back, or B or H four
    // back: "hugh", "bough", "Broughton".
    if (PeekIn(-2, "BHD") || PeekIn(-3, "BHD") || PeekIn(-4, "BH")) {
        return 2;
    }
    if (Peek(-1) == 'U' && PeekIn(-3, "CGLRT")) {
        Both("F");  // "laugh", "McLaughlin", "cough", "gough", "rough", "tough"
    } else if (Peek(-1) != 'I') {
        Both("K");  // silent after I: "knight", "light"
    }
    return 2;
}

Offset Encoder::DigraphGN() {
    if (pos_ == 1 && VowelAt(-1) && !slavoGermanic_) {
        Split("KN", "N");  // "Agnes"
    } else if (!Has(2, "EY") && !slavoGermanic_) {
        Split("N", "KN");  // "sign", "Cologne"
    } else {
        Both("KN");  // "Cagney"
    }
    return 2;
}

// H is sounded only at the start of the word or after a vowel, and only when a
// vowel follows.
Offset Encoder::LetterH() {
    if ((AtFirst() || VowelAt(-1)) && VowelAt(1)) {
        Both("H");
        return 2;
    }
    return 1;
}

Offset Encoder::LetterJ() {
    if (Has(0, "JOSE")) {  // Spanish
        if (AtFirst() && PastEnd(4)) {
            Both("H");  // "Jose" on its own
        } else {
            Split("J", "H");
        }
        return 1;
    }
    if (AtFirst()) {
        Split("J", "A");  // "Jankelowicz" / "Yankelowicz"
    } else if (VowelAt(-1) && !slavoGermanic_ && PeekIn(1, "AO")) {
        Split("J", "H");  // Spanish between vowels: "bajador"
    } else if (AtLast()) {
        Split("J", "");
    } else if (!PeekIn(1, "LTKSNMBZ") && !PeekIn(-1, "SKL")) {
        Both("J");
    }
    return Peek(1) == 'J' ? 2 : 1;
}

Offset Encoder::LetterL() {
    if (Peek(1) != 'L') {
        Both("L");
        return 1;
    }
    // Spanish LL, which can be a Y sound: "Cabrillo", "Gallegos".
    const bool spanish = (pos_ == size_ - 3 && HasAny(-1, {"ILLO", "ILLA", "ALLE"})) ||
                         ((WordEndsWith("AS") || WordEndsWith("OS") || WordEndsWith("A") || WordEndsWith("O")) &&
                          Has(-1, "ALLE"));
    if (spanish) {
        Split("L", "");
    } else {
        Both("L");
    }
    return 2;
}

Offset Encoder::LetterM() {
    Both("M");
    if (Peek(1) == 'M') {
        return 2;
    }
    // Silent B in a final "-umb" or in "-umber": "dumb", "thumb", "dumber".
    if (Has(-1, "UMB") && (pos_ + 1 == size_ - 1 || Has(2, "ER"))) {
        return 2;
    }
    return 1;
}

Offset Encoder::LetterP() {
    if (Peek(1) == 'H') {
        Both("F");
        return 2;
    }
    Both("P");
    // A following P or B merges into the P: "Campbell", "raspberry".
    return PeekIn(1, "PB") ? 2 : 1;
}

Offset Encoder::LetterR() {
    // French silent final R after IE ("Rogier"), but not "-mier"/"-maier".
    if (AtLast() && !slavoGermanic_ && Has(-2, "IE") && !HasAny(-4, {"ME", "MA"})) {
        Split("", "R");
    } else {
        Both("R");
    }
    return Peek(1) == 'R' ? 2 : 1;
}

Offset Encoder::LetterS() {
    if (HasAny(-1, {"ISL", "YSL"})) {  // silent: "island", "isle", "Carlisle", "Carlysle"
        return 1;
    }
    if (AtFirst() && Has(0, "SUGAR")) {
        Split("X", "S");
        return 1;
    }
    if (Peek(1) == 'H') {
        // Germanic compounds keep the S: "-sheim", "-shoek", "-sholm", "-sholz".
        if (HasAny(1, {"HEIM", "HOEK", "HOLM", "HOLZ"})) {
            Both("S");
        } else {
            Both("X");
        }
        return 2;
    }
    if (HasAny(0, {"SIO", "SIA"})) {  // Italian and Armenian ("-sian" is covered by "-sia")
        if (slavoGermanic_) {
            Both("S");
        } else {
            Split("S", "X");
        }
        return 3;
    }
    // Anglicised German initial SM-, SN-, SL-, SW- (so "Smith" meets "Schmidt"
    // and "Snider" meets "Schneider"), and Slavic SZ.
    if ((AtFirst() && PeekIn(1, "MNLW")) || Peek(1) == 'Z') {
        Split("S", "X");
        return Peek(1) == 'Z' ? 2 : 1;
    }
    if (Peek(1) == 'C') {
        return DigraphSC();
    }
    if (AtLast() && HasAny(-2, {"AI", "OI"})) {  // French silent final S: "Resnais", "Artois"
        Split("", "S");
    } else {
        Both("S");
    }
    return PeekIn(1, "SZ") ? 2 : 1;
}

Offset Encoder::DigraphSC() {
    if (Peek(2) == 'H') {
        if (HasAny(3, {"OO", "ER", "EN", "UY", "ED", "EM"})) {
            // Dutch SCH: "school", "schooner"; before ER/EN it may also be X
            // ("Schermerhorn", "Schenker").
            if (HasAny(3, {"ER", "EN"})) {
                Split("X", "SK");
            } else {
                Both("SK");
            }
        } else if (AtFirst() && !VowelAt(3) && Peek(3) != 'W') {
            Split("X", "S");  // German SCH before a consonant: "Schmidt", "Schneider"
        } else {
            Both("X");
        }
        return 3;
    }
    if (PeekIn(2, "IEY")) {  // soft: "science", "scene"
        Both("S");
        return 3;
    }
    Both("SK");
    return 3;
}

Offset Encoder::LetterT() {
    if (HasAny(0, {"TION", "TIA", "TCH"})) {
        Both("X");
        return 3;
    }
    if (Peek(1) == 'H' || Has(0, "TTH")) {
        // "Thomas", "Thames" and Germanic SCH- words keep a plain T.
        if (HasAny(2, {"OM", "AM"}) || WordStartsWith("SCH")) {
            Both("T");
        } else {
            Split("0", "T");
        }
        return 2;
    }
    Both("T");
    return PeekIn(1, "TD") ? 2 : 1;
}

Offset Encoder::LetterW() {
    if (Peek(1) == 'R') {  // WR anywhere is just R
        Both("R");
        return 2;
    }
    if (AtFirst() && (VowelAt(1) || Peek(1) == 'H')) {
        // Initial W before a vowel may be a V ("Wasserman" / "Vasserman");
        // initial WH is a vowel sound ("Womo" / "Uomo").
        if (VowelAt(1)) {
            Split("A", "F");
        } else {
            Both("A");
        }
    }
    // Final W after a vowel, and Slavic "-ewski"/"-owski": silent, or a V/F
    // sound ("Arnow" / "Arnoff").
    if ((AtLast() && VowelAt(-1)) || HasAny(-1, {"EWSKI", "EWSKY", "OWSKI", "OWSKY"}) || WordStartsWith("SCH")) {
        Split("", "F");
        return 1;
    }
    if (HasAny(0, {"WICZ", "WITZ"})) {  // Polish: "Filipowicz"
        Split("TS", "FX");
        return 4;
    }
    return 1;
}

Offset Encoder::LetterX() {
    // French silent final X after IAU, EAU, AU or OU: "Breaux".
    const bool silent = AtLast() && (HasAny(-3, {"IAU", "EAU"}) || HasAny(-2, {"AU", "OU"}));
    if (!silent) {
        Both("KS");
    }
    return PeekIn(1, "CX") ? 2 : 1;
}

Offset Encoder::LetterZ() {
    if (Peek(1) == 'H') {  // Chinese pinyin: "Zhao"
        Both("J");
        return 2;
    }
    if (HasAny(1, {"ZO", "ZI", "ZA"}) || (slavoGermanic_ && pos_ > 0 && Peek(-1) != 'T')) {
        Split("S", "TS");
    } else {
        Both("S");
    }
    return Peek(1) == 'Z' ? 2 : 1;
}

}  // namespace

MetaphoneCodes DoubleMetaphone(std::string_view word, std::size_t maxLength) {
    return Encoder(LettersOnly(word), maxLength).Encode();
}

}  // namespace tvk::phonetics

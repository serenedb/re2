// Copyright 2026 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "absl/strings/escaping.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "re2/prog.h"
#include "re2/re2.h"
#include "re2/regexp.h"

namespace re2 {

namespace {

struct Pattern {
  const char* regexp;
  bool bytewise;
};

const Pattern kPatterns[] = {
    {"https?://(?:www\\.)?([^/]+)/", true},
    {"a?b?(c+)d", false},
    {"(x*)(y+)z", false},
    {"([a-z]+)@([a-z.]+)", false},
    {"(?:ab)?(?:ab)?(c)", false},
    {"([^/]+)/(\\d+)", true},
    {"s?(:)//", false},
    {"(w*)(\\.)", false},
    {"([^:]*):", true},
    {"(a+)a", false},
    {"([ab]*)b", false},
    {"(.*)/", false},
    {"(a)|(b)", false},
    {"(a+?)b", false},
    {"(?i)(k+)", false},
    {"(w*)(?:ww)?(\\.)", false},
    {"(ab)?c", false},
    {"\\b(\\w+)\\b", false},
    {"(?m)^(\\w*):", false},
    {"(\\d+)$", false},
    {"\\B(b+)", false},
    {"^https?://(?:www\\.)?([^/]+)/.*$", true},
    {"(.*)\xc3\xa9(.*)", true},
    {"(.+)\xe2\x82\xac", true},
    {"([^/]*)\xc3\xa9", true},
    {"(.{2})\xe2\x82\xac", true},
    {"(?s)(.*)/(.*)", true},
    {"(.+.)", true},
    {"^(.+..)$", true},
    {"(.+)(.+)", true},
    {"((?:.+){2})", true},
    {"(.+.+)", true},
    {"(.+?)", true},
    {"(a.*?)", true},
    {"([^x]+[^y])", true},
    {"(.*.?)$", true},
    {"aab(\\w*)", false},
    {"\\.\\./(\\w*)", false},
    {"(?i)aab(\\w*)", false},
    {"(?:aab|ba)(\\w*)", false},
};

const char* kUnits[] = {"a", "b", "c", "d", "s", "w", "x", "y", "z", ":",
                        "/", ".", "@", "1", "9", "https://", "www.", "ab",
                        "\n", " ", "k", "K", "\xc3\xa9", "\xe2\x82\xac"};

std::string RandomText(uint64_t* seed) {
  std::string text;
  *seed = *seed * 6364136223846793005ULL + 1442695040888963407ULL;
  int units = static_cast<int>((*seed >> 33) % 12);
  for (int i = 0; i < units; i++) {
    *seed = *seed * 6364136223846793005ULL + 1442695040888963407ULL;
    text += kUnits[(*seed >> 33) % (sizeof(kUnits) / sizeof(kUnits[0]))];
  }
  return text;
}

struct Mode {
  RE2::Anchor re_anchor;
  Prog::Anchor anchor;
  Prog::MatchKind kind;
};

const Mode kModes[] = {
    {RE2::UNANCHORED, Prog::kUnanchored, Prog::kFirstMatch},
    {RE2::ANCHOR_START, Prog::kAnchored, Prog::kFirstMatch},
    {RE2::ANCHOR_BOTH, Prog::kAnchored, Prog::kFullMatch},
};

void ExpectSame(const char* regexp, const std::string& text, int ncap,
                bool want, const std::vector<absl::string_view>& expected,
                bool got, const std::vector<absl::string_view>& actual) {
  ASSERT_EQ(want, got) << regexp << " on " << absl::CEscape(text);
  if (!want)
    return;
  for (int i = 0; i < ncap; i++) {
    ASSERT_EQ(expected[i].data(), actual[i].data())
        << regexp << " group " << i << " on " << absl::CEscape(text);
    ASSERT_EQ(expected[i].size(), actual[i].size())
        << regexp << " group " << i << " on " << absl::CEscape(text);
  }
}

std::unique_ptr<Prog> Compile(Regexp* re) {
  std::unique_ptr<Prog> prog(re->CompileToProg(0));
  if (prog != NULL) {
    prog->IsOnePass();
    prog->ReserveTDFA();
  }
  return prog;
}

TEST(TDFA, MatchesBacktracking) {
  for (const Pattern& pattern : kPatterns) {
    Regexp* re = Regexp::Parse(pattern.regexp, Regexp::LikePerl, NULL);
    ASSERT_TRUE(re != NULL) << pattern.regexp;
    std::unique_ptr<Prog> prog = Compile(re);
    ASSERT_TRUE(prog != NULL) << pattern.regexp;
    const int ncap = 1 + re->NumCaptures();
    for (const Mode& mode : kModes) {
      uint64_t seed = 42;
      for (int iteration = 0; iteration < 20000; iteration++) {
        const std::string text = RandomText(&seed) + RandomText(&seed);
        std::vector<absl::string_view> expected(ncap);
        std::vector<absl::string_view> actual(ncap);
        const bool want = prog->UnsafeSearchBacktrack(
            text, text, mode.anchor, mode.kind, expected.data(), ncap);
        const int found = prog->SearchTDFA(text, text, mode.anchor, mode.kind,
                                           actual.data(), ncap);
        ASSERT_GE(found, 0) << pattern.regexp;
        ExpectSame(pattern.regexp, text, ncap, want, expected, found == 1,
                   actual);
      }
    }
    re->Decref();
  }
}

TEST(TDFA, RE2MatchAgreesWithBacktracking) {
  for (const Pattern& pattern : kPatterns) {
    RE2::Options options;
    options.set_valid_utf8(pattern.bytewise);
    RE2 re2(pattern.regexp, options);
    ASSERT_TRUE(re2.ok()) << pattern.regexp;
    Regexp* re = Regexp::Parse(pattern.regexp, Regexp::LikePerl, NULL);
    ASSERT_TRUE(re != NULL) << pattern.regexp;
    std::unique_ptr<Prog> prog(re->CompileToProg(0));
    ASSERT_TRUE(prog != NULL) << pattern.regexp;
    const int ncap = 1 + re->NumCaptures();
    for (const Mode& mode : kModes) {
      uint64_t seed = 7;
      for (int iteration = 0; iteration < 20000; iteration++) {
        const std::string text = RandomText(&seed) + RandomText(&seed);
        std::vector<absl::string_view> expected(ncap);
        std::vector<absl::string_view> actual(ncap);
        const bool want = prog->UnsafeSearchBacktrack(
            text, text, mode.anchor, mode.kind, expected.data(), ncap);
        const bool got = re2.Match(text, 0, text.size(), mode.re_anchor,
                                   actual.data(), ncap);
        ExpectSame(pattern.regexp, text, ncap, want, expected, got, actual);
      }
    }
    re->Decref();
  }
}

TEST(TDFA, TracksTheGroupsAfterAGroupThatCompilesAway) {
  for (const char* pattern : {"x(a){0}(b)", "^x(a){0}(b)"}) {
    RE2 re(pattern);
    ASSERT_TRUE(re.ok()) << pattern;
    ASSERT_EQ(re.NumberOfCapturingGroups(), 2) << pattern;
    for (const char* text : {"xb", "zzxb"}) {
      const bool want = pattern[0] != '^' || text[0] == 'x';
      absl::string_view match[3];
      ASSERT_EQ(re.Match(text, 0, strlen(text), RE2::UNANCHORED, match, 3),
                want)
          << pattern << " " << text;
      RE2::SequentialMatcher matcher(re, 3);
      absl::string_view sequential[3];
      ASSERT_EQ(matcher.Match(text, sequential), want)
          << pattern << " " << text;
      if (!want)
        continue;
      for (const absl::string_view* got : {match, sequential}) {
        EXPECT_EQ(got[0], "xb") << pattern << " " << text;
        EXPECT_TRUE(got[1].data() == NULL) << pattern << " " << text;
        EXPECT_EQ(got[2], "b") << pattern << " " << text;
      }
    }
  }
}

std::vector<std::string> SortedTexts(uint64_t seed, int count) {
  std::vector<std::string> texts;
  for (int i = 0; i < count; i++)
    texts.push_back(RandomText(&seed) + RandomText(&seed));
  std::sort(texts.begin(), texts.end());
  return texts;
}

void ExpectSequentialMatchesRE2(const RE2& re, int nsubmatch,
                                const std::vector<std::string>& texts) {
  RE2::SequentialMatcher matcher(re, nsubmatch);
  for (const std::string& text : texts) {
    std::vector<absl::string_view> expected(nsubmatch);
    std::vector<absl::string_view> actual(nsubmatch);
    const bool want = re.Match(text, 0, text.size(), RE2::UNANCHORED,
                               expected.data(), nsubmatch);
    const bool got = matcher.Match(text, actual.data());
    ExpectSame(re.pattern().c_str(), text, nsubmatch, want, expected, got,
               actual);
  }
}

TEST(TDFA, SequentialMatcherOverSortedTextsMatchesBacktracking) {
  for (const Pattern& pattern : kPatterns) {
    RE2::Options options;
    options.set_valid_utf8(pattern.bytewise);
    RE2 re2(pattern.regexp, options);
    ASSERT_TRUE(re2.ok()) << pattern.regexp;
    Regexp* re = Regexp::Parse(pattern.regexp, Regexp::LikePerl, NULL);
    ASSERT_TRUE(re != NULL) << pattern.regexp;
    std::unique_ptr<Prog> prog(re->CompileToProg(0));
    ASSERT_TRUE(prog != NULL) << pattern.regexp;
    const int ncap = 1 + re->NumCaptures();
    const std::vector<std::string> texts = SortedTexts(13, 20000);
    RE2::SequentialMatcher matcher(re2, ncap + 1);
    for (const std::string& text : texts) {
      std::vector<absl::string_view> expected(ncap);
      std::vector<absl::string_view> actual(ncap + 1);
      const bool want = prog->UnsafeSearchBacktrack(
          text, text, Prog::kUnanchored, Prog::kFirstMatch, expected.data(),
          ncap);
      const bool got = matcher.Match(text, actual.data());
      ExpectSame(pattern.regexp, text, ncap, want, expected, got, actual);
      if (got)
        ASSERT_TRUE(actual[ncap].data() == NULL) << pattern.regexp;
    }
    re->Decref();
  }
}

TEST(TDFA, SequentialMatcherKeepsItsPlaceAcrossTextsWithoutThePrefix) {
  RE2 hosts("^https?://(?:www\\.)?([^/]+)/.*$");
  RE2 folded("(?i)^HTTP(s?)://([^/]+)/");
  ASSERT_TRUE(hosts.ok());
  ASSERT_TRUE(folded.ok());
  const std::vector<std::string> texts = {
      "https://www.example.org/a", "ftp://example.org/",
      "https://www.example.org/b", "",
      "https://www.example.com/c", "HTTPS://WWW.EXAMPLE.COM/D",
      "http://e.org/",             "htt",
      "https://www.example.com/d", "https://www.example.com/d\n"};
  ExpectSequentialMatchesRE2(hosts, 2, texts);
  ExpectSequentialMatchesRE2(folded, 3, texts);
}

TEST(TDFA, SequentialMatcherResumesNoPointTheAcceleratorReadPast) {
  const std::vector<std::string> texts = {
      "aaabX",  "aabY",  "xaaabX", "xaabY", ".../a", "../b",
      "x.../a", "x../b", "AAABX",  "AABY",  "bbbaX", "bbaY"};
  for (const char* pattern :
       {"aab(\\w*)", "\\.\\./(\\w*)", "(?i)aab(\\w*)", "(?:aab|bba)(\\w*)"}) {
    RE2 re(pattern);
    ASSERT_TRUE(re.ok()) << pattern;
    ExpectSequentialMatchesRE2(re, 2, texts);
  }
}

TEST(TDFA, SequentialMatcherFallsBackWhereTheTDFAIsNotUsed) {
  RE2::Options quiet;
  quiet.set_log_errors(false);
  RE2::Options longest;
  longest.set_longest_match(true);
  RE2 invalid("(", quiet);
  RE2 uncaptured("https?://[^/]+/");
  RE2 run("[a-z]+");
  RE2 leftmost_longest("(a+)(a*)b", longest);
  RE2 hosts("^https?://(?:www\\.)?([^/]+)/.*$");
  RE2 scheme("^(\\w+)://([^/]+)");
  const std::vector<std::string> texts = SortedTexts(17, 2000);
  ExpectSequentialMatchesRE2(invalid, 2, texts);
  ExpectSequentialMatchesRE2(uncaptured, 2, texts);
  ExpectSequentialMatchesRE2(run, 2, texts);
  ExpectSequentialMatchesRE2(leftmost_longest, 3, texts);
  ExpectSequentialMatchesRE2(hosts, 1, texts);
  ExpectSequentialMatchesRE2(scheme, 3, texts);
  ExpectSequentialMatchesRE2(scheme, 8, texts);
  ExpectSequentialMatchesRE2(
      scheme, 3,
      {"ftp://a/b", "http://example.org", "https://example.org/x", "mailto:x"});
}

TEST(TDFA, SequentialMatcherFallsBackWhenTheTDFARunsOutOfMemory) {
  RE2::Options options;
  options.set_max_mem(1 << 16);
  RE2 exploding("([ab]*)a[ab]{12}", options);
  ASSERT_TRUE(exploding.ok());
  std::vector<std::string> texts;
  uint64_t seed = 23;
  for (int i = 0; i < 4000; i++) {
    std::string text;
    for (int j = 0; j < 40; j++) {
      seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
      text += (seed >> 40) % 2 == 0 ? 'a' : 'b';
    }
    texts.push_back(text);
  }
  std::sort(texts.begin(), texts.end());
  ExpectSequentialMatchesRE2(exploding, 2, texts);
}

TEST(TDFA, SequentialMatcherStopsAndResumesRememberingOverUnsortedTexts) {
  const std::vector<std::string> sorted = SortedTexts(31, 4000);
  std::vector<std::string> texts = sorted;
  uint64_t seed = 5;
  for (size_t i = texts.size(); i > 1; i--) {
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    std::swap(texts[i - 1], texts[(seed >> 33) % i]);
  }
  texts.insert(texts.end(), sorted.begin(), sorted.end());
  for (const Pattern& pattern : kPatterns) {
    RE2::Options options;
    options.set_valid_utf8(pattern.bytewise);
    RE2 re(pattern.regexp, options);
    ASSERT_TRUE(re.ok()) << pattern.regexp;
    ExpectSequentialMatchesRE2(re, 1 + re.NumberOfCapturingGroups(), texts);
  }
}

TEST(TDFA, SequentialMatcherThinsItsPointsWhenFull) {
  std::vector<std::string> texts;
  for (int n = 0; n < 40; n++) {
    texts.push_back(std::string(n, 'a') + "b");
    texts.push_back(std::string(n, 'a') + "c");
    texts.push_back("abcdefghijklmnopqrstuvwxyz" + std::string(n, 'a'));
  }
  for (int n = 0; n < 200; n++) {
    texts.push_back("https://" + std::string(40 + n % 50, 'h') + "/" +
                    std::to_string(n) + "/" + std::string(n % 7, 'p'));
  }
  std::sort(texts.begin(), texts.end());
  RE2 repeated("(a)*(b|c)");
  RE2 wide(
      "(a)(b)(c)(d)(e)(f)(g)(h)(i)(j)(k)(l)(m)(n)(o)(p)(q)(r)(s)(t)(u)(v)(w)"
      "(x)(y)(z)(a*)");
  RE2 segments("([^/]+)/([^/]*)/");
  ASSERT_TRUE(repeated.ok());
  ASSERT_TRUE(wide.ok());
  ASSERT_TRUE(segments.ok());
  ExpectSequentialMatchesRE2(repeated, 3, texts);
  ExpectSequentialMatchesRE2(wide, 28, texts);
  ExpectSequentialMatchesRE2(segments, 3, texts);
}

TEST(TDFA, SequentialMatcherTakesNoPointsWiderThanItsRegisters) {
  std::string pattern;
  for (int i = 0; i < 40; i++)
    pattern += "(\\w)";
  RE2 wide(pattern);
  ASSERT_TRUE(wide.ok());
  std::vector<std::string> texts;
  for (int n = 0; n < 100; n++)
    texts.push_back(std::string(40 + n % 9, static_cast<char>('a' + n % 26)) +
                    std::to_string(n));
  std::sort(texts.begin(), texts.end());
  ExpectSequentialMatchesRE2(wide, 41, texts);
}

TEST(TDFA, SequentialMatcherKeepsTheBeginTextAfterThePrefix) {
  RE2 begin("^ab\\A(.*)(.*)");
  ASSERT_TRUE(begin.ok());
  ExpectSequentialMatchesRE2(
      begin, 2, {"ab", "abcdefghijklmnop", "abcdefghijklmnoq", "b"});
}

TEST(TDFA, SequentialMatcherComparesTextsByValue) {
  RE2 hosts("^https?://(?:www\\.)?([^/]+)/.*$");
  ASSERT_TRUE(hosts.ok());
  RE2::SequentialMatcher matcher(hosts, 2);
  std::string buffer;
  buffer.reserve(64);
  for (const char* text :
       {"https://www.example.org/a", "https://www.example.com/b",
        "https://www.example.org/c", "http://e.org/"}) {
    buffer.assign(text);
    std::vector<absl::string_view> expected(2);
    std::vector<absl::string_view> actual(2);
    const bool want = hosts.Match(buffer, 0, buffer.size(), RE2::UNANCHORED,
                                  expected.data(), 2);
    const bool got = matcher.Match(buffer, actual.data());
    ExpectSame(hosts.pattern().c_str(), buffer, 2, want, expected, got,
               actual);
  }
}

TEST(TDFA, SequentialMatcherRejectsTextsWithoutTheRequiredLiteral) {
  RE2 mail("(\\w+)@gmail\\.com");
  ASSERT_TRUE(mail.ok());
  std::vector<std::string> texts = SortedTexts(31, 500);
  texts.push_back("Contact: someone@gmail.com today");
  texts.push_back("x@gmail.co");
  std::sort(texts.begin(), texts.end());
  ExpectSequentialMatchesRE2(mail, 2, texts);
}

TEST(TDFA, ConcurrentSearchesShareTheAutomaton) {
  for (const Pattern& pattern : kPatterns) {
    Regexp* re = Regexp::Parse(pattern.regexp, Regexp::LikePerl, NULL);
    ASSERT_TRUE(re != NULL) << pattern.regexp;
    std::unique_ptr<Prog> prog = Compile(re);
    ASSERT_TRUE(prog != NULL) << pattern.regexp;
    const int ncap = 1 + re->NumCaptures();
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; t++) {
      threads.emplace_back([&, t] {
        uint64_t seed = 100 + t;
        for (int iteration = 0; iteration < 2000; iteration++) {
          const std::string text = RandomText(&seed) + RandomText(&seed);
          std::vector<absl::string_view> expected(ncap);
          std::vector<absl::string_view> actual(ncap);
          const bool want = prog->UnsafeSearchBacktrack(
              text, text, Prog::kUnanchored, Prog::kFirstMatch,
              expected.data(), ncap);
          const int found =
              prog->SearchTDFA(text, text, Prog::kUnanchored,
                               Prog::kFirstMatch, actual.data(), ncap);
          ASSERT_GE(found, 0) << pattern.regexp;
          ExpectSame(pattern.regexp, text, ncap, want, expected, found == 1,
                     actual);
        }
      });
    }
    for (std::thread& thread : threads)
      thread.join();
    re->Decref();
  }
}

TEST(TDFA, DeclinesWithoutMemoryAndRE2StillMatches) {
  Regexp* re = Regexp::Parse("([a-z]+)@([a-z.]+)", Regexp::LikePerl, NULL);
  ASSERT_TRUE(re != NULL);
  std::unique_ptr<Prog> prog(re->CompileToProg(0));
  ASSERT_TRUE(prog != NULL);
  std::unique_ptr<Prog> starved(re->CompileToProg(0));
  ASSERT_TRUE(starved != NULL);
  starved->set_dfa_mem(0);
  starved->ReserveTDFA();
  const std::string text = "mail to john@example.org now";
  absl::string_view actual[3];
  EXPECT_EQ(-1, starved->SearchTDFA(text, text, Prog::kUnanchored,
                                    Prog::kFirstMatch, actual, 3));

  RE2::Options options;
  options.set_max_mem(1 << 12);
  RE2 small("([a-z]+)@([a-z.]+)", options);
  ASSERT_TRUE(small.ok());
  absl::string_view expected[3];
  ASSERT_TRUE(prog->UnsafeSearchBacktrack(text, text, Prog::kUnanchored,
                                          Prog::kFirstMatch, expected, 3));
  ASSERT_TRUE(small.Match(text, 0, text.size(), RE2::UNANCHORED, actual, 3));
  for (int i = 0; i < 3; i++)
    EXPECT_EQ(expected[i], actual[i]) << i;
  re->Decref();
}

}  // namespace

}  // namespace re2

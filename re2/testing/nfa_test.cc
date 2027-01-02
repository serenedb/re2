// Copyright 2027 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include <stddef.h>

#include <fstream>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "absl/base/config.h"
#include "absl/strings/escaping.h"
#include "absl/strings/string_view.h"
#include "gtest/gtest.h"
#include "re2/prog.h"
#include "re2/regexp.h"

namespace re2 {

namespace {

std::string Repeated(absl::string_view s, int count) {
  std::string all;
  for (int i = 0; i < count; i++)
    all.append(s);
  return all;
}

std::unique_ptr<Prog> Compile(const std::string& pattern, int* ngroups) {
  Regexp* re = Regexp::Parse(pattern, Regexp::LikePerl, NULL);
  if (re == NULL)
    return NULL;
  *ngroups = 1 + re->NumCaptures();
  std::unique_ptr<Prog> prog(re->CompileToProg(0));
  re->Decref();
  if (prog != NULL)
    prog->ReserveTDFA();
  return prog;
}

TEST(NFA, LoopsOverGroupsMatchBacktracking) {
  std::mt19937_64 rng(1);
  for (const char* pattern :
       {"(?:(a)|(b)|(c))*", "(?:(a)(b)?|(c))*", "((a)|b)*c", "(?:(a)|(a))*b",
        "(?:((a))|(b(c)?))+", "(?:(a)|(b))+?(c)$", "((?:(a)|(b))*)(?:(b)|(c))*",
        "(?:(a)(a)(b)|(a)|(b)|(c))*(a)$"}) {
    int ngroups = 0;
    const std::unique_ptr<Prog> prog = Compile(pattern, &ngroups);
    ASSERT_TRUE(prog != NULL) << pattern;
    for (const size_t size : {3, 40, 70, 130, 300, 2000}) {
      for (int i = 0; i < 20; i++) {
        std::string text;
        for (size_t at = 0; at < size; at++)
          text += "aaabbc"[rng() % 6];
        for (const Prog::Anchor anchor : {Prog::kUnanchored, Prog::kAnchored}) {
          for (const Prog::MatchKind kind :
               {Prog::kFirstMatch, Prog::kLongestMatch, Prog::kFullMatch}) {
            std::vector<absl::string_view> expected(ngroups);
            std::vector<absl::string_view> actual(ngroups);
            const bool want = prog->UnsafeSearchBacktrack(
                text, text, anchor, kind, expected.data(), ngroups);
            const std::string what =
                std::string(pattern) + " on " + absl::CEscape(text);
            ASSERT_EQ(want, prog->SearchNFA(text, text, anchor, kind,
                                            actual.data(), ngroups))
                << what;
            for (int g = 0; want && g < ngroups; g++) {
              ASSERT_EQ(expected[g].data(), actual[g].data()) << g << what;
              ASSERT_EQ(expected[g].size(), actual[g].size()) << g << what;
            }
          }
        }
      }
    }
  }
}

int PeakMegabytes() {
  std::ifstream status("/proc/self/status");
  for (std::string name, rest; status >> name && std::getline(status, rest);)
    if (name == "VmHWM:")
      return std::stoi(rest) / 1024;
  return 0;
}

template <typename Search>
int MegabytesOf(Search&& search) {
  std::ofstream("/proc/self/clear_refs") << 5;
  const int before = PeakMegabytes();
  search();
  return PeakMegabytes() - before;
}

#if defined(ABSL_HAVE_ADDRESS_SANITIZER) || \
    defined(ABSL_HAVE_MEMORY_SANITIZER) || defined(ABSL_HAVE_THREAD_SANITIZER)
constexpr int kMostMegabytes = std::numeric_limits<int>::max();
#else
constexpr int kMostMegabytes = 100;
#endif

TEST(NFA, MemoryGrowsWithTheGroupsNotWithTheirSquare) {
  constexpr int kGroups = 6000;
  const struct {
    std::string pattern;
    std::string text;
    int group;
    const char* value;
  } cases[] = {
      {Repeated("(", kGroups) + "a" + Repeated(")", kGroups), "xxaxx", kGroups,
       "a"},
      {Repeated("(a)|", kGroups - 1) + "(b)", "xxaxx", 1, "a"},
      {Repeated("(a)|", kGroups - 1) + "(b)", "xxbxx", kGroups, "b"},
      {Repeated("(a?)", kGroups), "axx", 1, "a"},
      {"(?:" + Repeated("(a)|", kGroups - 1) + "(b))*", Repeated("ab", 2000),
       kGroups, "b"},
  };
  for (const auto& c : cases) {
    const std::string what = c.pattern.substr(0, 20) + " on " + c.text;
    int ngroups = 0;
    const std::unique_ptr<Prog> prog = Compile(c.pattern, &ngroups);
    ASSERT_TRUE(prog != NULL) << what;
    ASSERT_EQ(ngroups, kGroups + 1) << what;
    std::vector<absl::string_view> groups(ngroups);
    bool found = false;
    EXPECT_LT(MegabytesOf([&] {
                found =
                    prog->SearchNFA(c.text, c.text, Prog::kUnanchored,
                                    Prog::kFirstMatch, groups.data(), ngroups);
              }),
              kMostMegabytes)
        << what;
    ASSERT_TRUE(found) << what;
    EXPECT_EQ(groups[c.group], c.value) << what;
    std::vector<absl::string_view> tagged(ngroups);
    int answer = 0;
    EXPECT_LT(MegabytesOf([&] {
                answer =
                    prog->SearchTDFA(c.text, c.text, Prog::kUnanchored,
                                     Prog::kFirstMatch, tagged.data(), ngroups);
              }),
              kMostMegabytes)
        << what;
    if (answer == 1)
      EXPECT_EQ(tagged, groups) << what;
    else
      EXPECT_EQ(answer, -1) << what;
  }
}

}  // namespace

}  // namespace re2

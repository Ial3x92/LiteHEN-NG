#include <litehen/fs.h>

#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

#include <unistd.h>

#include "cheats/cheat_repository.hpp"
#include "cheats/runtime.h"
#include "test_harness.h"

using litehen::cheats::CheatRepository;

namespace {

class ScopedCheatFiles {
public:
  ScopedCheatFiles(std::initializer_list<const char *> names) {
    CheatRepository::ensureCheatsDir();
    for (const char *name : names) {
      paths_.push_back(path(name));
      ::unlink(paths_.back().c_str());
    }
  }

  ~ScopedCheatFiles() {
    for (const std::string &file : paths_) {
      ::unlink(file.c_str());
    }
  }

  bool create(const char *name) const {
    return touch_file(path(name).c_str());
  }

  static std::string path(const char *name) {
    return std::string(LITEHEN_CHEATS_DIR) + "/" + name;
  }

private:
  std::vector<std::string> paths_;
};

game_context_t makeGame(const char *title_id, const char *version,
                        const char *process, const char *hash = "") {
  game_context_t game{};
  std::snprintf(game.title_id, sizeof(game.title_id), "%s", title_id);
  std::snprintf(game.version, sizeof(game.version), "%s", version);
  std::snprintf(game.process_name, sizeof(game.process_name), "%s", process);
  std::snprintf(game.process_hash, sizeof(game.process_hash), "%s", hash);
  return game;
}

int test_compatibility_alias_for_eboot() {
  constexpr const char *alias = "PPSA17168_01.004.000_97905f51.json";
  ScopedCheatFiles files({alias});
  TEST_ASSERT_TRUE(files.create(alias));

  const game_context_t game =
      makeGame("PPSA17168", "01.004.000", "eboot.bin");
  const std::string expected = ScopedCheatFiles::path(alias);
  const std::string actual = CheatRepository::resolvePath(game);
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_standard_name_has_priority() {
  constexpr const char *alias = "PPSA17169_01.004.000_97905f51.json";
  constexpr const char *standard = "PPSA17169_01.004.000.json";
  ScopedCheatFiles files({alias, standard});
  TEST_ASSERT_TRUE(files.create(alias));

  const game_context_t game =
      makeGame("PPSA17169", "01.004.000", "eboot.bin");
  const std::string alias_path = ScopedCheatFiles::path(alias);
  std::string actual = CheatRepository::resolvePath(game);
  TEST_ASSERT_STREQ(alias_path.c_str(), actual.c_str());

  TEST_ASSERT_TRUE(files.create(standard));
  const std::string standard_path = ScopedCheatFiles::path(standard);
  actual = CheatRepository::resolvePath(game);
  TEST_ASSERT_STREQ(standard_path.c_str(), actual.c_str());
  return 0;
}

int test_process_name_has_priority() {
  constexpr const char *alias = "PPSA17170_01.004.000_97905f51.json";
  constexpr const char *process = "PPSA17170_01.004.000_eboot.bin.json";
  ScopedCheatFiles files({alias, process});
  TEST_ASSERT_TRUE(files.create(alias));
  TEST_ASSERT_TRUE(files.create(process));

  const game_context_t game =
      makeGame("PPSA17170", "01.004.000", "eboot.bin");
  const std::string expected = ScopedCheatFiles::path(process);
  const std::string actual = CheatRepository::resolvePath(game);
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_alias_is_not_used_for_other_processes() {
  constexpr const char *alias = "PPSA17171_01.004.000_97905f51.json";
  ScopedCheatFiles files({alias});
  TEST_ASSERT_TRUE(files.create(alias));

  const game_context_t game =
      makeGame("PPSA17171", "01.004.000", "worker.bin");
  TEST_ASSERT_TRUE(CheatRepository::resolvePath(game).empty());
  return 0;
}

int test_multiple_hashes_pick_lexicographic() {
  constexpr const char *first = "PPSA17172_01.004.000_11111111.json";
  constexpr const char *second = "PPSA17172_01.004.000_22222222.json";
  ScopedCheatFiles files({first, second});
  TEST_ASSERT_TRUE(files.create(first));
  TEST_ASSERT_TRUE(files.create(second));

  const game_context_t game =
      makeGame("PPSA17172", "01.004.000", "eboot.bin");
  const std::string expected = ScopedCheatFiles::path(first);
  const std::string actual = CheatRepository::resolvePath(game);
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_exact_hash_wins_among_aliases() {
  constexpr const char *first = "PPSA17181_01.004.000_11111111.json";
  constexpr const char *second = "PPSA17181_01.004.000_22222222.json";
  ScopedCheatFiles files({first, second});
  TEST_ASSERT_TRUE(files.create(first));
  TEST_ASSERT_TRUE(files.create(second));

  const std::string expected = ScopedCheatFiles::path(second);
  const std::string actual = CheatRepository::resolvePath(
      makeGame("PPSA17181", "01.004.000", "eboot.bin", "22222222"));
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  TEST_ASSERT_TRUE(CheatRepository::resolvePath(
                       makeGame("PPSA17181", "01.004.000", "eboot.bin",
                                "33333333"))
                       .empty());
  return 0;
}

int test_deleted_cached_alias_is_rescanned() {
  constexpr const char *first = "PPSA17173_01.004.000_11111111.json";
  constexpr const char *second = "PPSA17173_01.004.000_22222222.json";
  ScopedCheatFiles files({first, second});
  TEST_ASSERT_TRUE(files.create(first));

  const game_context_t game =
      makeGame("PPSA17173", "01.004.000", "eboot.bin");
  std::string expected = ScopedCheatFiles::path(first);
  std::string actual = CheatRepository::resolvePath(game);
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());

  TEST_ASSERT_EQ_INT(0, ::unlink(expected.c_str()));
  TEST_ASSERT_TRUE(files.create(second));
  expected = ScopedCheatFiles::path(second);
  actual = CheatRepository::resolvePath(game);
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

class ScopedDecoyFiles {
public:
  explicit ScopedDecoyFiles(int count) {
    CheatRepository::ensureCheatsDir();
    paths_.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
      char name[64];
      std::snprintf(name, sizeof(name), "CUSA%05d_01.00.json", i);
      const std::string file = ScopedCheatFiles::path(name);
      ::unlink(file.c_str());
      if (touch_file(file.c_str())) {
        paths_.push_back(file);
      }
    }
  }

  ~ScopedDecoyFiles() {
    for (const std::string &file : paths_) {
      ::unlink(file.c_str());
    }
  }

  int created() const { return static_cast<int>(paths_.size()); }

private:
  std::vector<std::string> paths_;
};

int test_thousands_of_files_do_not_block_standard_name() {
  constexpr const char *standard = "PPSA17174_01.004.000.json";
  ScopedCheatFiles files({standard});
  ScopedDecoyFiles decoys(3000);
  TEST_ASSERT_TRUE(decoys.created() >= 3000);
  TEST_ASSERT_TRUE(files.create(standard));

  const game_context_t game =
      makeGame("PPSA17174", "01.004.000", "eboot.bin");
  const std::string expected = ScopedCheatFiles::path(standard);
  const std::string actual = CheatRepository::resolvePath(game);
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_thousands_of_files_do_not_block_compatibility_alias() {
  constexpr const char *alias = "PPSA17175_01.004.000_97905f51.json";
  ScopedCheatFiles files({alias});
  ScopedDecoyFiles decoys(3000);
  TEST_ASSERT_TRUE(decoys.created() >= 3000);
  TEST_ASSERT_TRUE(files.create(alias));

  const game_context_t game =
      makeGame("PPSA17175", "01.004.000", "eboot.bin");
  const std::string expected = ScopedCheatFiles::path(alias);
  const std::string actual = CheatRepository::resolvePath(game);
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_unknown_version_is_rejected() {
  constexpr const char *standard = "PPSA17176_01.004.000.json";
  ScopedCheatFiles files({standard});
  TEST_ASSERT_TRUE(files.create(standard));
  TEST_ASSERT_TRUE(
      CheatRepository::resolvePath(makeGame("PPSA17176", "unknown", "eboot.bin"))
          .empty());
  TEST_ASSERT_TRUE(
      CheatRepository::resolvePath(makeGame("PPSA17176", "", "eboot.bin"))
          .empty());
  TEST_ASSERT_TRUE(
      CheatRepository::resolvePath(makeGame("", "01.004.000", "eboot.bin"))
          .empty());
  return 0;
}

int test_json_alias_outranks_shn_alias() {
  constexpr const char *json_alias = "PPSA17177_01.004.000_aaaa.json";
  constexpr const char *shn_alias = "PPSA17177_01.004.000_bbbb.shn";
  ScopedCheatFiles files({json_alias, shn_alias});
  TEST_ASSERT_TRUE(files.create(json_alias));
  TEST_ASSERT_TRUE(files.create(shn_alias));

  const std::string expected = ScopedCheatFiles::path(json_alias);
  const std::string actual = CheatRepository::resolvePath(
      makeGame("PPSA17177", "01.004.000", "eboot.bin"));
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_real_process_file_is_not_eboot_alias() {
  constexpr const char *process = "PPSA17178_01.004.000_worker.bin.json";
  ScopedCheatFiles files({process});
  TEST_ASSERT_TRUE(files.create(process));
  TEST_ASSERT_TRUE(CheatRepository::resolvePath(
                       makeGame("PPSA17178", "01.004.000", "eboot.bin"))
                       .empty());

  const std::string expected = ScopedCheatFiles::path(process);
  const std::string actual = CheatRepository::resolvePath(
      makeGame("PPSA17178", "01.004.000", "worker.bin"));
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_eboot_without_bin_suffix_uses_alias() {
  constexpr const char *alias = "PPSA17179_01.004.000_97905f51.json";
  ScopedCheatFiles files({alias});
  TEST_ASSERT_TRUE(files.create(alias));

  const std::string expected = ScopedCheatFiles::path(alias);
  const std::string actual = CheatRepository::resolvePath(
      makeGame("PPSA17179", "01.004.000", "eboot"));
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_process_hash_matches_running_process() {
  constexpr const char *hashed = "CUSA00018_01.21_6584f95f.json";
  constexpr const char *process =
      "CUSA00018_01.21_default.elf_fc14a673.json";
  ScopedCheatFiles files({hashed, process});
  TEST_ASSERT_TRUE(files.create(hashed));
  TEST_ASSERT_TRUE(files.create(process));

  const std::string process_path = ScopedCheatFiles::path(process);
  const std::string hashed_path = ScopedCheatFiles::path(hashed);
  const std::string default_elf = CheatRepository::resolvePath(
      makeGame("CUSA00018", "01.21", "default.elf"));
  const std::string eboot = CheatRepository::resolvePath(
      makeGame("CUSA00018", "01.21", "eboot.bin"));
  TEST_ASSERT_STREQ(process_path.c_str(), default_elf.c_str());
  TEST_ASSERT_STREQ(hashed_path.c_str(), eboot.c_str());
  return 0;
}

int test_process_scoped_beats_generic() {
  constexpr const char *generic = "PPSA05686_01.002.000.shn";
  constexpr const char *process = "PPSA05686_01.002.000_tllr-boot.bin.shn";
  ScopedCheatFiles files({generic, process});
  TEST_ASSERT_TRUE(files.create(generic));
  TEST_ASSERT_TRUE(files.create(process));

  const std::string process_path = ScopedCheatFiles::path(process);
  const std::string generic_path = ScopedCheatFiles::path(generic);
  const std::string tllr = CheatRepository::resolvePath(
      makeGame("PPSA05686", "01.002.000", "tllr-boot.bin"));
  const std::string eboot = CheatRepository::resolvePath(
      makeGame("PPSA05686", "01.002.000", "eboot.bin"));
  TEST_ASSERT_STREQ(process_path.c_str(), tllr.c_str());
  TEST_ASSERT_STREQ(generic_path.c_str(), eboot.c_str());
  return 0;
}

int test_generic_fallback_for_unknown_process() {
  constexpr const char *generic = "PPSA05687_01.002.000.json";
  ScopedCheatFiles files({generic});
  TEST_ASSERT_TRUE(files.create(generic));

  const std::string expected = ScopedCheatFiles::path(generic);
  const std::string actual = CheatRepository::resolvePath(
      makeGame("PPSA05687", "01.002.000", "tllr-boot.bin"));
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_underscored_process_hash() {
  constexpr const char *name =
      "CUSA02343_01.00_big2-ps4_Shipping.elf_8feca873.json";
  ScopedCheatFiles files({name});
  TEST_ASSERT_TRUE(files.create(name));

  const std::string expected = ScopedCheatFiles::path(name);
  const std::string actual = CheatRepository::resolvePath(
      makeGame("CUSA02343", "01.00", "big2-ps4_Shipping.elf"));
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  TEST_ASSERT_TRUE(CheatRepository::resolvePath(
                       makeGame("CUSA02343", "01.00", "eboot.bin"))
                       .empty());
  return 0;
}

int test_game_name_prefix_resolves() {
  constexpr const char *name =
      "Assassins-Creed-Mirage_PPSA07231_01.012.000.ShnExt";
  ScopedCheatFiles files({name});
  TEST_ASSERT_TRUE(files.create(name));

  const std::string expected = ScopedCheatFiles::path(name);
  const std::string actual = CheatRepository::resolvePath(
      makeGame("PPSA07231", "01.012.000", "eboot.bin"));
  TEST_ASSERT_STREQ(expected.c_str(), actual.c_str());
  return 0;
}

int test_file_signature_identity() {
  constexpr const char *name = "PPSA17180_01.004.000.json";
  ScopedCheatFiles files({name});
  TEST_ASSERT_TRUE(files.create(name));

  litehen::cheats::FileSignature first;
  litehen::cheats::FileSignature second;
  const std::string path = ScopedCheatFiles::path(name);
  TEST_ASSERT_TRUE(CheatRepository::statSignature(path, first));
  TEST_ASSERT_TRUE(CheatRepository::statSignature(path, second));
  TEST_ASSERT_TRUE(first == second);
  TEST_ASSERT_TRUE(first.sameIdentity(second));
  TEST_ASSERT_STREQ(path.c_str(), first.path.c_str());
  TEST_ASSERT_TRUE(CheatRepository::fileExists(path));
  TEST_ASSERT_TRUE(!CheatRepository::fileExists(""));
  return 0;
}

} // namespace

int test_expand_hashed_siblings() {
  constexpr const char *a = "PPSA38500_01.002.001_390f5cb7.json";
  constexpr const char *b = "PPSA38500_01.002.001_5726f32e.json";
  constexpr const char *c = "PPSA38500_01.002.001_784251f4.json";
  constexpr const char *other_ver = "PPSA38500_01.003.000_11111111.json";
  constexpr const char *other_game = "PPSA38501_01.002.001_22222222.json";
  ScopedCheatFiles files({a, b, c, other_ver, other_game});
  for (const char *n : {a, b, c, other_ver, other_game}) {
    TEST_ASSERT_TRUE(files.create(n));
  }

  /* Il file scelto ha il codice: si leggono tutti quelli dello stesso gioco
   * e versione, in ordine di nome. */
  const std::vector<std::string> all =
      CheatRepository::expandHashedSiblings(ScopedCheatFiles::path(b));
  TEST_ASSERT_EQ_INT(3, (int)all.size());
  const std::string pa = ScopedCheatFiles::path(a);
  const std::string pb = ScopedCheatFiles::path(b);
  const std::string pc = ScopedCheatFiles::path(c);
  TEST_ASSERT_STREQ(pa.c_str(), all[0].c_str());
  TEST_ASSERT_STREQ(pb.c_str(), all[1].c_str());
  TEST_ASSERT_STREQ(pc.c_str(), all[2].c_str());
  return 0;
}

int test_expand_same_process_only() {
  constexpr const char *zm_json = "CUSA57548_01.10_codzm.elf_d3d43330.json";
  constexpr const char *zm_mc4 = "CUSA57548_01.10_codzm.elf_8febe0cd.mc4";
  constexpr const char *mp_mc4 = "CUSA57548_01.10_codmp.elf_b5e4139e.mc4";
  ScopedCheatFiles files({zm_json, zm_mc4, mp_mc4});
  for (const char *n : {zm_json, zm_mc4, mp_mc4}) {
    TEST_ASSERT_TRUE(files.create(n));
  }
  const std::string pzj = ScopedCheatFiles::path(zm_json);
  const std::string pzm = ScopedCheatFiles::path(zm_mc4);
  const std::string pmp = ScopedCheatFiles::path(mp_mc4);

  /* Zombie: i due file di codzm.elf, non quello del multigiocatore. */
  const std::vector<std::string> zm = CheatRepository::expandHashedSiblings(pzj);
  TEST_ASSERT_EQ_INT(2, (int)zm.size());
  TEST_ASSERT_STREQ(pzm.c_str(), zm[0].c_str());
  TEST_ASSERT_STREQ(pzj.c_str(), zm[1].c_str());

  const std::vector<std::string> mp = CheatRepository::expandHashedSiblings(pmp);
  TEST_ASSERT_EQ_INT(1, (int)mp.size());
  TEST_ASSERT_STREQ(pmp.c_str(), mp[0].c_str());
  return 0;
}

int test_expand_without_hash_is_single() {
  constexpr const char *plain = "PPSA38502_01.002.001.json";
  constexpr const char *hashed = "PPSA38502_01.002.001_390f5cb7.json";
  ScopedCheatFiles files({plain, hashed});
  TEST_ASSERT_TRUE(files.create(plain));
  TEST_ASSERT_TRUE(files.create(hashed));

  const std::string plain_path = ScopedCheatFiles::path(plain);
  const std::vector<std::string> one =
      CheatRepository::expandHashedSiblings(plain_path);
  TEST_ASSERT_EQ_INT(1, (int)one.size());
  TEST_ASSERT_STREQ(plain_path.c_str(), one[0].c_str());
  return 0;
}

int test_expand_caps_at_sixteen() {
  std::vector<std::string> names;
  char buf[64];
  for (int i = 0; i < 20; ++i) {
    std::snprintf(buf, sizeof(buf), "PPSA38503_01.002.001_%08x.json", 0x1000 + i);
    names.emplace_back(buf);
  }
  CheatRepository::ensureCheatsDir();
  for (const std::string &n : names) {
    TEST_ASSERT_TRUE(touch_file(ScopedCheatFiles::path(n.c_str()).c_str()));
  }
  const std::vector<std::string> got = CheatRepository::expandHashedSiblings(
      ScopedCheatFiles::path(names[5].c_str()));
  for (const std::string &n : names) {
    ::unlink(ScopedCheatFiles::path(n.c_str()).c_str());
  }
  TEST_ASSERT_EQ_INT(16, (int)got.size());
  return 0;
}

int test_delete_game_files_only_that_game_and_version() {
  constexpr const char *h1 = "PPSA38600_01.002.001_aaaaaaaa.json";
  constexpr const char *h2 = "PPSA38600_01.002.001_bbbbbbbb.json";
  constexpr const char *plain = "PPSA38600_01.002.001.json";
  constexpr const char *proc = "PPSA38600_01.002.001_worker.bin.json";
  constexpr const char *other_ver = "PPSA38600_01.003.000_11111111.json";
  constexpr const char *other_game = "PPSA38601_01.002.001_22222222.json";
  ScopedCheatFiles files({h1, h2, plain, proc, other_ver, other_game});
  for (const char *n : {h1, h2, plain, proc, other_ver, other_game}) {
    TEST_ASSERT_TRUE(files.create(n));
  }

  TEST_ASSERT_EQ_INT(4, CheatRepository::deleteGameFiles("PPSA38600", "01.002.001"));
  TEST_ASSERT_TRUE(!CheatRepository::fileExists(ScopedCheatFiles::path(h1)));
  TEST_ASSERT_TRUE(!CheatRepository::fileExists(ScopedCheatFiles::path(h2)));
  TEST_ASSERT_TRUE(!CheatRepository::fileExists(ScopedCheatFiles::path(plain)));
  TEST_ASSERT_TRUE(!CheatRepository::fileExists(ScopedCheatFiles::path(proc)));
  TEST_ASSERT_TRUE(CheatRepository::fileExists(ScopedCheatFiles::path(other_ver)));
  TEST_ASSERT_TRUE(CheatRepository::fileExists(ScopedCheatFiles::path(other_game)));
  /* Seconda volta: niente da eliminare. */
  TEST_ASSERT_EQ_INT(0, CheatRepository::deleteGameFiles("PPSA38600", "01.002.001"));
  return 0;
}

int test_delete_game_files_rejects_bad_input() {
  TEST_ASSERT_EQ_INT(-1, CheatRepository::deleteGameFiles("../etc", "01.00"));
  TEST_ASSERT_EQ_INT(-1, CheatRepository::deleteGameFiles("PPSA38600", "../1"));
  TEST_ASSERT_EQ_INT(-1, CheatRepository::deleteGameFiles("PPSA38600", "unknown"));
  TEST_ASSERT_EQ_INT(-1, CheatRepository::deleteGameFiles("", "01.00"));
  TEST_ASSERT_EQ_INT(-1, CheatRepository::deleteGameFiles("PPSA38600", ""));
  return 0;
}

extern "C" int test_cheat_repository_suite(void) {
  int failures = 0;
  failures += litehen_test_run("repository.compatibility_alias",
                             test_compatibility_alias_for_eboot);
  failures += litehen_test_run("repository.standard_priority",
                             test_standard_name_has_priority);
  failures += litehen_test_run("repository.process_priority",
                             test_process_name_has_priority);
  failures += litehen_test_run("repository.non_eboot_rejects_alias",
                             test_alias_is_not_used_for_other_processes);
  failures += litehen_test_run("repository.multiple_hashes_lexicographic",
                             test_multiple_hashes_pick_lexicographic);
  failures += litehen_test_run("repository.exact_hash_wins",
                             test_exact_hash_wins_among_aliases);
  failures += litehen_test_run("repository.deleted_cache_rescan",
                             test_deleted_cached_alias_is_rescanned);
  failures += litehen_test_run("repository.thousands_standard_name",
                             test_thousands_of_files_do_not_block_standard_name);
  failures +=
      litehen_test_run("repository.thousands_compatibility_alias",
                     test_thousands_of_files_do_not_block_compatibility_alias);
  failures += litehen_test_run("repository.unknown_version",
                             test_unknown_version_is_rejected);
  failures += litehen_test_run("repository.json_outranks_shn_alias",
                             test_json_alias_outranks_shn_alias);
  failures += litehen_test_run("repository.worker_bin_not_eboot_alias",
                             test_real_process_file_is_not_eboot_alias);
  failures += litehen_test_run("repository.eboot_without_bin",
                             test_eboot_without_bin_suffix_uses_alias);
  failures += litehen_test_run("repository.file_signature",
                             test_file_signature_identity);
  failures += litehen_test_run("repository.process_hash_matches",
                             test_process_hash_matches_running_process);
  failures += litehen_test_run("repository.process_beats_generic",
                             test_process_scoped_beats_generic);
  failures += litehen_test_run("repository.generic_fallback_process",
                             test_generic_fallback_for_unknown_process);
  failures += litehen_test_run("repository.underscored_process_hash",
                             test_underscored_process_hash);
  failures += litehen_test_run("repository.expand_hashed_siblings",
                             test_expand_hashed_siblings);
  failures += litehen_test_run("repository.expand_same_process_only",
                             test_expand_same_process_only);
  failures += litehen_test_run("repository.expand_without_hash_single",
                             test_expand_without_hash_is_single);
  failures += litehen_test_run("repository.expand_caps_at_sixteen",
                             test_expand_caps_at_sixteen);
  failures += litehen_test_run("repository.delete_game_files",
                             test_delete_game_files_only_that_game_and_version);
  failures += litehen_test_run("repository.delete_rejects_bad_input",
                             test_delete_game_files_rejects_bad_input);
  failures += litehen_test_run("repository.game_name_prefix",
                             test_game_name_prefix_resolves);
  return failures;
}

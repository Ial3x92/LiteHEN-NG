#include "test_harness.h"

#include "util_language.h"

#include <litehen/notify_i18n.h>

void litehen_test_system_language_configure(int result, int value);

static int test_refresh_preserves_last_valid_language(void) {
  litehen_test_system_language_configure(0, 11);
  TEST_ASSERT_TRUE(util_refresh_system_language());
  TEST_ASSERT_EQ_INT(11, util_cached_system_language());
  util_apply_ui_language(0);
  TEST_ASSERT_EQ_INT(LITEHEN_NOTIFY_LANG_ZH_HANS, litehen_notify_get_language());

  litehen_test_system_language_configure(-1, 1);
  TEST_ASSERT_TRUE(!util_refresh_system_language());
  TEST_ASSERT_EQ_INT(11, util_cached_system_language());
  util_apply_ui_language(0);
  TEST_ASSERT_EQ_INT(LITEHEN_NOTIFY_LANG_ZH_HANS, litehen_notify_get_language());

  litehen_test_system_language_configure(0, 1);
  TEST_ASSERT_TRUE(util_refresh_system_language());
  TEST_ASSERT_EQ_INT(1, util_cached_system_language());
  util_apply_ui_language(0);
  TEST_ASSERT_EQ_INT(LITEHEN_NOTIFY_LANG_EN, litehen_notify_get_language());
  return 0;
}

int test_util_language_suite(void) {
  return litehen_test_run("util_language.refresh_preserves_last_valid",
                        test_refresh_preserves_last_valid_language);
}

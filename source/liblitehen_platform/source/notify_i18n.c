/* Copyright (C) 2025 OnionHEN / LightningMods */
/* Modifications (C) 2026 LiteHEN / Ial3x92 */

#include <litehen/notify_i18n.h>

#include <stdatomic.h>
#include <stddef.h>
#include <string.h>

/* Generated from source/i18n locale catalogs at build time. */
#include "notify_i18n_catalog.inc"

static atomic_int gLanguage = ATOMIC_VAR_INIT(LITEHEN_NOTIFY_LANG_EN);

static int language_is_known(litehen_notify_language_t language) {
  return language >= LITEHEN_NOTIFY_LANG_ZH_HANS &&
         language <= LITEHEN_NOTIFY_LANG_TH;
}

static const char *locale_id_for_language(litehen_notify_language_t language) {
  switch (language) {
  case LITEHEN_NOTIFY_LANG_ZH_HANS:
    return "zh-Hans";
  case LITEHEN_NOTIFY_LANG_AR:
    return "ar";
  case LITEHEN_NOTIFY_LANG_ZH_HANT:
    return "zh-Hant";
  case LITEHEN_NOTIFY_LANG_JA:
    return "ja";
  case LITEHEN_NOTIFY_LANG_FR:
    return "fr";
  case LITEHEN_NOTIFY_LANG_DE:
    return "de";
  case LITEHEN_NOTIFY_LANG_KO:
    return "ko";
  case LITEHEN_NOTIFY_LANG_ES:
    return "es";
  case LITEHEN_NOTIFY_LANG_PT_BR:
    return "pt-BR";
  case LITEHEN_NOTIFY_LANG_IT:
    return "it";
  case LITEHEN_NOTIFY_LANG_RU:
    return "ru";
  case LITEHEN_NOTIFY_LANG_PL:
    return "pl";
  case LITEHEN_NOTIFY_LANG_TH:
    return "th";
  case LITEHEN_NOTIFY_LANG_EN:
  default:
    return "en";
  }
}

static int locale_index_for_language(litehen_notify_language_t language) {
  const char *id = locale_id_for_language(language);
  int i;

  for (i = 0; i < I18N_LOCALE_COUNT; ++i) {
    if (strcmp(kI18nLocaleIds[i], id) == 0)
      return i;
  }
  return kI18nLocaleFallback;
}

void litehen_notify_set_language(litehen_notify_language_t language) {
  if (!language_is_known(language))
    language = LITEHEN_NOTIFY_LANG_EN;
  atomic_store_explicit(&gLanguage, language, memory_order_relaxed);
}

litehen_notify_language_t litehen_notify_get_language(void) {
  return (litehen_notify_language_t)atomic_load_explicit(&gLanguage,
                                                        memory_order_relaxed);
}

litehen_notify_language_t litehen_notify_resolve_language(int ui_language,
                                                       int system_language) {
  switch (ui_language) {
  case 1:
    return LITEHEN_NOTIFY_LANG_ZH_HANS;
  case 2:
    return LITEHEN_NOTIFY_LANG_EN;
  case 3:
    return LITEHEN_NOTIFY_LANG_AR;
  case 4:
    return LITEHEN_NOTIFY_LANG_ZH_HANT;
  case 5:
    return LITEHEN_NOTIFY_LANG_JA;
  case 6:
    return LITEHEN_NOTIFY_LANG_FR;
  case 7:
    return LITEHEN_NOTIFY_LANG_DE;
  case 8:
    return LITEHEN_NOTIFY_LANG_KO;
  case 9:
    return LITEHEN_NOTIFY_LANG_ES;
  case 10:
    return LITEHEN_NOTIFY_LANG_PT_BR;
  case 11:
    return LITEHEN_NOTIFY_LANG_IT;
  case 12:
    return LITEHEN_NOTIFY_LANG_RU;
  case 13:
    return LITEHEN_NOTIFY_LANG_PL;
  case 14:
    return LITEHEN_NOTIFY_LANG_TH;
  default:
    break;
  }

  /* SCE_SYSTEM_SERVICE_PARAM_ID_LANG */
  switch (system_language) {
  case 0: /* Japanese */
    return LITEHEN_NOTIFY_LANG_JA;
  case 2:  /* French */
  case 22: /* French (Canada) */
    return LITEHEN_NOTIFY_LANG_FR;
  case 3:  /* Spanish */
  case 20: /* Spanish (Latin America) */
    return LITEHEN_NOTIFY_LANG_ES;
  case 4: /* German */
    return LITEHEN_NOTIFY_LANG_DE;
  case 5: /* Italian */
    return LITEHEN_NOTIFY_LANG_IT;
  case 7:  /* Portuguese (Portugal) */
  case 17: /* Portuguese (Brazil) */
    return LITEHEN_NOTIFY_LANG_PT_BR;
  case 8: /* Russian */
    return LITEHEN_NOTIFY_LANG_RU;
  case 9: /* Korean */
    return LITEHEN_NOTIFY_LANG_KO;
  case 10: /* Traditional Chinese */
    return LITEHEN_NOTIFY_LANG_ZH_HANT;
  case 11: /* Simplified Chinese */
    return LITEHEN_NOTIFY_LANG_ZH_HANS;
  case 16: /* Polish */
    return LITEHEN_NOTIFY_LANG_PL;
  case 21: /* Arabic */
    return LITEHEN_NOTIFY_LANG_AR;
  case 27: /* Thai */
    return LITEHEN_NOTIFY_LANG_TH;
  default:
    return LITEHEN_NOTIFY_LANG_EN;
  }
}

void litehen_notify_apply_ui_language(int ui_language, int system_language) {
  litehen_notify_set_language(
      litehen_notify_resolve_language(ui_language, system_language));
}

const char *litehen_notify_tr(const char *key) {
  const int idx = locale_index_for_language(litehen_notify_get_language());
  size_t i;

  if (!key)
    return "";

  for (i = 0; i < sizeof(kTranslations) / sizeof(kTranslations[0]); ++i) {
    if (strcmp(kTranslations[i].key, key) == 0)
      return kTranslations[i].text[idx];
  }
  return key;
}

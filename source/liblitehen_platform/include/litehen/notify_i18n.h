/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Process-local localization for user-facing notification text.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum litehen_notify_language {
  LITEHEN_NOTIFY_LANG_ZH_HANS = 0,
  LITEHEN_NOTIFY_LANG_EN = 1,
  LITEHEN_NOTIFY_LANG_AR = 2,
  LITEHEN_NOTIFY_LANG_ZH_HANT = 3,
  LITEHEN_NOTIFY_LANG_JA = 4,
  LITEHEN_NOTIFY_LANG_FR = 5,
  LITEHEN_NOTIFY_LANG_DE = 6,
  LITEHEN_NOTIFY_LANG_KO = 7,
  LITEHEN_NOTIFY_LANG_ES = 8,
  LITEHEN_NOTIFY_LANG_PT_BR = 9,
  LITEHEN_NOTIFY_LANG_IT = 10,
  LITEHEN_NOTIFY_LANG_RU = 11,
  LITEHEN_NOTIFY_LANG_PL = 12,
  LITEHEN_NOTIFY_LANG_TH = 13,
} litehen_notify_language_t;

/** Select the resolved language used by plain and rich notifications. */
void litehen_notify_set_language(litehen_notify_language_t language);

/** Return the currently selected notification language. */
litehen_notify_language_t litehen_notify_get_language(void);

/**
 * Resolve the shared toolbox language setting.
 * ui_language: 0=system, 1=zh-Hans, 2=en, 3=ar, 4=zh-Hant, 5=ja, 6=fr,
 * 7=de, 8=ko, 9=es, 10=pt-BR, 11=it, 12=ru, 13=pl, 14=th.
 * system_language is the value returned for SCE_SYSTEM_SERVICE_PARAM_ID_LANG
 * (0=Japanese, 2/22=French, 3/20=Spanish, 4=German, 5=Italian,
 * 7/17=Portuguese, 8=Russian, 9=Korean, 10=zh-Hant, 11=zh-Hans,
 * 16=Polish, 21=Arabic, 27=Thai; anything else follows English).
 */
litehen_notify_language_t litehen_notify_resolve_language(int ui_language,
                                                       int system_language);

/** Select a language from the shared setting and PS5 system language. */
void litehen_notify_apply_ui_language(int ui_language, int system_language);

/** Translate a stable notification key; unknown keys are returned unchanged. */
const char *litehen_notify_tr(const char *key);

#ifdef __cplusplus
}
#endif

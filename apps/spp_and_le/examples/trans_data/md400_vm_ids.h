/* SPDX-License-Identifier: Apache-2.0 */
#ifndef MD400_VM_IDS_H
#define MD400_VM_IDS_H

/* Every VM record id Nexfoot uses lives in this file and nowhere else.
 *
 * Two stores share the id space (md400_preset_storage.c routes them):
 *   @sdk      JieLi VM (syscfg). The SDK and its BLE library keep their own
 *             records here (include_lib/system/syscfg_id.h and
 *             apps/spp_and_le/include/user_cfg_id.h); 61-127 is the library's.
 *   @journal  Nexfoot's append-only journal at 0x5a000. Only Nexfoot writes it.
 *
 * tools/vm_id_check.py runs before every build. It fails when an @sdk id
 * equals an SDK id or sits in the library band, when two ids in one store
 * overlap, when a tag disagrees with the routing macros below, or when code
 * passes a bare number to syscfg_read/syscfg_write. Add new ids here with a
 * tag; prefer @journal, which cannot collide with the SDK.
 *
 * History: play labels and templates once sat at 43/63/83 and collided with
 * SDK BLE items; even a read of those ids can make the SDK treat a BLE item
 * as one of our records, so never probe them. The main-screen title first
 * shipped at 109 (VM_BLE_LOCAL_INFO), which the BLE library rewrites on boot.
 */

/* ---- @sdk: JieLi VM ---- */
#define MD400_VM_GROUP_IDS_A        19, 20, 21, 32, 33      /* @sdk preset groups, slot A */
#define MD400_VM_GROUP_IDS_B        34, 35, 37, 38, 39      /* @sdk preset groups, slot B */
#define MD400_VM_LEGACY_STORE_ID    41                      /* @sdk pre-v3 store, slot A */
#define MD400_VM_LEGACY_STORE_ID_B  42                      /* @sdk pre-v3 store, slot B */
/* 103-108 sit in the library band. They predate this check, no SDK header
 * names them and devices have used them since the first release; keep them,
 * but never add another id below 128 to the SDK store. */
#define MD400_VM_OTA_FLAG_ID        103                     /* @sdk */
#define MD400_VM_BT_ENABLE_ID       104                     /* @sdk */
#define MD400_VM_PEDAL_MODE_ID      105                     /* @sdk */
#define MD400_VM_PEDAL_CAL_ID       106                     /* @sdk */
#define MD400_VM_THEME_ID           107                     /* @sdk */
#define MD400_VM_BACKGROUND_ID      108                     /* @sdk */
/* Same number as the journal's pedal names, but a different store: the board
 * code calls the SDK syscfg directly. Journal reads of 249 that miss fall back
 * to this record and are rejected by the pedal-names magic check. */
#define MD400_VM_WDT_BOOT_GUARD_ID  249                     /* @sdk-direct */

/* ---- @journal: Nexfoot journal ---- */
#define MD400_VM_PRESET_RECORD_IDS  1, 2, 3, 4, 5, 6, 7, 8, 9, 10, \
                                    11, 12, 13, 14, 17, 18, 22, 23, 24, 25 /* @journal */
#define MD400_VM_PRESET_HEADER_ID   15                      /* @journal */
#define MD400_VM_PRESET_HEADER_ID_B 16                      /* @journal */
#define MD400_VM_PEDAL_BANK_FIRST_ID 128                    /* @journal */
#define MD400_VM_PEDAL_BANK_COUNT   60                      /* 20 presets x 3 records */
#define MD400_VM_PEDAL_BANK_HEADER_ID 188                   /* @journal */
#define MD400_VM_PLAY_LABEL_FIRST_ID 189                    /* @journal */
#define MD400_VM_PLAY_LABEL_COUNT   20
#define MD400_VM_SYSEX_TEMPLATE_FIRST_ID 209                /* @journal */
#define MD400_VM_SYSEX_TEMPLATE_COUNT 20
#define MD400_VM_CUSTOM_TEMPLATE_FIRST_ID 229               /* @journal */
#define MD400_VM_CUSTOM_TEMPLATE_COUNT 20
#define MD400_VM_PEDAL_NAMES_ID     249                     /* @journal */
#define MD400_VM_DAW_APP_FIRST_ID   250                     /* @journal app per host 1-2 */
#define MD400_VM_DAW_APP_COUNT      2
#define MD400_VM_TITLE_ID           252                     /* @journal "MD4N" + main-screen title */
#define MD400_VM_TITLE_MODE_ID      253                     /* @journal "MD4M" + 0 custom text / 1 GT-1000 patch name */
#define MD400_VM_JOURNAL_MIGRATION_ID 254                   /* @journal UBOOT layout migration seed */
#define MD400_VM_JOURNAL_MIGRATED_ID 255                    /* @journal migration completion mark */

/* Routing. Journal ids that older firmware kept in the SDK VM: on a journal
 * miss the read falls back to the SDK record, and boot migrates it once. */
#define MD400_VM_JOURNAL_MIGRATED(id) \
    (((id) >= 1 && (id) <= 18) || ((id) >= 22 && (id) <= 25) || \
     ((id) >= 128 && (id) <= 249))
/* Journal ids that never existed in the SDK VM: no fallback, no migration. */
#define MD400_VM_JOURNAL_ONLY(id) \
    (((id) >= 250 && (id) <= 253))
/* Journal bookkeeping records, never routed through syscfg_read/write. */
#define MD400_VM_JOURNAL_INTERNAL(id) \
    (((id) >= 254 && (id) <= 255))

#endif

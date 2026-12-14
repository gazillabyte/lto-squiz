// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/app_resources.h
 * @brief Assign stable Windows dialog, control, icon and localized-string identifiers.
 * @details These identifiers bind resource templates to desktop code and property-grid descriptions. Dialog identifiers start at 100 and remain stable across instances; new identifiers must not collide with the numeric grid-field string ranges in app.rc.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#define IDI_LTO_SQUIZ 101
#define IDD_CONNECTION 100
#define IDC_ENDPOINT 1001
#define IDC_USERID 1002
#define IDC_PASSWORD 1003
#define IDC_CONNECTION_GRID 1004
#define IDD_JSON_REPORT 101
#define IDC_JSON_GRID 1005

#define IDD_ABOUT 102
#define IDS_FIELD_UNKNOWN 2900
#define IDS_FIELD_ITEM 2901

#define IDR_SCAN_MENU 204
#define ID_HELP_ABOUT 40001

#define IDS_CM_TITLE 2800
#define IDS_ABOUT_TITLE 2801
#define IDS_CONNECTION_TITLE 2802
#define IDS_ENDPOINT_LABEL 2803
#define IDS_ENDPOINT_HELP 2804
#define IDS_USER_LABEL 2805
#define IDS_USER_HELP 2806
#define IDS_PASSWORD_LABEL 2807
#define IDS_PASSWORD_HELP 2808
#define IDS_CONNECTION_LOAD_ERROR 2809
#define IDS_CLOSE 2810
#define IDS_SAVE 2811
#define IDS_CANCEL 2812
#define IDS_CONNECTION_FOOTER 2813
#define IDS_DIALOG_INIT_ERROR 2814
#define IDC_CONNECTION_FOOTER 1006

#define IDS_MOUNT_LATEST 2815
#define IDS_MOUNT_PREVIOUS 2816
#define IDS_MOUNT_DESCRIPTION 2817

#define IDS_MOUNT_NUMBER 2818

#define IDC_SCAN_TABS 1007

#define ID_SCAN_DETACH 40002
#define ID_OPTIONS_CM_UPDATES 40003

#define IDS_SCAN_TITLE 2819

#define IDB_LTFS_BADGE 105

#define IDC_SCAN_PROGRESS 1008
#define IDC_SCAN_STATUS 1009
#define IDS_SCAN_READING 2820
#define IDS_SCAN_DECODING 2821
#define IDS_SCAN_SAVING 2822
#define IDS_SCAN_UPLOADING 2823
#define IDS_SCAN_WAITING 2824
#define IDS_SCAN_CALLBACK 2825
#define IDS_SCAN_COMPLETE 2826
#define IDS_SCAN_DELIVERY_ERROR 2827
#define IDS_SCAN_FAILED 2828
#define IDS_SCAN_PREVIOUS 2829
#define IDS_SCAN_NO_DATA 2830
#define IDS_SCAN_HTTP_STATUS 2831
#define IDS_SCAN_CALLBACK_STATUS 2832
#define IDS_SCAN_RETAINED 2833
#define IDS_SCAN_UPLOAD_SKIPPED 2834
#define IDS_SCAN_CALLBACK_OK 2835
#define IDS_SCAN_CALLBACK_FAILED 2836
#define IDS_SAVED_REPORT 2837

// Manufacturer artwork supplied for the property grid and torn-window icons.
#define IDI_MFR_ADIC 2100
#define IDI_MFR_CERTANCE 2101
#define IDI_MFR_DELL 2102
#define IDI_MFR_EMTEC 2103
#define IDI_MFR_EXABYTE 2104
#define IDI_MFR_FUJIFILM 2105
#define IDI_MFR_FUJITSU 2106
#define IDI_MFR_HP 2107
#define IDI_MFR_HPE 2108
#define IDI_MFR_IBM 2109
#define IDI_MFR_IMATION 2110
#define IDI_MFR_LENOVO 2111
#define IDI_MFR_MAXELL 2112
#define IDI_MFR_NEC 2113
#define IDI_MFR_ORACLE 2114
#define IDI_MFR_OVERLAND 2115
#define IDI_MFR_QUANTEGY 2116
#define IDI_MFR_QUANTUM 2117
#define IDI_MFR_RPS 2118
#define IDI_MFR_SEAGATE 2119
#define IDI_MFR_SONY 2120
#define IDI_MFR_SPECTRA 2121
#define IDI_MFR_STK 2122
#define IDI_MFR_STORAGETEK 2123
#define IDI_MFR_SUN 2124
#define IDI_MFR_TANDBERG_STORAGE 2125
#define IDI_MFR_TANDBERG 2126
#define IDI_MFR_TDK 2127
#define IDI_MFR_UNKNOWN 2128
#define IDI_MFR_VERBATIM 2129

#define IDD_CM_REGISTRATION 103
#define IDC_CM_REGISTRATION_GRID 1010
#define IDS_CM_UPDATE_MENU 3400
#define IDS_CM_REGISTRATION_TITLE 3401
#define IDS_CM_BARCODE_LABEL 3402
#define IDS_CM_BARCODE_HELP 3403
#define IDS_CM_WRITE 3404
#define IDS_CM_CANCEL 3405
#define IDS_CM_UNASSIGNED 3406
#define IDS_CM_OWNER_LABEL 3407
#define IDS_CM_RESELLER_LABEL 3408
#define IDS_CM_ORDER_LABEL 3409
#define IDS_CM_UUID_HELP 3410
#define IDS_OPTIONS_MENU 3411
#define IDS_CM_UPDATED_TITLE 3412
#define IDS_CM_UPDATED_MESSAGE 3413

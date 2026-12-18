//
// Based on the Microsoft Windows credential provider sample
// (SampleV2CredentialProvider), modified for DoubleCheck.
// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License; see THIRD_PARTY_NOTICES.txt.
//
#pragma once

// Icon resource
#define IDI_2FA_ICON                100

// String resources  
#define IDS_CREDENTIAL_PROVIDER_LABEL   200
#define IDS_CREDENTIAL_PROVIDER_INFO    201

// Dialog resources
#define IDD_2FA_SETUP_DIALOG            300
#define IDC_SETUP_HEADLINE              301
#define IDC_SETUP_CONTINUE              302
#define IDC_SETUP_SKIP                  303
#define IDC_SETUP_OK                    304

// Enhanced OTP setup controls
#define IDC_TOTP_SETUP_BUTTON           310
#define IDC_HOTP_SETUP_BUTTON           311
#define IDC_YUBIKEY_SETUP_BUTTON        312
#define IDC_YUBIKEY_OTP_SETUP_BUTTON    313
#define IDC_SETUP_INSTRUCTIONS          314
#define IDC_SKIP_DEBUG                  320

// New dynamic dialog controls
#define IDC_METHOD_GROUP                321
#define IDC_TOTP_RADIO                  322
#define IDC_HOTP_RADIO                  323
#define IDC_CONTINUE_SETUP              324
#define IDC_SETUP_CONTENT_GROUP         325
#define IDC_SECRET_LABEL                326
#define IDC_CODE_LABEL                  327
#define IDC_BACK_BUTTON                 328

// Icons
#define IDI_TOTP_ICON                   101
#define IDI_HOTP_ICON                   102

// QR Code Registration Dialog
#define IDD_QR_REGISTRATION_DIALOG      400
#define IDC_QR_CODE_IMAGE              401
#define IDC_QR_INSTRUCTIONS            402
#define IDC_QR_SECRET_LABEL            403
#define IDC_QR_SECRET_TEXT             404
#define IDC_QR_OTP_INPUT               405
#define IDC_QR_VERIFY_BUTTON           406
#define IDC_QR_CANCEL_BUTTON           407

// YubiKey Setup Dialogs
#define IDD_YUBIKEY_OPTIONS_DIALOG      799
#define IDC_YUBIKEY_PROGRAM_AND_TEST    790
#define IDC_YUBIKEY_STATUS              791
#define IDC_YUBIKEY_TEST_LABEL          792
#define IDC_YUBIKEY_TEST_CODE           793
#define IDC_YUBIKEY_RESULT              794
#define IDC_YUBIKEY_SETUP_TOTP_BUTTON   795
#define IDC_YUBIKEY_SETUP_OTP_BUTTON    796

#define IDD_YUBIKEY_SETUP_DIALOG        800
#define IDC_YUBIKEY_HEADLINE            801
#define IDC_YUBIKEY_INSTRUCTIONS        802
#define IDC_YUBIKEY_DEVICE_NAME         803
#define IDC_YUBIKEY_SLOT_COMBO          804
#define IDC_YUBIKEY_ACCOUNT_NAME        805
#define IDC_YUBIKEY_CONTINUE            806
#define IDC_YUBIKEY_TOTP_RADIO          807
#define IDC_YUBIKEY_HOTP_RADIO          808
#define IDC_YUBIKEY_OTP_RADIO           809
#define IDC_YUBIKEY_SLOT1_RADIO         810
#define IDC_YUBIKEY_SLOT2_RADIO         811
#define IDC_YUBIKEY_OTP_GROUP           812
#define IDC_YUBIKEY_OATH_GROUP          813

// YubiKey OTP Setup Dialog (separate from OATH)
#define IDD_YUBIKEY_OTP_SETUP_DIALOG    830
#define IDC_YUBIKEY_INITIALIZE          831
#define IDC_YUBIKEY_PROGRAM             832
#define IDC_YUBIKEY_PROGRAM_GROUP       833
#define IDC_YUBIKEY_TEST_GROUP          834
#define IDC_YUBIKEY_TEST_INPUT          835
#define IDC_YUBIKEY_TEST_VERIFY         836

#define IDD_YUBIKEY_VERIFY_DIALOG       820
#define IDC_YUBIKEY_ACCOUNT_DISPLAY     821
#define IDC_YUBIKEY_SECRET_DISPLAY      822
#define IDC_YUBIKEY_SLOT_DISPLAY        823
#define IDC_YUBIKEY_CODE_INPUT          824
#define IDC_YUBIKEY_VERIFY              825
#define IDC_YUBIKEY_BACK                826
#define IDC_YUBIKEY_GENERATE            827

// Simple OTP Setup Dialog
#define IDD_OTP_SETUP_DIALOG            700
#define IDC_OTP_TITLE                   701
#define IDC_OTP_INSTRUCTIONS            702
#define IDC_OTP_SECRET_TEXT             703
#define IDC_OTP_CODE_INPUT              704
#define IDC_OTP_VERIFY_BUTTON           705
#define IDC_OTP_CANCEL_BUTTON           706

// Standard Windows constants
#ifndef IDC_STATIC
#define IDC_STATIC                     -1
#endif


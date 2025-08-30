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
#define IDC_SETUP_INSTRUCTIONS          312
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

// YubiKey OATH Setup Dialogs
#define IDD_YUBIKEY_SETUP_DIALOG        800
#define IDC_YUBIKEY_HEADLINE            801
#define IDC_YUBIKEY_INSTRUCTIONS        802
#define IDC_YUBIKEY_DEVICE_NAME         803
#define IDC_YUBIKEY_SLOT_COMBO          804
#define IDC_YUBIKEY_ACCOUNT_NAME        805
#define IDC_YUBIKEY_CONTINUE            806
#define IDC_YUBIKEY_TOTP_RADIO          807
#define IDC_YUBIKEY_HOTP_RADIO          808

#define IDD_YUBIKEY_VERIFY_DIALOG       810
#define IDC_YUBIKEY_ACCOUNT_DISPLAY     811
#define IDC_YUBIKEY_SECRET_DISPLAY      812
#define IDC_YUBIKEY_SLOT_DISPLAY        813
#define IDC_YUBIKEY_CODE_INPUT          814
#define IDC_YUBIKEY_VERIFY              815
#define IDC_YUBIKEY_BACK                816
#define IDC_YUBIKEY_GENERATE            817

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


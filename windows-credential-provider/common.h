//
// Based on the Microsoft Windows credential provider sample
// (SampleV2CredentialProvider), modified for DoubleCheck.
// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License; see THIRD_PARTY_NOTICES.txt.
//
// This file contains some global variables that describe what our
// sample tile looks like.  For example, it defines what fields a tile has
// and which fields show in which states of LogonUI. This sample illustrates
// multi-factor authentication with password and OTP.

#pragma once
#include "helpers.h"

// The indexes of each of the fields in our credential provider's tiles.
// Multi-factor: user name ("Other user" tile only), password, the technician's
// user name (LAPS-managed accounts only), OTP field, TOTP setup, and submit button.
// LogonUI shows the fields in this order.
enum SAMPLE_FIELD_ID
{
    SFI_USERNAME = 0,
    SFI_PASSWORD = 1,
    SFI_TECHNICIAN = 2,
    SFI_OTP_CODE = 3,
    SFI_SUBMIT_BUTTON = 4,
    SFI_TILEIMAGE = 5,
    SFI_FAILURE_TEXT = 6,
    SFI_QR_CODE_IMAGE = 7,
    SFI_SETUP_INSTRUCTION = 8,
    SFI_TOTP_INPUT = 9,
    SFI_SETUP_BUTTON = 10,
    SFI_GENERATE_CODE_BUTTON = 11,
    SFI_NUM_FIELDS = 12,
};

// The first value indicates when the tile is displayed (selected, not selected)
// the second indicates things like whether the field is enabled, whether it has key focus, etc.
struct FIELD_STATE_PAIR
{
    CREDENTIAL_PROVIDER_FIELD_STATE cpfs;
    CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE cpfis;
};

// These two arrays are seperate because a credential provider might
// want to set up a credential with various combinations of field state pairs
// and field descriptors.

// The field state value indicates whether the field is displayed
// in the selected tile, the deselected tile, or both.
// The Field interactive state indicates when
static const FIELD_STATE_PAIR s_rgFieldStatePairs[] =
{
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_USERNAME - shown on the "Other user" tile
    { CPFS_DISPLAY_IN_SELECTED_TILE,   CPFIS_FOCUSED },    // SFI_PASSWORD - initially visible and focused
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_TECHNICIAN - shown with the code for a LAPS-managed account
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_OTP_CODE - initially hidden
    { CPFS_DISPLAY_IN_SELECTED_TILE,   CPFIS_NONE    },    // SFI_SUBMIT_BUTTON
    { CPFS_DISPLAY_IN_SELECTED_TILE,   CPFIS_NONE    },    // SFI_TILEIMAGE
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_FAILURE_TEXT - initially hidden
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_QR_CODE_IMAGE - hidden until setup needed
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_SETUP_INSTRUCTION - hidden until setup needed
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_TOTP_INPUT - hidden until setup needed  
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_SETUP_BUTTON - hidden until setup needed
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_GENERATE_CODE_BUTTON - hidden until needed
};

// Field descriptors for unlock and logon.
static const CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR s_rgCredProvFieldDescriptors[] =
{
    { SFI_USERNAME,          CPFT_EDIT_TEXT,     const_cast<LPWSTR>(L"User name")                         },
    { SFI_PASSWORD,          CPFT_PASSWORD_TEXT, const_cast<LPWSTR>(L"Password")                          },
    { SFI_TECHNICIAN,        CPFT_EDIT_TEXT,     const_cast<LPWSTR>(L"Your own user name")               },
    { SFI_OTP_CODE,          CPFT_EDIT_TEXT,     const_cast<LPWSTR>(L"Verification Code")                },
    { SFI_SUBMIT_BUTTON,     CPFT_SUBMIT_BUTTON, const_cast<LPWSTR>(L"Submit")                           },
    { SFI_TILEIMAGE,         CPFT_TILE_IMAGE,    const_cast<LPWSTR>(L"Tile Image")                       },
    { SFI_FAILURE_TEXT,      CPFT_LARGE_TEXT,    const_cast<LPWSTR>(L"Error Message")                   },
    { SFI_QR_CODE_IMAGE,     CPFT_TILE_IMAGE,    const_cast<LPWSTR>(L"QR Code")                          },
    { SFI_SETUP_INSTRUCTION, CPFT_LARGE_TEXT,    const_cast<LPWSTR>(L"Scan QR code with authenticator app") },
    { SFI_TOTP_INPUT,        CPFT_EDIT_TEXT,     const_cast<LPWSTR>(L"Enter 6-digit code")               },
    { SFI_SETUP_BUTTON,      CPFT_COMMAND_LINK,  const_cast<LPWSTR>(L"Complete Setup")                  },
    { SFI_GENERATE_CODE_BUTTON, CPFT_COMMAND_LINK, const_cast<LPWSTR>(L"Generate Code")                },
};
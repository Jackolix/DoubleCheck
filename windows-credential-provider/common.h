//
// THIS CODE AND INFORMATION IS PROVIDED "AS IS" WITHOUT WARRANTY OF
// ANY KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING BUT NOT LIMITED TO
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND/OR FITNESS FOR A
// PARTICULAR PURPOSE.
//
// Copyright (c) Microsoft Corporation. All rights reserved.
//
// This file contains some global variables that describe what our
// sample tile looks like.  For example, it defines what fields a tile has
// and which fields show in which states of LogonUI. This sample illustrates
// multi-factor authentication with password and OTP.

#pragma once
#include "helpers.h"

// The indexes of each of the fields in our credential provider's tiles.
// Multi-factor: password, OTP field, and submit button
enum SAMPLE_FIELD_ID
{
    SFI_PASSWORD = 0,
    SFI_OTP_CODE = 1,
    SFI_SUBMIT_BUTTON = 2,
    SFI_TILEIMAGE = 3,
    SFI_FAILURE_TEXT = 4,
    SFI_NUM_FIELDS = 5,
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
    { CPFS_DISPLAY_IN_SELECTED_TILE,   CPFIS_FOCUSED },    // SFI_PASSWORD - initially visible and focused
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_OTP_CODE - initially hidden
    { CPFS_DISPLAY_IN_SELECTED_TILE,   CPFIS_NONE    },    // SFI_SUBMIT_BUTTON
    { CPFS_DISPLAY_IN_SELECTED_TILE,   CPFIS_NONE    },    // SFI_TILEIMAGE
    { CPFS_HIDDEN,                     CPFIS_NONE    },    // SFI_FAILURE_TEXT - initially hidden
};

// Field descriptors for unlock and logon.
static const CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR s_rgCredProvFieldDescriptors[] =
{
    { SFI_PASSWORD,          CPFT_PASSWORD_TEXT, const_cast<LPWSTR>(L"Password")                          },
    { SFI_OTP_CODE,          CPFT_EDIT_TEXT,     const_cast<LPWSTR>(L"Verification Code")                },
    { SFI_SUBMIT_BUTTON,     CPFT_SUBMIT_BUTTON, const_cast<LPWSTR>(L"Submit")                           },
    { SFI_TILEIMAGE,         CPFT_TILE_IMAGE,    const_cast<LPWSTR>(L"Tile Image")                       },
    { SFI_FAILURE_TEXT,      CPFT_LARGE_TEXT,    const_cast<LPWSTR>(L"Error Message")                   },
};
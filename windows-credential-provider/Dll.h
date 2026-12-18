//
// Based on the Microsoft Windows credential provider sample
// (SampleV2CredentialProvider), modified for DoubleCheck.
// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License; see THIRD_PARTY_NOTICES.txt.
//
#pragma once

// global dll hinstance
extern HINSTANCE g_hinst;
#define HINST_THISDLL g_hinst

void DllAddRef();
void DllRelease();

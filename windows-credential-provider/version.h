#pragma once

// The client's version, as it is reported to the server. It comes from the
// build, see Directory.Build.targets.
#ifndef CLIENT_VERSION_NUMBER
#error CLIENT_VERSION_NUMBER is not set (see Directory.Build.targets)
#endif

#define CLIENT_VERSION_QUOTE(x) L"" #x
#define CLIENT_VERSION_STRING(x) CLIENT_VERSION_QUOTE(x)
#define CLIENT_VERSION CLIENT_VERSION_STRING(CLIENT_VERSION_NUMBER)

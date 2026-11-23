// Minimal <mdmregistration.h> for MinGW-w64, which does not ship it.
//
// //base only resolves IsDeviceRegisteredWithManagement() dynamically from
// MDMRegistration.dll (base/win/win_util.cc), so only the declaration is
// needed.

#ifndef COMPAT_MDMREGISTRATION_H_
#define COMPAT_MDMREGISTRATION_H_

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

HRESULT WINAPI IsDeviceRegisteredWithManagement(BOOL* is_managed,
                                                DWORD upn_length,
                                                LPWSTR upn);

#ifdef __cplusplus
}
#endif

#endif  // COMPAT_MDMREGISTRATION_H_

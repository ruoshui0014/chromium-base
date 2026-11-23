// Minimal <atldef.h> for MinGW-w64, which does not ship ATL.
//
// //base includes <atldef.h> from base/win/atl_throw.h only to define its own
// AtlThrow hook (_ATL_CUSTOM_THROW).  Nothing else from ATL is used, so this
// header just provides the macro that header needs.

#ifndef COMPAT_ATLDEF_H_
#define COMPAT_ATLDEF_H_

#ifndef ATL_NOINLINE
#define ATL_NOINLINE __declspec(noinline)
#endif

#ifndef ATL_NO_VTABLE
#define ATL_NO_VTABLE
#endif

#endif  // COMPAT_ATLDEF_H_

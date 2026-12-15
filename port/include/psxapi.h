/*
 * psxapi.h: how the PC PsyQ replacement (psx.dll) exports its functions.
 * Overlays import them through the import library's thunks, so nothing is
 * needed on their side.
 */
#ifndef PSXAPI_H
#define PSXAPI_H

#ifdef PSX_BUILDING_DLL
#define PSXAPI __declspec(dllexport)
#else
#define PSXAPI
#endif

#endif /* PSXAPI_H */

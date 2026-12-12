// UniEngine minimal Android NDK header (ABI-compatible subset)
#pragma once
#include <stdint.h>
#include <android/asset_manager.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct AConfiguration AConfiguration;
enum { ACONFIGURATION_ORIENTATION_ANY = 0, ACONFIGURATION_ORIENTATION_PORT = 1, ACONFIGURATION_ORIENTATION_LAND = 2 };
AConfiguration* AConfiguration_new(void);
void AConfiguration_delete(AConfiguration* config);
void AConfiguration_fromAssetManager(AConfiguration* out, AAssetManager* am);
int32_t AConfiguration_getOrientation(AConfiguration* config);
int32_t AConfiguration_getDensity(AConfiguration* config);
#ifdef __cplusplus
}
#endif

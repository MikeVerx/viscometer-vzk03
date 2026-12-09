#pragma once
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include "ota_manifest.h"
#include "ota_test_vectors.h"

namespace OtaBench {
inline bool verifyTestSignature(const uint8_t* data,size_t size,const uint8_t* signature,size_t signatureSize) {
  uint8_t hash[32];
  mbedtls_pk_context key;
  mbedtls_pk_init(&key);
  const bool valid=mbedtls_sha256(data,size,hash,0)==0&&
    mbedtls_pk_parse_public_key(&key,OtaTestVectors::PUBLIC_KEY,sizeof(OtaTestVectors::PUBLIC_KEY))==0&&
    mbedtls_pk_verify(&key,MBEDTLS_MD_SHA256,hash,sizeof(hash),signature,signatureSize)==0;
  mbedtls_pk_free(&key);
  return valid;
}

inline bool testManifest(const char* manifest,const uint8_t* signature,size_t signatureSize,
                         OtaManifest::Release& release) {
  return OtaManifest::verifiedRelease(reinterpret_cast<const uint8_t*>(manifest),strlen(manifest),
                                     signature,signatureSize,OTA_HARDWARE,verifyTestSignature,release);
}

inline bool signatureSelfTest() {
  using namespace OtaTestVectors;
  OtaManifest::Release valid,unused;
  char changed[sizeof(MANIFEST)];
  memcpy(changed,MANIFEST,sizeof(changed));
  changed[5]='8';
  uint8_t bad[sizeof(SIGNATURE)];
  memcpy(bad,SIGNATURE,sizeof(bad));
  bad[sizeof(bad)-1]^=1;
  return testManifest(MANIFEST,SIGNATURE,sizeof(SIGNATURE),valid)&&
    !testManifest(changed,SIGNATURE,sizeof(SIGNATURE),unused)&&
    !testManifest(MANIFEST,bad,sizeof(bad),unused)&&
    !testManifest(FOREIGN_MANIFEST,FOREIGN_SIGNATURE,sizeof(FOREIGN_SIGNATURE),unused);
}
}

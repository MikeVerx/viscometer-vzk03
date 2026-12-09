#pragma once
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include "ota_manifest.h"
#include "ota_test_vectors.h"

namespace OtaBench {
inline bool verifySignature(const uint8_t* publicKey,size_t publicKeySize,const uint8_t* data,size_t size,
                            const uint8_t* signature,size_t signatureSize) {
  uint8_t hash[32];
  mbedtls_pk_context key;
  mbedtls_pk_init(&key);
  const bool valid=mbedtls_sha256(data,size,hash,0)==0&&
    mbedtls_pk_parse_public_key(&key,publicKey,publicKeySize)==0&&
    mbedtls_pk_can_do(&key,MBEDTLS_PK_ECDSA)&&mbedtls_pk_get_bitlen(&key)==256&&
    mbedtls_pk_verify(&key,MBEDTLS_MD_SHA256,hash,sizeof(hash),signature,signatureSize)==0;
  mbedtls_pk_free(&key);
  return valid;
}

inline bool verifyTestSignature(const uint8_t* data,size_t size,const uint8_t* signature,size_t signatureSize) {
  return verifySignature(OtaTestVectors::PUBLIC_KEY,sizeof(OtaTestVectors::PUBLIC_KEY),data,size,signature,signatureSize);
}

#if VZK_OTA_RELEASE_KEY
constexpr bool releaseKeyIsP256(){
  if(sizeof(OTA_RELEASE_PUBLIC_KEY)!=91)return false;
  // The first 27 DER bytes describe an uncompressed P-256 public point.
  for(size_t i=0;i<27;++i)
    if(OTA_RELEASE_PUBLIC_KEY[i]!=OtaTestVectors::PUBLIC_KEY[i])return false;
  return true;
}
constexpr bool releaseKeyIsNotTestKey(){
  if(sizeof(OTA_RELEASE_PUBLIC_KEY)!=sizeof(OtaTestVectors::PUBLIC_KEY))return true;
  for(size_t i=0;i<sizeof(OTA_RELEASE_PUBLIC_KEY);++i)
    if(OTA_RELEASE_PUBLIC_KEY[i]!=OtaTestVectors::PUBLIC_KEY[i])return true;
  return false;
}
static_assert(releaseKeyIsP256(),"Expected an uncompressed ECDSA P-256 SubjectPublicKeyInfo DER key");
static_assert(releaseKeyIsNotTestKey(),"The bench trust anchor cannot authorize release downloads");
#endif

inline bool verifyReleaseSignature(const uint8_t* data,size_t size,const uint8_t* signature,size_t signatureSize) {
#if VZK_OTA_RELEASE_KEY
  return verifySignature(OTA_RELEASE_PUBLIC_KEY,sizeof(OTA_RELEASE_PUBLIC_KEY),data,size,signature,signatureSize);
#else
  (void)data;(void)size;(void)signature;(void)signatureSize;
  return false;
#endif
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

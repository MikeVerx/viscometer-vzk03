#include "viscometer/ota_manifest.h"
#include "viscometer/ota_test_vectors.h"
#include <openssl/evp.h>
#include <openssl/x509.h>
#include <cassert>
#include <cstdio>
#include <vector>

static bool verify(const uint8_t* data,size_t length,const uint8_t* signature,size_t signatureSize) {
  const unsigned char* der=OtaTestVectors::PUBLIC_KEY;
  EVP_PKEY* key=d2i_PUBKEY(nullptr,&der,sizeof(OtaTestVectors::PUBLIC_KEY));
  EVP_MD_CTX* context=EVP_MD_CTX_new();
  const bool valid=key&&context&&
    EVP_DigestVerifyInit(context,nullptr,EVP_sha256(),nullptr,key)==1&&
    EVP_DigestVerify(context,signature,signatureSize,data,length)==1;
  EVP_MD_CTX_free(context);
  EVP_PKEY_free(key);
  return valid;
}

int main() {
  using namespace OtaTestVectors;
  constexpr char target[]="vzk03-esp32-tmc2209-4m";
  auto check=[&](const char* data,const uint8_t* signature,size_t signatureSize,OtaManifest::Release& release){
    return OtaManifest::verifiedRelease(reinterpret_cast<const uint8_t*>(data),strlen(data),
                                        signature,signatureSize,target,verify,release);
  };
  OtaManifest::Release valid,unused;
  assert(check(MANIFEST,SIGNATURE,sizeof(SIGNATURE),valid));
  assert(!strcmp(valid.version,"3.3.99")&&valid.bytes==65536);
  const char* hex=strchr(strchr(MANIFEST,'\n')+1,'\n')+1;
  assert(OtaManifest::digestMatchesHex(valid,hex,64));
  assert(!OtaManifest::digestMatchesHex(valid,hex,63));
  char differentDigest[64];
  memcpy(differentDigest,hex,sizeof(differentDigest));
  differentDigest[0]=differentDigest[0]=='0'?'1':'0';
  assert(!OtaManifest::digestMatchesHex(valid,differentDigest,sizeof(differentDigest)));
  char altered[sizeof(MANIFEST)];
  memcpy(altered,MANIFEST,sizeof(altered));
  altered[5]='8';
  assert(!check(altered,SIGNATURE,sizeof(SIGNATURE),unused));
  uint8_t bad[sizeof(SIGNATURE)];
  memcpy(bad,SIGNATURE,sizeof(bad));
  bad[sizeof(bad)-1]^=1;
  assert(!check(MANIFEST,bad,sizeof(bad),unused));
  assert(verify(reinterpret_cast<const uint8_t*>(FOREIGN_MANIFEST),strlen(FOREIGN_MANIFEST),
                FOREIGN_SIGNATURE,sizeof(FOREIGN_SIGNATURE)));
  assert(!check(FOREIGN_MANIFEST,FOREIGN_SIGNATURE,sizeof(FOREIGN_SIGNATURE),unused));

  std::vector<uint8_t> image(valid.bytes,'A');
  uint8_t digest[EVP_MAX_MD_SIZE];
  unsigned int digestSize=0;
  assert(EVP_Digest(image.data(),image.size(),digest,&digestSize,EVP_sha256(),nullptr)==1&&digestSize==32);
  assert(OtaManifest::imageMatches(valid,image.size(),digest));
  assert(!OtaManifest::imageMatches(valid,image.size()-1,digest));
  image[0]='B';
  assert(EVP_Digest(image.data(),image.size(),digest,&digestSize,EVP_sha256(),nullptr)==1&&digestSize==32);
  assert(!OtaManifest::imageMatches(valid,image.size(),digest));
  std::puts("OTA BENCH: valid fixture accepted; altered manifest, bad signature, wrong variant and altered image rejected");
}

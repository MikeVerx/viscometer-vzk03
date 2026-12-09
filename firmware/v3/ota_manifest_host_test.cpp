#include "viscometer/ota_manifest.h"

#include <cassert>
#include <fstream>
#include <iterator>
#include <openssl/evp.h>
#include <openssl/x509.h>
#include <vector>

using Bytes = std::vector<uint8_t>;
Bytes publicKey;

Bytes read(const char* path) {
  std::ifstream file(path, std::ios::binary);
  assert(file);
  return {std::istreambuf_iterator<char>(file), {}};
}

bool verify(const uint8_t* data, size_t size, const uint8_t* signature, size_t signatureSize) {
  const unsigned char* der = publicKey.data();
  EVP_PKEY* key = d2i_PUBKEY(nullptr, &der, publicKey.size());
  EVP_MD_CTX* ctx = EVP_MD_CTX_new();
  const bool valid = key && ctx &&
    EVP_DigestVerifyInit(ctx, nullptr, EVP_sha256(), nullptr, key) == 1 &&
    EVP_DigestVerify(ctx, signature, signatureSize, data, size) == 1;
  EVP_MD_CTX_free(ctx);
  EVP_PKEY_free(key);
  return valid;
}

int main(int argc, const char* argv[]) {
  assert(argc == 5);
  publicKey = read(argv[1]);
  auto manifest = read(argv[2]);
  auto signature = read(argv[3]);
  auto image = read(argv[4]);
  const char hardware[] = "vzk03-esp32-tmc2209-4m";
  OtaManifest::Release release;
  const auto check = [&](const char* target) {
    return OtaManifest::verifiedRelease(manifest.data(), manifest.size(), signature.data(),
                                       signature.size(), target, verify, release);
  };
  assert(check(hardware));
  assert(!check("other-esp32"));
  uint8_t hash[32];
  unsigned size = 0;
  assert(EVP_Digest(image.data(), image.size(), hash, &size, EVP_sha256(), nullptr) == 1);
  assert(size == sizeof(hash) && OtaManifest::imageMatches(release, image.size(), hash));
  assert(!OtaManifest::imageMatches(release, image.size() - 1, hash));
  hash[0] ^= 1;
  assert(!OtaManifest::imageMatches(release, image.size(), hash));
  signature.back() ^= 1;
  assert(!check(hardware));
  signature.back() ^= 1;
  manifest[0] = '4';
  assert(!check(hardware));
}

#include <windows.h>
#include <bcrypt.h>
#include <fcntl.h>
#include <io.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace {
constexpr size_t kKey = 32;
constexpr size_t kNonce = 12;
constexpr size_t kTag = 16;
constexpr char kAad[] = "focus-knowledge-v1";

bool Transform(bool encrypt, bool mature, const std::vector<uint8_t>& input,
               std::vector<uint8_t>* output) {
  if (input.size() < kKey + (encrypt ? 0 : kNonce + kTag) ||
      input.size() > 3 * 1024 * 1024) return false;
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  BCRYPT_KEY_HANDLE key = nullptr;
  bool success = false;
  do {
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) break;
    constexpr wchar_t mode[] = BCRYPT_CHAIN_MODE_GCM;
    if (BCryptSetProperty(algorithm, BCRYPT_CHAINING_MODE,
                          reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(mode)),
                          sizeof(mode), 0) < 0) break;
    std::array<uint8_t, kKey> material{};
    std::memcpy(material.data(), input.data(), kKey);
    const auto generated = BCryptGenerateSymmetricKey(algorithm, &key, nullptr, 0,
                                                       material.data(), material.size(), 0);
    SecureZeroMemory(material.data(), material.size());
    if (generated < 0) break;
    std::array<uint8_t, kNonce> nonce{};
    std::array<uint8_t, kTag> tag{};
    if (encrypt) {
      if (BCryptGenRandom(nullptr, nonce.data(), nonce.size(),
                          BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) break;
    } else {
      std::memcpy(nonce.data(), input.data() + kKey, kNonce);
      std::memcpy(tag.data(), input.data() + input.size() - kTag, kTag);
    }
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
    BCRYPT_INIT_AUTH_MODE_INFO(auth);
    auth.pbNonce = nonce.data();
    auth.cbNonce = nonce.size();
    auth.pbTag = tag.data();
    auth.cbTag = tag.size();
    const char* aad = mature ? "focus-mature-v1" : kAad;
    auth.pbAuthData = reinterpret_cast<PUCHAR>(const_cast<char*>(aad));
    auth.cbAuthData = static_cast<ULONG>(std::strlen(aad));
    const size_t offset = kKey + (encrypt ? 0 : kNonce);
    const size_t bytes = input.size() - offset - (encrypt ? 0 : kTag);
    std::vector<uint8_t> result(bytes);
    ULONG written = 0;
    auto* source = const_cast<PUCHAR>(input.data() + offset);
    const auto status = encrypt ?
        BCryptEncrypt(key, source, static_cast<ULONG>(bytes), &auth,
                      nullptr, 0, result.data(), result.size(), &written, 0) :
        BCryptDecrypt(key, source, static_cast<ULONG>(bytes), &auth,
                      nullptr, 0, result.data(), result.size(), &written, 0);
    if (status < 0 || written != bytes) break;
    if (encrypt) {
      output->assign(nonce.begin(), nonce.end());
      output->insert(output->end(), result.begin(), result.end());
      output->insert(output->end(), tag.begin(), tag.end());
    } else {
      *output = std::move(result);
    }
    success = true;
  } while (false);
  if (key) BCryptDestroyKey(key);
  if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
  return success;
}
}  // namespace

int main(int argc, char** argv) {
  if ((argc != 2 && argc != 3) || (argc == 3 && std::strcmp(argv[2], "--mature") != 0) || (std::strcmp(argv[1], "encrypt") != 0 &&
                    std::strcmp(argv[1], "decrypt") != 0)) return 2;
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
  const std::vector<uint8_t> input(std::istreambuf_iterator<char>{std::cin}, {});
  std::vector<uint8_t> output;
  if (!Transform(std::strcmp(argv[1], "encrypt") == 0, argc == 3, input, &output)) return 1;
  if (std::fwrite(output.data(), 1, output.size(), stdout) != output.size()) return 1;
  return 0;
}

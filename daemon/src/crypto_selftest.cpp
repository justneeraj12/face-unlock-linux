#include "template_crypto.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

int main() {
  try {
    if (!face_unlock::crypto_init()) {
      std::cerr << "crypto_status: init_failed\n";
      return 1;
    }

    std::cout << "crypto_status: initialized\n";

    const std::string plaintext_string =
      "face-unlock-template-placeholder-v1";

    const std::vector<unsigned char> plaintext(
      plaintext_string.begin(),
      plaintext_string.end()
    );

    const std::vector<unsigned char> key =
      face_unlock::generate_random_key();

    const face_unlock::EncryptedBlob encrypted =
      face_unlock::encrypt_template_bytes(plaintext, key);

    std::cout << "encrypt_status: ok\n";
    std::cout << "encrypted_size: " << encrypted.bytes.size() << "\n";

    const fs::path test_path =
      fs::temp_directory_path() /
      ("face-unlock-template-selftest-" + std::to_string(getpid()) + ".enc");

    std::string error;

    if (!face_unlock::write_file_0600(test_path.string(), encrypted.bytes, error)) {
      std::cerr << "write_status: failed\n";
      std::cerr << "write_error: " << error << "\n";
      return 1;
    }

    struct stat written_metadata {};
    if (::stat(test_path.c_str(), &written_metadata) < 0 ||
        (written_metadata.st_mode & 0777) != 0600) {
      std::cerr << "write_mode_status: failed\n";
      fs::remove(test_path);
      return 1;
    }

    std::cout << "write_status: ok\n";
    std::cout << "write_mode_status: ok\n";
    std::cout << "test_path: " << test_path.string() << "\n";

    std::vector<unsigned char> loaded;

    if (!face_unlock::read_file_bytes(test_path.string(), loaded, error)) {
      std::cerr << "read_status: failed\n";
      std::cerr << "read_error: " << error << "\n";
      fs::remove(test_path);
      return 1;
    }

    std::cout << "read_status: ok\n";
    std::cout << "loaded_size: " << loaded.size() << "\n";

    face_unlock::EncryptedBlob loaded_blob;
    loaded_blob.bytes = loaded;

    const std::vector<unsigned char> decrypted =
      face_unlock::decrypt_template_bytes(loaded_blob, key);

    if (decrypted != plaintext) {
      std::cerr << "decrypt_status: mismatch\n";
      fs::remove(test_path);
      return 1;
    }

    std::cout << "decrypt_status: ok\n";
    const auto fresh = face_unlock::encrypt_template_bytes(plaintext, key);
    if (fresh.bytes == encrypted.bytes) throw std::runtime_error("fresh encryption reused its nonce");
    bool wrong_key_rejected = false;
    try { (void)face_unlock::decrypt_template_bytes(encrypted, face_unlock::generate_random_key()); }
    catch (const std::exception&) { wrong_key_rejected = true; }
    if (!wrong_key_rejected) throw std::runtime_error("wrong key was accepted");
    auto modified = encrypted;
    modified.bytes.back() ^= 1;
    bool changed_payload_rejected = false;
    try { (void)face_unlock::decrypt_template_bytes(modified, key); }
    catch (const std::exception&) { changed_payload_rejected = true; }
    if (!changed_payload_rejected) throw std::runtime_error("changed ciphertext was accepted");
    std::cout << "authenticated_encryption_contract_status: ok\n";

    const std::vector<unsigned char> replacement = {1, 2, 3, 4};
    if (!face_unlock::write_file_0600(
          test_path.string(),
          replacement,
          error
        ) ||
        !face_unlock::read_file_bytes(
          test_path.string(),
          loaded,
          error
        ) ||
        loaded != replacement) {
      std::cerr << "atomic_replace_status: failed\n";
      fs::remove(test_path);
      return 1;
    }
    std::cout << "atomic_replace_status: ok\n";

    const fs::path link_path = test_path.string() + ".link";
    fs::create_symlink(test_path, link_path);
    if (face_unlock::read_file_bytes(link_path.string(), loaded, error) ||
        face_unlock::write_file_0600(
          link_path.string(),
          replacement,
          error
        )) {
      std::cerr << "symlink_rejection_status: failed\n";
      fs::remove(link_path);
      fs::remove(test_path);
      return 1;
    }
    std::cout << "symlink_rejection_status: ok\n";
    const fs::path fifo_path = test_path.string() + ".fifo";
    if (::mkfifo(fifo_path.c_str(), 0600) != 0) throw std::runtime_error("test FIFO creation failed");
    const bool fifo_read = face_unlock::read_file_bytes(fifo_path.string(), loaded, error, true);
    fs::remove(fifo_path);
    if (fifo_read) throw std::runtime_error("non-regular key source was accepted");

    const fs::path oversized_path = test_path.string() + ".oversized";
    const std::vector<unsigned char> oversized(1024 * 1024 + 1, 0);
    if (face_unlock::write_file_0600(
          oversized_path.string(),
          oversized,
          error
        ) ||
        fs::exists(oversized_path)) {
      std::cerr << "size_limit_status: failed\n";
      fs::remove(oversized_path);
      fs::remove(link_path);
      fs::remove(test_path);
      return 1;
    }
    std::cout << "size_limit_status: ok\n";

    fs::remove(link_path);
    fs::remove(test_path);

    std::cout << "cleanup_status: ok\n";
    std::cout << "status: ok\n";

    return 0;
  } catch (const std::exception& e) {
    std::cerr << "status: error\n";
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}

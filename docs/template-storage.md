# Template Storage

This document describes encrypted template storage.

## Current status

The project uses a libsodium-based encrypted, versioned face-profile format.

Current implementation:

- initializes libsodium
- generates a random symmetric key for self-test
- encrypts native face-profile bytes with crypto_secretbox
- atomically writes and replaces encrypted blobs with mode 0600
- fsyncs the file and parent directory before reporting success
- reads encrypted blobs without following symlinks
- rejects non-regular files and files larger than 1 MiB
- decrypts and verifies the plaintext
- removes the temporary self-test file

The placeholder CLI remains for crypto/status regression tests; native
enrollment commits real embedding centroids through the same hardened storage
primitives.

## Self-test

Build:

    ./scripts/build.sh

Run:

    ./build/daemon/face-unlock-crypto-selftest

Expected important output:

    crypto_status: initialized
    encrypt_status: ok
    write_status: ok
    write_mode_status: ok
    read_status: ok
    decrypt_status: ok
    atomic_replace_status: ok
    symlink_rejection_status: ok
    size_limit_status: ok
    cleanup_status: ok
    status: ok

## Template path

Default template path:

    ~/.local/share/face-unlock/template.enc

## Encryption design

Profile storage uses:

    libsodium crypto_secretbox

The encrypted blob currently contains:

- format magic
- random nonce
- ciphertext with authentication tag

## Key management

The crypto self-test uses an in-memory random key. Native enrollment currently
uses the mode-0600 local development key documented below; production key
storage remains an open release gate.

Self-test key behavior:

- random key generated in memory
- key is not saved
- key is discarded when process exits

Future key management options:

- kernel keyring
- GNOME Keyring
- user-provided passphrase wrapping
- hardware-backed secret storage when available

## Security requirements

Template files must:

- be encrypted at rest
- be readable only by the owning user
- avoid storing raw face images
- avoid logging embeddings or template contents
- be removable by the user
- be committed atomically so interruption cannot expose a partial replacement
- reject symlinks and unbounded input

## Privacy

Native profiles contain normalized embedding centroids and sample counts. They
do not contain raw images or face crops. The encrypted payload is authenticated
and bounded to 1 MiB; plaintext and key temporaries are explicitly wiped after
use.

## Template CLI scaffold

The encrypted placeholder template CLI is documented in:

    docs/template-cli.md

Tool:

    ./build/daemon/face-unlock-template-tool

This tool creates encrypted placeholder data only. Real profiles are created by
the daemon-owned enrollment controller and GUI.

## Key management

Key management is documented in:

    docs/key-management.md

Production key management is not implemented yet.

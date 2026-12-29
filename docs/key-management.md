# Key Management

This document describes key management plans and current development scaffolding.

## Current status

Production key management is not implemented yet.

The project includes a development key tool:

    ./build/daemon/face-unlock-key-tool

This tool can create a raw local development key file:

    ~/.local/share/face-unlock/template.key

Native enrollment currently creates or reuses this key when committing an
encrypted profile. It remains development-grade storage.

## Development key warning

A raw symmetric key stored in the user's home directory is not final production key management.

The development key tool requires:

    --i-understand-dev-key-risk

before creating a key.

The tool never prints key contents.

## Commands

Check status:

    ./build/daemon/face-unlock-key-tool status

Create development key:

    ./build/daemon/face-unlock-key-tool create-dev-key --i-understand-dev-key-risk

Overwrite development key:

    ./build/daemon/face-unlock-key-tool create-dev-key --i-understand-dev-key-risk --overwrite

Delete development key:

    ./build/daemon/face-unlock-key-tool delete --yes

## File permissions

The development key file is written with mode:

    0600

The parent directory is restricted to the owner. Key writes use a mode-0600
temporary file, fsync, atomic rename, and parent-directory fsync.

Native profile loads require both key and encrypted template to be regular files
owned by the daemon user with no group/other permissions. The reader rejects
symlinks and nonregular files without waiting on FIFOs. Profile writes reject a
symlink or foreign-owned immediate parent directory and restrict it to 0700.

Encryption uses libsodium's authenticated `crypto_secretbox` construction with
a fresh random nonce. Tests verify round trips, nonce variation, wrong-key
rejection and modified-ciphertext rejection. Temporary serialized plaintext and
key buffers are wiped on normal and exceptional storage exits. The daemon and
GUI set and verify `PR_SET_DUMPABLE=0` before application startup and also set a
zero core-size limit; the user unit sets `LimitCORE=0`. The process-level flag
matters because piped crash collectors can ignore `RLIMIT_CORE`. It also restricts
unprivileged debugger attachment. See the Linux [core dump rules](https://man7.org/linux/man-pages/man5/core.5.html)
and [dumpable flag](https://man7.org/linux/man-pages/man2/PR_SET_DUMPABLE.2const.html).

These are storage safeguards, not hardware-backed key protection. Anyone able
to read both the key and ciphertext can decrypt the profile. Same-user process
compromise, root access, swap, backups, and whole-disk access require separate
protections. Memory locking and guaranteed removal of all runtime copies are not
implemented. See [libsodium secretbox](https://doc.libsodium.org/secret-key_cryptography/secretbox)
and [memory management](https://doc.libsodium.org/memory_management).

## Git policy

Key files must not be committed.

The repository ignores:

    *.key
    *.keyring

## Future production key options

Future production key management should evaluate:

- GNOME Keyring
- Secret Service API
- kernel keyring
- passphrase-wrapped local key
- TPM or hardware-backed storage where available

## Requirements for production

Production key management must:

- avoid logging keys
- avoid printing keys
- support deletion
- integrate with Forget Me
- document recovery behavior
- fail closed if key is unavailable
- avoid requiring root privileges

## Relationship to templates

Native biometric profiles are encrypted with the user's local development key.
Legacy placeholder templates may still use random/discarded keys or the same
development-key scaffold depending on the test path.

## Template tool integration

The placeholder template tool can use the development key with:

    ./build/daemon/face-unlock-template-tool create-placeholder --i-understand-placeholder --use-dev-key

This requires a development key to exist:

    ./build/daemon/face-unlock-key-tool create-dev-key --i-understand-dev-key-risk

Verify decryptability without printing plaintext:

    ./build/daemon/face-unlock-template-tool verify-decrypt --use-dev-key

This is still not production key management.

## Key/template integration self-test

The project includes an integration self-test:

    ./scripts/test-key-template-flow.sh

CTest also runs this test.

The test uses a temporary HOME directory and verifies:

- development key creation
- key file mode 0600
- placeholder template creation with --use-dev-key
- template file mode 0600
- enrollment manifest mode 0600
- decrypt verification without printing plaintext
- manifest JSON parsing
- template/manifest deletion
- key deletion

It does not touch the user's real template or key files.

## Decryptability status

The template tool status command reports whether decrypting may be possible with the development key.

It does not decrypt by default and never prints plaintext.

Explicit decrypt verification requires:

    ./build/daemon/face-unlock-template-tool verify-decrypt --use-dev-key

## Daemon key metadata

Daemon socket responses include key and decryptability metadata.

Example fields:

    "key":"present"
    "decryptability":"possible_with_dev_key"
    "key_storage":"local_development_key_file"

The daemon decrypts native profiles for matching, but never returns the profile
or key through status operations.

## Daemon metadata test

The daemon metadata integration test verifies that key/decryptability metadata appears in socket responses.

Run:

    ./scripts/test-daemon-metadata.sh

CTest also runs this test as:

    daemon_metadata

## Daemon template_status decrypt verification

The daemon supports:

    template_status

This operation can verify whether the placeholder template decrypts with the development key.

It returns:

    "template_decrypt":"ok"

when decrypt verification succeeds.

It never returns plaintext and never prints key material.

## Key-aware auth behavior

The daemon auth operation now considers template decryptability.

Possible fail-closed reasons include:

- authentication_disabled
- template_missing
- template_not_decryptable
- key_missing
- template_decrypt_failed
- profile_load_failed

Even when a legacy placeholder decrypts successfully, it is not a valid face
profile and cannot authenticate.

## Auth reason integration test

The auth reason integration test verifies key-aware auth failures.

Run:

    ./scripts/test-auth-reasons.sh

CTest also runs it as:

    auth_reasons

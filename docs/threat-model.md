# Threat Model

This document describes expected threats and design responses.

## Assets

The project protects:

- local user account access
- encrypted face templates
- authentication decisions
- camera privacy
- PAM configuration integrity

## Sensitive data

Sensitive data includes:

- raw face images
- face crops
- face embeddings
- template encryption keys
- encrypted templates
- authentication logs if too detailed

## Assumptions

Initial assumptions:

- attacker may have local unprivileged access
- attacker may try to spoof the daemon socket
- attacker may try to replay IPC messages
- attacker may try to use printed/displayed face images
- attacker may inspect files in user home if permissions allow
- root compromise is out of scope for local protection

## Threats and mitigations

## Socket spoofing

Threat:

An attacker creates a fake socket and tricks PAM into accepting authentication.

Mitigations:

- socket path under `/run/user/$UID`
- strict socket permissions
- daemon verifies peer credentials
- PAM verifies expected path and the connected peer UID
- PAM resolves the intended account without environment overrides

This is still a per-user daemon. Another process already running as that same
user can replace its files or socket. UID checks do not establish executable
identity. This beta therefore does not claim to protect against same-account
code execution or provide a reviewed privilege-elevation factor.

## Unauthorized peer

Threat:

Another user connects to the daemon and asks for authentication.

Mitigations:

- socket mode `0600`
- `SO_PEERCRED` checks
- reject unexpected UID/GID

## Template theft

Threat:

An attacker copies face templates from disk.

Mitigations:

- encrypt templates at rest
- per-user keys
- restrictive permissions
- no raw image storage by default

## Replay attacks

Threat:

An attacker replays a previous successful daemon response.

Mitigations:

- request/response over connected local socket
- no reusable token in starter design
- future: nonce in request and response

## Camera spoofing

Threat:

An attacker presents a photo or video to the camera.

Beta.2 accepted a photograph in local testing on 2026-12-28. Local face
authentication was disabled; password authentication remains available.
Development code requires an experimental CPU presentation classifier, but its
spoof resistance has not been evaluated. Multi-frame identity agreement,
landmarks, inferred depth, and blinking are not proof of a live person.
See the [incident and evaluation protocol](presentation-attack-defense.md).

The three-scan policy is reserved per socket-caller process lifetime, including
repeated PAM transactions and daemon restarts. A new process gets a new budget.
This does not protect against same-UID code deleting the reservation or replacing
the daemon; it must not be described as a machine-wide biometric lockout.

## Denial of service

Threat:

An attacker floods the daemon socket.

Mitigations:

- small request size
- connection limit
- rate limiting
- timeout
- reject unauthorized peers

## PAM misconfiguration

Threat:

Incorrect PAM config locks user out or bypasses password authentication.

Mitigations:

- never modify PAM without consent
- timestamped backups
- rollback script
- fake PAM test service first
- always recommend keeping root shell open

## Privacy leaks

Threat:

Logs or crash dumps expose images/templates.

Mitigations:

- no image logging
- no embedding logging
- no telemetry by default
- opt-in debug capture only

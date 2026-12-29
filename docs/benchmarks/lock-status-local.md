# Plain lock-status helper

Measured locally on 2026-12-28, Ubuntu 26.04.1, Intel i5-12500H,
RelWithDebInfo build. These measurements concern the text helper, not face
recognition or end-to-end unlocking.

100 process launches, missing status file (safe password fallback):

| Measurement | Result |
|---|---:|
| Wall time p50 | 1.312 ms |
| Wall time p95 | 1.832 ms |
| Mean child-process CPU time | 1.191 ms/launch |

The optional Hyprlock snippet polls once per second. The helper has no OpenCV,
Qt, Python, model, or camera dependency. Hyprlock text rendering and shell-launch
overhead are not included. The normal enrollment UI has no animation timer;
its 300 ms capture timer runs only during enrollment and stops on terminal states.

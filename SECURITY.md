# Security Policy

FlipX opens PDF files from anywhere, so it treats every document as untrusted input. The
hardening in place is described in the [README](README.md#features) (no PDF JavaScript, no
XFA, no form-fill environment, ignored launch actions, capped render sizes, confirmed external
links).

## Supported versions

| Version | Supported |
|---|---|
| 1.0.x | Yes |
| < 1.0 | No |

## Reporting a vulnerability

**Please do not open a public issue for security problems.**

Report privately through GitHub:
[Security → Report a vulnerability](https://github.com/twishamp2024/FlipX/security/advisories/new).

Helpful details:

- FlipX version, OS and graphics backend (printed at the top of `flipx.log`).
- What happens: crash, hang, memory corruption, a link or action that runs without
  confirmation, and so on.
- A minimal PDF that reproduces it, attached to the private report. If the file contains
  personal data, describe how to build an equivalent one instead.

You can expect an acknowledgement within a week. Once a fix is ready, it is released and the
advisory is published, crediting you unless you prefer otherwise.

Issues that are purely in PDFium are also worth reporting upstream to the
[PDFium project](https://pdfium.googlesource.com/pdfium/); FlipX then updates its pinned
build.

# Security policy

## Reporting

Please report suspected security issues privately to the Quirewise maintainers
rather than opening a public issue before a fix is available. Include the
input file (or a minimal reproducer), the version/commit, platform and build
options, and the observed behaviour.

## Scope and hardening

`quirewise-webp` parses untrusted WebP/VP8/VP8L/ALPH data. Its design
assumptions:

* **No external dependencies.** The library links only the C standard library;
  there is no third-party parser, codec or data-table dependency to audit.
* **Memory safety.** Parsers use checked size arithmetic, bounded allocations
  and length-checked reads. All returned buffers are `malloc`-owned and
  released with `qwwebp_free()`.
* **Resource limits.** Decode is bounded by maximum dimension (32768), decoded
  pixels (20,000,000), animation frames (4096) and cumulative frame pixels
  (1,000,000,000). Encode is bounded by dimension (16383) and output size
  (128 MiB). Violations fail with `QW_WEBP_ERR_RESOURCE_LIMIT`.
* **Strict container validation.** RIFF sizes, chunk boundaries, padding,
  feature flags, chunk order and frame rectangles are validated before decode.
  Malformed or truncated input fails with `QW_WEBP_ERR_FORMAT`.
* **No dynamic code, no I/O in the library.** All public entry points operate
  on caller-supplied memory; the library performs no file, network or
  environment access and spawns no threads.
* **Determinism.** Encoding is deterministic for identical pixels and options.

Known limitations relevant to untrusted input:

* The library is not a sandbox: a caller that decodes a valid image must be
  prepared for up to the configured pixel/output limits.
* No sanitizer/Valgrind claim is made for every platform; run the test suite
  under your platform's sanitizers when integrating.
* The animation object is stateful and not thread-safe; callers must not share
  one object across threads without external synchronization.
* The lossless encoder is not size-optimised and can produce output near four
  bytes per pixel plus framing; size limits are enforced before allocation.

## Supported versions

Security fixes are applied to the current 1.x line. Version 1.0.0 is the
initial standalone release.

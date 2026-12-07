# Screen C and C++ development standards

Apply these conventions to new firmware, simulator and host test code. Match the surrounding code when editing an existing file. Use the original formatting and generators for vendored and generated code.

| Item | Convention | Examples |
| --- | --- | --- |
| Source files | Lowercase `snake_case`, with `.c` for C and `.cc` for new C++ | `sv_settings.h`, `sv_usb_hdlc.cc` |
| C public functions and variables | Module prefix and `snake_case` | `sv_settings_read_view`, `bsp_usb_device_start` |
| C types and fields | Module prefix and `_t` for public types, `snake_case` for fields and locals | `sv_settings_view_t`, `expected_revision` |
| Public macros and enum values | Module prefix and uppercase `SNAKE_CASE` | `SV_SETTINGS_STORAGE_PENDING` |
| File-private code | `static` in C and an anonymous namespace in C++. Prefix new mutable C file state with `s_` | `s_layout_sent`, `valid_address` |
| C++ types and methods | `PascalCase` types and `snake_case` functions, methods, variables and namespaces | `FrameReader`, `read_frame` |

Include units in ambiguous names such as `timeout_ms`, `sample_rate_hz`, and `image_size_bytes`. Keep SDK names and wire fields as defined.

- Use UTF-8, LF line endings, four-space indentation, and a final newline. Aim for at most 100 columns and wrap complex conditions and initializers.
- Start new C function bodies on the following line. Put C++ function braces and control-block braces on the declaration line. Place `else` after the preceding closing brace. Use braces for each new control block.
- Include the implementation's own header first, then project, SDK or vendor, and standard headers. Make public headers self-contained. Use `extern "C"` guards for declarations called from C++.
- Document the calling task, blocking and failure behavior, and ownership and lifetime of buffers. Release C++ resources at scope exit. Handle C++ exceptions before entering C and use C-representable types at the ABI.
- Use `size_t` for lengths and capacities, fixed-width types for wire values, and existing codec helpers. Check lengths before consuming variable-size data. Use the target's existing language standard, including C11 for simulator code and C++20 for HDLC.
- Keep normal application and component boundaries. `main/` wires boot and services. `apps/` contains application policy, pages and app-only resources. Components publish APIs in `include/` and declare public dependencies with `REQUIRES` and implementation dependencies with `PRIV_REQUIRES`. The simulator reuses the renderer and core with host bindings. [Architecture](../DESIGN.md)
- Perform LVGL writes on its single UI task. Use bounded queues, task notifications and snapshots to publish worker updates. CDC has one reader and one serialized writer. Define buffer lifetimes, watchdogs and deadlines, and report errors or busy states explicitly.
- Update the cross-device protocol and its byte examples or tests in the same change as the protocol implementation. Record the affected peers, capabilities, failure semantics and compatibility. [Cross-device protocol](cross_device_protocol.md)

Run the affected host checks and use the simulator for UI flows. Use ESP-IDF `v5.5.4` and the V6 profile for firmware evidence. Record the repository, commit, source state, test environment and expected observable results. Hardware behavior requires V6 evidence. Record unavailable checks as `BLOCKED_V6`. Before proposing a change, review the full diff and run `git diff --check`. [Verification](../../tests/README.md) · [Git workflow](git_workflow.md) · [Pull request template](../../.github/pull_request_template.md)

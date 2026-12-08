## Core principles

Do not modify this section without explicit approval.

### Documentation

- [`docs/dev/`](docs/dev/) and this file are for developers and agents.
- [`docs/user/`](docs/user/) and [`README.md`](README.md) are for users.
- [`docs/archive/`](docs/archive/) is legacy. The code is authoritative.
- Keep documentation short. When the project changes, update it: a new
  reader should recover the decisions and the scars from these files, the
  comments, and the Git history.
- Write down non-trivial findings, especially from online/offline search.
- Unicode is encouraged to enrich user documents.
- Prefer mermaid over ASCII diagrams.

### Development

- Git history follows [upstream Linux kernel conventions](https://www.kernel.org/doc/html/latest/process/submitting-patches.html):
  focused, bisectable commits and a topic branch per independent change.
  Subject line names the change; the body says why. That includes merge
  commits: `--no-ff` only when the branch carries a series worth summarising
  or when it genuinely diverged, and then the merge body *is* that summary.
  A topic branch holding one commit off the current tip fast-forwards — an
  empty `Merge branch 'x'` carries no information and should not exist.
- Commit as you go: each step on the topic branch once it builds and its tests
  pass, not one finished diff split afterwards (its intermediate states must be
  rebuilt by hand and were never tested). A fix to an unmerged commit is a
  `git commit --fixup=<sha>`, folded by `git rebase --autosquash` before the merge.
- Follow Linus Torvalds' code taste.
- Prefer self-explanatory code over verbose comments. Comments should be non-obvious.
- Avoid trivial, meaningless test.
- Helper scripts and tools that paid for themselves stay in the tree so
  the next task can reuse them.
- Prevent duplication: Always search the codebase (e.g., existing utils/helpers) for reusable symbols before implementing new ones.
- Major refactoring and complete overhaul are always allowed.

### Tooling

- Prefer lsp over grep when feasible.
- Don't spawn a subagent when you already have all the context to finish the task.
- Reuse subagents when appropriate rather than spawn new ones.
- Harness feedback: at the end of a task, briefly report any concrete friction you hit in this repo's workflow, tooling, or docs . Only report issues actually encountered; omit silently if none.

## Modern C

### Toolchain and compatibility

- Target current GCC/Clang with `-std=gnu2y -fms-extensions -Wno-microsoft-anon-tag` by default.
- Prefer standard C23/C2y facilities when they are good enough, and use GCC/Clang shared extensions freely when they give better contracts, diagnostics, code generation, or low-level control.
- Do not preserve C11/C17 compatibility or add fallback probes (`__STDC_VERSION__`, `__has_include`, `__has_c_attribute`) unless compatibility is explicitly required.
- Treat POSIX and glibc APIs as normal tools, not portability failures by default.
- Avoid GCC-only or Clang-only solutions unless single-compiler code is explicitly allowed.

### Design and style

- Do not force permanent safety overhead into hot paths when a fast primitive plus a safer wrapper gives a better design.
- Do not import C++ assumptions into C. For example, file-scope `constexpr` already implies `static` in C23.
- Prefer `[[gnu::cleanup]]` to handle resources; `goto` is allowed when it makes control flow cleaner.
- Prefer standard `[[...]]` syntax (`[[nodiscard]]`, `[[maybe_unused]]`, `[[deprecated("reason")]]`, `[[fallthrough]]`, `[[noreturn]]` over `_Noreturn`) and `[[gnu::...]]` / `[[clang::...]]` over legacy `__attribute__((...))` or `__declspec(...)`.
- Reserve `[[unsequenced]]` (effectless, idempotent, stateless, independent) and `[[reproducible]]` (effectless, idempotent) for strictly proven optimization contracts—never use them as decorative documentation.
- Use `_Atomic(T)` as the primary declaration form for atomic objects.
- Use array syntax when a pointer parameter semantically designates an array, putting length parameters before dependent array parameters (`static` means nonnull with at least the stated element count):

  ```c
  int f(int p[static 1]);                  // nonnull pointer
  void f(size_t len, int ptr[static len]); // nonnull, >= len elements
  void f(size_t len, int ptr[len]);        // nullable, or >= len elements
  int f(int *p);                           // nullable pointer to single object or unspecified extent
  ```

### C23 facilities

- `constexpr` when an object must be a true constant expression (`const` only means read-only).
- `{}` as the default initializer spelling.
- `nullptr` (`nullptr_t`) as the preferred null-pointer spelling.
- Built-in keywords (`bool`, `true`, `false`, `alignas`, `alignof`, `thread_local`, `static_assert`) and single-argument `static_assert(expr)` without `<stdbool.h>` or `<stdalign.h>`.
- `0b...` binary literals and `'` digit separators.
- Unnamed parameters in function definitions instead of `(void)unused;` or `[[maybe_unused]]` clutter.
- Single-argument `va_start(ap)`.
- `unreachable()` (`<stddef.h>`) instead of `__builtin_unreachable()` when unreachability is proven.
- Storage-class compound literals when lifetime control matters.
- Fixed-underlying-type enums when range or ABI matters.
- `auto` for local temporaries and macro internals when it improves type consistency; reserve `typeof` and `typeof_unqual` for generic code.
- `__VA_OPT__` for variadic macros; `#elifdef`, `#elifndef`, and `#warning` for preprocessing.
- `_BitInt(N)` for exact-width numeric bit-fields.
- `#embed` for small immutable build-time assets.
- `<stdckdint.h>` checked arithmetic when overflow must be detected.
- `<stdbit.h>` bit utilities instead of handwritten bit hacks or vendor intrinsics.
- Qualifier-preserving search interfaces (`strchr`, `strstr`, `memchr`, `bsearch`), `strdup`/`strndup`, `memccpy`, and `memset_explicit` for scrubbing secrets.

### C2y facilities

- `_Countof` / `countof` (`<stdcountof.h>`) for actual arrays, never pointers.
- `_Generic` with a type operand (preserving top-level qualifiers) and `void` branch expressions.
- `case low ... high:` range labels.
- `0o...` literals and `\o{...}` / `\x{...}` / `\u{...}` escapes instead of legacy octal spellings.
- Labeled `break` and `continue` when they make nested control flow clearer.

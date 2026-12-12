# FiveEngine development

- Work only in this repository. Do not modify sibling projects.
- Public runtime: include/, src/. Procedural sample: examples/.
- .migration/ is private migration material, excluded from builds and Git.
  Do not publish it or make the runtime depend on it.
- Build with python -B tools/build.py and test with python -B tools/check.py.
- Builds write only build/ and dist/ inside this repository.
- Sample VPKs are disposable validation artifacts in build/, not releases.
  Remove sample packages and emulator caches after validation, preserving
  reports/evidence. Do not replace the canonical final package or content.
- Do not change system clocks automatically. Use bounded allocations and
  retain GPU fences before freeing or rewriting submitted resources.
- Public documentation describes this engine independently of other projects.
- Do not publish code or packages until dependency ownership/licenses have
  been reviewed. No automatic push as part of building or testing.

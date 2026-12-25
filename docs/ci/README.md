# Automatic tests on GitHub: written, not switched on

[`tests.yml`](tests.yml) runs the backend tests and the firmware's PC tests on every push. It lies here because the login that pushes to this
repository may not change workflows yet. **Nothing runs automatically today; it has never run on GitHub.**

To switch it on, the owner gives the login that right once (it opens a browser to confirm):

```sh
gh auth refresh -h github.com -s workflow
```

Then:

```sh
mkdir -p .github/workflows && git mv docs/ci/tests.yml .github/workflows/tests.yml
git commit -m "Run the tests on GitHub" && git push
```

Watch the first run: the tests have only run on Fedora so far. Still to add: the weekly check for known weaknesses in the backend's
packages ([resolution of the security review](../reviews/2026-12-25-security-review/resolution-backend.md), section 3).

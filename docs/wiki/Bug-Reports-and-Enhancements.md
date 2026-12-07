# Bug reports and enhancement requests

Use [GitHub Issues](https://github.com/gazillabyte/lto-squiz/issues) to request a bug fix or propose an enhancement. You need a GitHub account to submit or comment on an issue.

## Before opening an issue

1. Search existing open and closed issues for the same problem or idea.
2. Check the [latest release](https://github.com/gazillabyte/lto-squiz/releases) and [troubleshooting guide](Troubleshooting).
3. If an issue already covers your case, add relevant details there instead of creating a duplicate. A reaction can indicate interest in an enhancement.

Suspected security vulnerabilities belong in the private reporting process described in [SECURITY.md](https://github.com/gazillabyte/lto-squiz/blob/main/SECURITY.md), rather than a public issue.

## Request a bug fix

Open [a new issue](https://github.com/gazillabyte/lto-squiz/issues/new), give it a clear title such as **Reader becomes unavailable after the second scan**, and include:

- **Version:** LTO Squiz version/build from **Help > About**, plus Windows version.
- **Hardware:** reader make/model, firmware if known, and relevant reader or callback DLL version.
- **Steps:** a short numbered sequence that reproduces the problem, including tape generation and whether the tape stayed stationary.
- **Expected result:** what you expected to happen.
- **Actual result:** what happened, including exact error text and whether it occurs every time.
- **Evidence:** a cropped screenshot or sanitized log excerpt around the failure, if useful.
- **Recovery:** whether Check now, restarting the app or reconnecting the reader changes the result.

Open the log through **Open discovery log** in the tray menu. Remove credentials, authentication headers, private URLs, customer identifiers, sensitive chip/serial identifiers and unrelated data before posting. Use synthetic examples rather than attaching a production scan archive. Check screenshots for sensitive details too.

Keep one distinct problem per issue so discussion and fixes can be tracked clearly.

## Request an enhancement

Open [a new issue](https://github.com/gazillabyte/lto-squiz/issues/new) with a title that describes the desired capability. Include:

- **The task:** what you are trying to accomplish and who would use it.
- **The current difficulty:** how the application behaves today and why that does not meet your needs.
- **The desired behavior:** a concrete example of how the feature would work.
- **Alternatives:** workarounds you have tried or other approaches that would help.
- **Compatibility:** any affected reader, JSON field, endpoint or callback integration.

For a new reader request, include its model, USB identity or connection type, firmware and links to publicly shareable vendor API documentation. Do not upload proprietary SDKs or private vendor correspondence.

## Follow the request

Subscribe to the issue for updates and respond if a maintainer needs more information or a test of a proposed fix. Maintainers may combine duplicates or discuss a different solution. An issue records a request; it does not guarantee an implementation date.

When a fix is released, test it with your original steps and report the result in the issue. Contributions are welcome; discuss substantial changes in an issue before investing in an implementation.

# Security policy

## Supported versions

Security fixes target the latest LTO Squiz release or prerelease. Version **1.0.1** is the current prerelease. Earlier versions are not maintained as separate security branches. Development builds on `main` may contain changes that have not been released.

## Report a vulnerability privately

Please do not disclose an exploitable vulnerability, credentials or sensitive cartridge data in a public issue, pull request, discussion or wiki page.

Use **Security → Report a vulnerability** on this repository if GitHub private vulnerability reporting is available. Otherwise, email **[gerard.nicol@gazillabyte.com](mailto:gerard.nicol@gazillabyte.com)** with the subject **LTO Squiz security report**.

Include:

- A description of the issue and its potential impact.
- The affected version or commit, Windows version, and relevant reader model/firmware or DLL version.
- Reproduction steps and a minimal proof of concept, preferably using synthetic cartridge data.
- Sanitized error messages or log excerpts, if useful.
- Your preferred contact details and whether you would like public credit.

Do not send passwords, authentication headers, private signing keys, full production scan archives or unrelated customer information. If sensitive material is necessary to reproduce the problem, describe it first so we can arrange an appropriate way to share it.

## Scope

Reports are welcome for issues involving CM parsing, JSON/report handling, credential storage, HTTPS delivery, DLL loading, callback processing, worker-process communication, packaging or dependencies. Reader or firmware findings are also useful when they affect the application; identify the device and the observed behavior separately from the suspected cause.

Ordinary reader compatibility problems and non-sensitive bugs can be reported through [GitHub Issues](https://github.com/gazillabyte/lto-squiz/issues). If you are unsure whether an issue is security-sensitive, use the private reporting route.

## Handling reports

We will review reports, request clarification when needed and coordinate remediation and disclosure with the reporter. Updates, advisories and acknowledgement will depend on the issue and available maintainer capacity; no fixed response or repair deadline is promised.

Please allow an opportunity to investigate and prepare a fix before publishing exploit details. We will agree on any public attribution with you. There is no paid bug-bounty programme currently advertised by this project.

## Using LTO Squiz securely

- Download releases and source from [gazillabyte/lto-squiz](https://github.com/gazillabyte/lto-squiz). Compare release downloads with the supplied SHA-256 checksums.
- Load reader and callback DLLs only from sources you trust. They execute native code with your Windows user's permissions. Worker-process isolation provides fault containment, not a security sandbox.
- Treat cartridge reports and logs as operational data. Share sanitized examples, and keep production captures and vendor correspondence out of public repositories.
- Configure HTTPS endpoints you control or trust. Connection values are stored in Windows Credential Manager; exported reports and logs are local files and should be protected through normal Windows access controls.
- The published 1.0.1 MSIX is unsigned and requires an appropriate trusted signature before installation. Checksums verify file consistency; they are not code signatures.

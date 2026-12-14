# Privacy and security

## Local data

Successful scans are saved as UTF-8 JSON under `%LOCALAPPDATA%\GazillaByte\LTO Squiz`. Reports can contain cartridge and chip identifiers, drive identifiers, usage and supported volume metadata. The discovery log also contains operational device information.

These files are local files protected by normal Windows access controls; they are not encrypted by Windows Credential Manager. Closing result windows does not delete them. Review and sanitize files before sharing, and keep backups or historical exports according to your own retention policy.

## Credentials and delivery

The upload URL, user ID and password are stored in Windows Credential Manager under `GazillaByte.LTOSquiz.Upload.Connection`. They are not added to cartridge JSON. With a blank endpoint URL, no HTTP request is made.

Configured uploads use HTTPS with certificate and hostname validation and HTTP Basic authentication. Redirects are not followed. An active callback DLL can also receive report data, independently of the URL setting.

## Downloads and DLLs

Use the [official repository and releases](https://github.com/gazillabyte/lto-squiz/releases). Compare download checksums with `SHA256SUMS.txt`; checksums establish file consistency, not publisher identity or a code signature. The 1.0.2 MSIX is unsigned and needs appropriate signing before installation.

Reader and callback DLLs execute native code with your Windows user's permissions. Use trusted modules. A separate worker provides fault containment, not a security sandbox.

## Report a security issue

Follow [SECURITY.md](https://github.com/gazillabyte/lto-squiz/blob/main/SECURITY.md) for supported versions and private reporting. Avoid public exploit details or sensitive data in issues or wiki edits.


## CLI configuration and updates

CLI YAML contains device paths, endpoint URL and user ID; protect it as operational configuration. Passwords are supplied through the named environment variable, never saved in YAML. Local reports/logs are not encrypted. Optional Squiz CM updates leave persistent scan metadata and require explicit permission; see [CM updates](Squiz-CM-Updates).

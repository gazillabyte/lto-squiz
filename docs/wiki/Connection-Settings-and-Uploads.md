# Connection settings and uploads

Uploads are optional. Leave the URL blank to make no HTTP requests.

## Configure an endpoint

1. Right-click the tray icon and select **Connection settings...**.
2. Edit the URL, user ID and password in the property grid.
3. Enter the complete **HTTPS** endpoint URL and save the settings.
4. Scan a cartridge, or choose **Check now** to submit a fresh read of the current cartridge.

All three values are stored together in **Windows Credential Manager**, under `GazillaByte.LTOSquiz.Upload.Connection`. The local settings file holds preferences such as polling interval. Credentials are not included in cartridge reports.

Use an endpoint you control or trust. Updating credentials in this dialog changes what LTO Squiz uses; it does not change the account password on your server.

## What the server receives

For each successful read event, LTO Squiz saves the JSON locally, then sends its UTF-8 content as an HTTPS `POST` with HTTP Basic authentication. It is a JSON body, not a multipart file upload. TLS certificate and hostname checks are enabled; redirects are not followed.

The event ID is supplied as `Idempotency-Key`, and `X-File-Name` contains `<CMChipID>.squiz` when verified, or `scan-<event UUID>.squiz` for CLI reads without a verified CMID. Any HTTP `2xx` response indicates receipt. See the [endpoint specification](https://github.com/gazillabyte/lto-squiz/blob/main/endpoint-license.md) to implement a receiver.

## Failures and resubmission

An upload failure retains the local report and records a diagnostic status. LTO Squiz does not automatically retry failed uploads or send historical files when an endpoint is added later.

After correcting a URL, certificate or authentication problem, use **Check now** to perform a new read and delivery attempt. This creates a new event ID and timestamp. Merely leaving the same tape on the reader does not repeatedly upload it.

An active callback DLL can also process a successful scan. HTTP failure does not prevent the DLL callback from being attempted. See [Callback integrations](Callback-Integrations).


For the CLI, configure `http` in YAML and supply the password through its named environment variable; see [CLI client](CLI-Client). The request contract is shared with the desktop.

Receivers for 1.0.3 must accept the nested `metadata` object, integer UTC epoch creation time and `tape.app` application layout. Removed host/library enrichment fields are absent. HTTP 422 may indicate a report-validation mismatch; inspect the receiver validation result while keeping the local report.

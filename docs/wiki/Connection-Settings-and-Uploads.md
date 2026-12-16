# Connection settings and uploads

Uploads and unassigned tape lookup are independent. Leave both URLs blank to stay offline.

## Configure an endpoint

1. Right-click the tray icon and select **Options > Connection settings...**.
2. Enter an **Upload URL**, an **Unassigned tapes URL**, or both.
3. Enter the shared user ID and password after editing the URLs, then save. Both URLs must use HTTPS and, when used together, the same host and port.
4. To test uploads, scan a cartridge, or choose **Check now** to submit a fresh read of the current cartridge.

Both URLs and the login are stored together in **Windows Credential Manager**, under `GazillaByte.LTOSquiz.Upload.Connection`. The local settings file holds preferences such as polling interval. Credentials are not included in cartridge reports.

Use an endpoint you control or trust. Updating credentials in this dialog changes what LTO Squiz uses; it does not change the account password on your server.

## Unassigned tapes

Use the full list address, for example `https://example.org/api/v1/tapes/unassigned`, without query parameters. Normal startup and saving connection settings in a running scanner session fetch the list in the background. This works with no scanner connected. Opening a saved report by itself stays offline.

The **Unassigned tapes** submenu shows the total. Choose **View unassigned tapes** to open the list. Screen 104 groups tapes by manufacturer initially. Click any column heading to regroup by that field. Click it again to reverse group order. Expand or collapse each group using its heading. The five adjustable columns show CM-ID with an RFID icon, Manufacturer with its logo, Manufacture Date, Barcode and LTO Generation. Missing dates, barcodes and generations are blank. Drag the lower-right grip to resize the window. Use **Unassigned tapes > Refresh unassigned tapes** after uploading a batch. A failed lookup is shown separately from a zero count and does not block scanning. The list is read-only and held in memory.

## What the server receives

For each successful read event, LTO Squiz saves the JSON locally, then sends its UTF-8 content as an HTTPS `POST` with HTTP Basic authentication. It is a JSON body, not a multipart file upload. TLS certificate and hostname checks are enabled; redirects are not followed.

The event ID is supplied as `Idempotency-Key`, and `X-File-Name` contains `<CMChipID>.squiz` for every scan. Acceptance requires HTTP `2xx` plus a valid JSON acknowledgement with `success: true`. See the [endpoint specification](https://github.com/gazillabyte/lto-squiz/blob/main/endpoint-license.md) to implement a receiver.

## Failures and resubmission

An upload failure retains the local report and records a diagnostic status. LTO Squiz does not automatically retry failed uploads or send historical files when an endpoint is added later.

After correcting a URL, certificate or authentication problem, use **Check now** to perform a new read and delivery attempt. This creates a new event ID and timestamp. Merely leaving the same tape on the reader does not repeatedly upload it.

An active callback DLL can also process a successful scan. HTTP failure does not prevent the DLL callback from being attempted. See [Callback integrations](Callback-Integrations).


For the CLI, configure `http` in YAML and supply the password through its named environment variable; see [CLI client](CLI-Client). The request contract is shared with the desktop.

Receivers for 1.0.3 must accept the nested `metadata` object, integer UTC epoch creation time and `tape.app` application layout. Removed host/library enrichment fields are absent. HTTP 422 may indicate a report-validation mismatch; inspect the receiver validation result while keeping the local report.

## Endpoint acknowledgement

Return JSON with a boolean `success`, optional `outcome` and `message` strings, and optional `notes` array of strings. For example, HTTP 200 with `{"success":true,"outcome":"updated","message":"Tape record updated.","notes":["Existing CM ID matched."]}`. Return an appropriate non-2xx status and `success: false` for rejection, with useful validation notes.

The desktop includes the server feedback in scan details/logs and a shortened completion notification; the CLI prints it. HTTP 2xx alone is insufficient: an empty or malformed receipt, wrong field types or `success: false` is a delivery failure. HTTP errors always fail even when a body says success. A status-only 204 cannot carry the required receipt. Local reports are retained on failure.

Response bodies are limited to 64 KiB. Outcome is at most 128 UTF-8 bytes; message and each note are at most 2048 bytes, with at most 32 notes. Text is displayed as plain text with control characters replaced. See the [full response contract](https://github.com/gazillabyte/lto-squiz/blob/main/endpoint-license.md).

### Response logging

The desktop discovery log and CLI log record the scan event ID, HTTP status, acceptance decision and available response fields. A short `error` string can help diagnose a rejected response even if the acknowledgement is invalid. Redirects are logged and never followed. Use the final HTTPS upload URL. Review server feedback for sensitive data before sharing logs.

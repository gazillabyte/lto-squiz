# LTO Squiz endpoint specification and license

**Current contract: LTO Squiz 1.0.4; report schema label `1.0`.** Copyright (c) 2026 GazillaByte. This specification is licensed under the repository's [MIT license](LICENSE).

This document describes the current JSON request and JSON acknowledgement. The schema label remains `1.0`, but receivers written for the previous root-level envelope must migrate to the layout below. The [release notes](CHANGELOG.md) describe the changes.

This specification covers [scan uploads](#request-and-authentication) and the proposed [unassigned tape list](#list-unassigned-tapes). The list is a separate, read-only API for selecting tapes before assignment.

## Request and authentication

POST to the exact configured HTTPS URL using HTTP Basic authentication. TLS certificate and hostname checks are enabled; redirects and automatic retries are disabled. An empty URL makes no request. Save the `.squiz` report locally before attempting delivery; retain it when delivery fails.

Desktop upload and list URLs, user ID and password are stored together in Windows Credential Manager. CLI YAML names the password environment variable through `http.password_env`; that value is a variable name, never the password. Credentials are not part of the report or diagnostic logs. See [connection settings](docs/wiki/Connection-Settings-and-Uploads.md).

| Header | Value |
| --- | --- |
| `Authorization` | HTTP Basic credentials supplied by the HTTP library. |
| `Content-Type` | `application/json`. |
| `Accept` | `application/json`. |
| `Idempotency-Key` | Exactly `metadata.eventid` from this report. |
| `X-File-Name` | `<CMID>.squiz` when verified; otherwise `scan-<event UUID>.squiz`. |
| `User-Agent` | `LTO-Squiz/<software version>`, for example `LTO-Squiz/1.0.4`. |

The body is the UTF-8 JSON document itself, not multipart form data. The connection timeout is 10 seconds; the total request timeout is 30 seconds.

A verified CMID is eight uppercase hexadecimal characters in RF response byte order. A logical SCSI MAM report can omit both CMID and transponder type. A receiver must not infer a CMID from a barcode, tape serial, event UUID or filename, or require RFID-only fields merely to recognize a structurally valid report.

## Current JSON body

All examples in this document are synthetic. The following example shows the current envelope, application nesting and selected optional cartridge fields; it is not a captured scan.

```json
{
  "metadata": {
    "scanner": "Example RFID reader",
    "schemaversion": "1.0",
    "creator": "LTO Squiz",
    "softwareversion": "1.0.4",
    "scantimestamp": 1577836800,
    "eventid": "00000000-0000-4000-8000-000000000001",
    "transport": "rfid",
    "readstatus": "complete",
    "cmupdated": false,
    "leaderloaded": "inapplicable"
  },
  "tape": {
    "manufacturer": "TESTCO",
    "serial": "EXAMPLE0001",
    "ltogeneration": 6,
    "manufacturedate": "20200101",
    "usagecount": "5",
    "cm": {
      "chipid": "01020304",
      "type": 3,
      "bytecount": 16320,
      "nominalcapacitybytes": 16384,
      "usagecountsource": "CM cartridge-status thread count"
    },
    "app": {
      "ltfs": {
        "eligible": true,
        "isltfs": true,
        "applicationvendor": "EXAMPLE",
        "applicationname": "LTFS",
        "applicationformatversion": "2.4.0",
        "usermediumtextlabel": "Example archive"
      },
      "squiz": {
        "version": 1,
        "updatecounter": 1,
        "barcode": "EXAMPLE01",
        "lastscanuuid": "00000000-0000-4000-8000-000000000002",
        "lastscantimestamp": 1577836700
      },
      "unknown": [
        {
          "attributeid": "0x1402",
          "format": 0,
          "readonly": false,
          "bytecount": 4,
          "rawhex": "01020304"
        }
      ]
    }
  },
  "usage": [
    {
      "pageversion": 2,
      "drive": {
        "manufacturer": "TEST",
        "id": "EXAMPLE-DRIVE"
      },
      "stats": {
        "threadcount": 5,
        "datasetswritten": "1200",
        "datasetsread": "250"
      }
    }
  ]
}
```

Desktop and Windows/Linux CLI call exactly `CmDecoder::create_json(CmRead, ReportMetadata)` in libsquiz. Client code does not construct or enrich a separate report. The acquisition representation can be a full raw RFID image or logical SCSI MAM partition attributes; unavailable fields are omitted, not fabricated.

### Structural landmarks and metadata

A report is an object with a `metadata` object and a nonempty `tape` object. Key order is not significant. Optional cartridge sections depend on the acquired data. The shared `CmDecoder::parse_json()` checks structural landmarks and object/array shapes; it is not exhaustive per-field validation or proof of authenticity.

| Path | Meaning |
| --- | --- |
| `metadata.creator` | Creator string, normally `LTO Squiz`. |
| `metadata.scanner` | Scanner/model description, or tape-drive manufacturer and model. |
| `metadata.schemaversion` | Report schema label, currently `1.0`. |
| `metadata.softwareversion` | Producing application version, `1.0.4` for this release. Omitted by library callers that do not supply it. |
| `metadata.eventid` | UUID generated internally for this report event. Use this for request idempotency. |
| `metadata.scantimestamp` | JSON integer: report creation time in UTC Unix epoch seconds. No milliseconds, ISO string or local timezone conversion. |
| `metadata.transport` | `rfid`, `scsi` or `unknown`. This is the acquisition path, not the drive's SAS/FC/iSCSI connection type. |
| `metadata.readstatus` | `complete`, `partial`, `failed` or `unknown`. Current successful application scans use `complete`. |
| `metadata.cmupdated` | Boolean true/false, or string `unknown` / `inapplicable`. True requires a verified Squiz CM update; a write permission alone is not evidence of an update. |
| `metadata.leaderloaded` | Boolean true/false, or string `unknown` / `inapplicable`. Observed drive threading state; RFID uses `inapplicable`. It does not independently prove that internal tape-header blocks were read. |

A verified update refreshes through the same creator and preserves this scan's event UUID and creation time. The Squiz record's `lastscantimestamp` is separately stored cartridge data and can predate the current report.

### Cartridge and usage fields

Only fields with available data are emitted. Empty sections and unavailable optional values are omitted; valid numeric zero and boolean false are retained. Lowercase keys are stable; string values retain their original case. Large counters may be decimal strings to avoid integer precision loss in receiving systems.

| Path | Meaning |
| --- | --- |
| `tape.manufacturer`, `tape.serial` | Cartridge identity from CM/MAM; not the currently connected drive's identity. |
| `tape.ltogeneration` | Decoded LTO generation; not inferred solely from CM capacity/type. |
| `tape.manufacturedate` | Recorded date as `YYYYMMDD` text. |
| `tape.usagecount` | Supported thread/load counter, normally a decimal string; not the number of RFID scans. |
| `tape.cm.chipid` | Verified RF-order chip ID when available. Optional for logical MAM inputs. |
| `tape.cm.type` | Numeric transponder type 1, 2 or 3 when available. Not LTO generation. |
| `tape.cm.bytecount`, `tape.cm.nominalcapacitybytes`, `tape.cm.availablebytes` | Available cartridge-memory sizes; not tape storage capacity. |
| `tape.cm.usagecountsource` | `CM cartridge-status thread count` or `MAM 0x0003 load count`, identifying the supplied counter. |
| `barcode.value`, `barcode.source` | Barcode recorded in CM attribute 0x0806 and source `MAM 0x0806`. No library-barcode fallback is added to the report. |
| `usage` | Array of available recorded mount snapshots or recent-drive identities. |
| `usage[].drive.manufacturer`, `usage[].drive.id` | Drive identity recorded on the cartridge. The ID is not guaranteed to be a drive serial number. |
| `usage[].stats` | Supported raw snapshot counters, including thread count, data sets read/written, retries, unrecovered errors and suspended writes. Missing raw pages mean absent stats, not zero stats. |
| `usage[].mountsago` | Logical MAM recent-load offset when supplied; preserves gaps. No mount dates are invented. |
| `tape.activity` | Available lifetime/last-mount transferred-byte counters, after drive compression; not a count of unique files or logical file sizes. |
| `tape.capacity` | Capacity for a directly decoded single attribute map. |
| `tape.partitions[]` | Partition-specific data from the complete-report creator's logical MAM path, including actual partition number, capacity and available coherency information. |
| `health`, `media`, `drive` | Supported health/media/initializing-drive information recorded in cartridge data. These do not describe the currently connected host hardware. |

Partition capacity fields include `maximumbytes`, `remainingbytes` and `usedbytes`. MiB measurements are converted to bytes; used capacity is derived only when remaining does not exceed maximum. They are not necessarily whole-cartridge capacity or logical file-size totals. Do not sum cumulative usage snapshots to calculate lifetime totals.

Logical MAM can provide four recent-drive identities without the richer raw RFID mount-statistics pages. The common creator does not invent the missing counters. File counts, file types and individual file dates are not inferred; these need a tape index or catalogue.

Host device paths, current drive serial/revision, changer identities, robot/slot addresses, external barcode enrichment and drive-dependent vendor naming are not report fields. The old `source` and `vendor` enrichment sections are removed.

### Application data

| Path | Content |
| --- | --- |
| `tape.app.ltfs` | Recognized LTFS fields for an eligible LTO-5-or-newer cartridge. Omitted without supported LTFS evidence. Recognition does not verify the tape index. |
| `tape.app.squiz` | Validated version-1 `SQIZ` application record from attribute 0x1700, including available barcode, last-scan UUID/time and update counter. See [CM application format](cm-application-data.md). |
| `tape.app.unknown` | Array of unrecognized nonempty host application attributes: `attributeid`, numeric `format`, `readonly`, `bytecount` and exact lowercase `rawhex`. |
| `tape.app.usermediumtextlabel` | Standard user-medium label for a non-LTFS application. Other supported standard host fields also appear directly under `tape.app`; they are not labelled LTFS solely because those attributes exist. |
| `tape.partitions[].app.unknown` | Partition-specific unknown application records. Identical shared records appear once under `tape.app.unknown`. |

LTFS and Squiz records can coexist. Known records are decoded by name rather than duplicated as raw application data. Unknown payloads preserve their exact bytes, including binary values and padding; the full raw chip image is not uploaded.

Supported LTFS fields under `tape.app.ltfs` include application vendor/name/version/format version, localized user-medium label, `mamwrittendatetime`, `owninghost`, media-pool name/additional information, volume UUID, media-pool UUID, volume change reference, coherency information and lock state. Coherency names include `indexgeneration`, `indexblock`, `acsiversion` and applicable UUID/change-reference comparisons. With partition maps, coherency is partition-specific under `tape.partitions[].volumecoherencyinformation`.

`mamwrittendatetime` is recorded application text such as `2020-01-01T12:30`, with no assumed timezone or invented seconds. Desktop epoch display conversion does not change this field. ASCII, UTF-8 and supported UCS-2BE localization are interpreted in libsquiz. Unsupported/malformed optional named values are omitted.

## JSON acknowledgement from the endpoint

The endpoint must return `Content-Type: application/json` and a JSON object containing a boolean `success`. Optional `outcome`, `message` and `notes` explain what happened to the data. The client considers an upload successful only when **HTTP is 2xx, `success` is true and the acknowledgement is valid**.

Successful update: **HTTP 200**:

```json
{
  "success": true,
  "outcome": "updated",
  "message": "Tape record updated successfully.",
  "notes": [
    "Existing cartridge matched by CM ID.",
    "Usage history added."
  ]
}
```

Rejected report: **HTTP 422**:

```json
{
  "success": false,
  "outcome": "rejected",
  "message": "The report could not be accepted.",
  "notes": [
    "metadata.scantimestamp must be an integer."
  ]
}
```

| Response field | Contract |
| --- | --- |
| `success` | Required JSON boolean. True acknowledges acceptance; false reports application-level rejection, including when HTTP is 2xx. |
| `outcome` | Optional short string describing the server operation, such as `created`, `updated`, `duplicate`, `accepted`, `queued` or `rejected`. These are examples, not a closed enumeration; it does not override HTTP or `success`. Maximum 128 UTF-8 bytes. |
| `message` | Optional plain-text summary for the user. Maximum 2048 UTF-8 bytes. |
| `notes` | Optional array of at most 32 plain-text strings, each at most 2048 UTF-8 bytes. Use it for processing details, warnings or validation failures. |

The entire response body is limited to 64 KiB. Field order is irrelevant and extra response fields are ignored. Empty/malformed JSON, a missing/nonboolean `success`, incorrect message/note types and oversized receipts are delivery failures. A status-only 204 response does not satisfy this contract because it cannot carry the required JSON acknowledgement.

The desktop shows the endpoint's outcome/message/notes in scan details and logs, with a shortened completion notification. The CLI prints outcome, message and notes. Full raw response bodies are not dumped to logs. Control characters in displayed response text are replaced with spaces. Messages are text, not HTML, executable commands or filenames; never include passwords, authentication headers or confidential request content in them.

The optional DLL callback remains independent and can return its own message. An HTTP failure retains the local `.squiz` file and does not suppress the DLL callback. See [callback behavior](callback.md).

## Status codes and idempotency

| HTTP status | Meaning |
| --- | --- |
| `200` / `201` | Accepted/stored/updated; return `success: true` and any explanatory text. |
| `202` | Accepted for later processing; return `success: true` and an outcome such as `queued`. This acknowledges acceptance, not completion of asynchronous work. |
| `400` / `422` | Malformed or unacceptable report; return `success: false` and helpful validation notes. |
| `401` / `403` | Authentication/authorization failure. When possible, return the same JSON failure shape without exposing account details. |
| `409` | An event UUID was reused with different content. |
| `429` / `5xx` | Rate limiting or server failure; delivery fails and the local report is retained. |

A non-2xx HTTP status always fails, even if the body incorrectly says `success: true`. Conversely, a 2xx response with `success: false` fails. TLS, network and cancellation errors also fail. This version does not automatically retry uploads or replay historical files.

Use `metadata.eventid` / `Idempotency-Key` to recognize duplicate submissions. An already accepted identical event should return 2xx with `success: true`, for example `outcome: duplicate`. Reusing an event ID with different content should return 409 with `success: false`. Do not deduplicate solely by timestamp, filename or barcode. A verified in-scan CM update preserves the event before the final saved/uploaded report; only the final version is delivered.

## List unassigned tapes

**Proposed API v1** · `GET /api/v1/tapes/unassigned`

Use this collection to populate the tape selector for an authenticated user. A user can upload a batch before deciding which reseller or end-user entity should receive each tape. Listing tapes has no side effects. It neither assigns a tape nor writes to CM.

Configure the full URL without query parameters using **Unassigned tapes URL** on the desktop or `http.unassigned_url` in CLI YAML. The desktop queries on startup and manual refresh. The CLI queries after the scan and upload phase. Both clients fetch the first page without parameters and follow `nextcursor` automatically. Each client limits the list to 1,000 pages of at most 1 MiB each and rejects incomplete results. A blank URL disables this lookup independently of uploads.

### Which tapes appear

1. On the first accepted upload of a new tape with no owner UUID, the server records the authenticated uploader, generates a stable tape UUID and leaves the entity assignment empty. The uploader and the eventual owner are separate database relationships.
2. An absent `tape.app.squiz.owneruuid` on a readable report, including a tape without a Squiz record, represents no reported owner. The CM decoder omits the all-zero UUID. Treat a legacy all-zero UUID as absent. A malformed or unreadable registration requires validation before the tape becomes assignable. An owner UUID on the chip alone grants no access.
3. Return one row per tape whose uploader is the authenticated user and which has no current reseller or end-user assignment. Enforce both conditions on the server on **every page**. Do not accept an uploader, account or owner selector from the client.
4. A repeat scan of a matched tape keeps its UUID and uploader. A scan missing the owner field must never undo an assignment or transfer the record to another user. Do not merge tapes by barcode alone. Keep ambiguous matches out of the selector until resolved.
5. An assigned tape leaves this collection even if the physical CM still has no owner UUID. The database is authoritative for assignments.

### Request

Use the same HTTPS origin and HTTP Basic credentials as the v1 upload service. For example, the sibling of `https://example.org/api/v1/uploads` is `https://example.org/api/v1/tapes/unassigned`. A custom upload URL does not imply support for this route. Never forward credentials to a redirect target.

```http
GET /api/v1/tapes/unassigned?limit=100 HTTP/1.1
Host: example.org
Authorization: Basic <base64-encoded-credentials>
Accept: application/json
```

There is no request body. Both query parameters are optional.

| Parameter | Meaning |
| --- | --- |
| `limit` | Integer from 1 to 500 inclusive. Default 100. |
| `cursor` | Opaque server-issued continuation token. Omit on the first request. URL-encode the returned token on subsequent requests. |

Sort by first accepted upload time ascending, then by tape UUID ascending to break ties. Use a cursor bound to this user, this collection and the last returned sort key. Reject invalid, expired or mismatched cursors without disclosing another user's data. A page is a live view. Skip tapes assigned since the previous page. Refresh from the first page to start a new selection.

### Successful response

Return HTTP 200 with `Content-Type: application/json`, UTF-8 JSON and `Cache-Control: private, no-store`. This synthetic example shows a complete list with two tapes.

```json
{
  "success": true,
  "tapes": [
    {
      "uuid": "a500fbe9-57be-43ed-8662-9ed748d2e8bd",
      "manufacturer": "FUJIFILM",
      "manufacturedate": "20240315",
      "barcode": "EX0001L9"
    },
    {
      "uuid": "cd041379-e88e-405e-8b53-f6a8a9206449",
      "manufacturer": "HP",
      "manufacturedate": "20180907"
    }
  ]
}
```

| Field | Contract |
| --- | --- |
| `success` | Required boolean, true for a successful list. |
| `tapes` | Required array. Return `{"success":true,"tapes":[]}` when the user has no unassigned tapes. |
| `tapes[].uuid` | Required nonzero server-generated tape UUID in canonical lowercase text. Use it as the selection key across pages. CMID, scan event UUID and entity UUIDs have different meanings. |
| `tapes[].manufacturer` | Manufacturer from `tape.manufacturer`, when known. |
| `tapes[].manufacturedate` | Valid calendar date from `tape.manufacturedate` as eight digits `YYYYMMDD`. Preserve the date without a time zone. |
| `tapes[].barcode` | One text value, preserving case and leading zeros. Prefer the validated `tape.app.squiz.barcode`, then `barcode.value` from CM. Omit when neither is available. |
| `nextcursor` | Nonempty opaque string present only when another page is available. Omit on the last page. |

Omit missing optional fields instead of sending empty strings, placeholders or null. Never drop an otherwise eligible tape just because descriptive fields are unavailable. Clients should ignore additional response fields. The 64 KiB acknowledgement limit applies to upload receipts only.

For example, a page containing `"nextcursor": "cGFnZS0y"` continues with `GET /api/v1/tapes/unassigned?limit=100&cursor=cGFnZS0y`.

### Errors and assignment handoff

Use the same `success`, `outcome`, `message` and optional `notes` conventions as upload acknowledgements. Omit `tapes` and `nextcursor` on error. A failed request must never appear as an empty inventory.

| HTTP status | Outcome | Client action |
| --- | --- | --- |
| 400 | `invalid_request` | Correct invalid limits or unsupported parameters. |
| 400 | `invalid_cursor` | Restart at the first page. |
| 401 | `unauthenticated` | Check credentials. Include a `WWW-Authenticate: Basic realm="LTO Squiz"` challenge. |
| 403 | `forbidden` | The authenticated account lacks inventory access. |
| 429 | `rate_limited` | Wait for the interval indicated by `Retry-After`. |
| 503 | `unavailable` | Keep the current selection and offer a refresh. |

```json
{
  "success": false,
  "outcome": "invalid_cursor",
  "message": "Refresh the tape list and try again."
}
```

The client retains selected tape UUIDs across pages. A future assignment request will identify the selected tapes and a destination entity UUID. At assignment time the server must check that the user manages the destination reseller or end user, then atomically recheck the uploader and unassigned state of each selected tape before changing it. A stale selection must never overwrite another assignment. This GET grants no reservation or authority to assign.

## Migration from the previous body

| Previous path or behavior | Current contract |
| --- | --- |
| Root `creator`, `schemaversion`, `eventid`, `reader` | `metadata.creator`, `metadata.schemaversion`, `metadata.eventid`, `metadata.scanner`. |
| ISO text `capturedat` | Integer UTC epoch `metadata.scantimestamp`. |
| `tape.manufacturedat` | `tape.manufacturedate`. |
| Root `ltfs` | `tape.app.ltfs`. |
| `tape.squiz` | `tape.app.squiz`. |
| Generic root `application` | Supported standard non-LTFS fields directly under `tape.app`. |
| Host/library `source` and drive-dependent `vendor` | Removed; do not require these fields. |
| Mandatory RFID CMID/type for every source | Optional when not exposed by logical SCSI MAM. Never synthesize them. |
| HTTP status alone; response body ignored | HTTP 2xx plus a valid JSON acknowledgement with `success: true`. |

This specification describes an interface; it does not deploy a receiving service. See [libsquiz](libsquiz/README.md), [CLI usage](cli.md) and the [desktop guide](docs/wiki/Desktop-Client.md).

# Callback integrations

LTO Squiz can pass each successfully scanned cartridge report to an optional native callback DLL as well as to an HTTPS endpoint. This supports integration with your own inventory, archive or workflow application.

## Install an integration

1. Obtain a compatible DLL from a source you trust.
2. Exit LTO Squiz.
3. Place it beside `lto-squiz.exe`, using the name **`lto-squiz-callback.dll`**.
4. Restart LTO Squiz and inspect the discovery log to confirm initialization.
5. Scan a tape or select **Check now** to exercise the integration.

The supplied template is a placeholder. Its initialization returns `RESULT_DUMMY`, so it receives neither scan callbacks nor shutdown calls and does not suppress the normal local-viewer fallback.

## How it works

The ABI version 2 callback receives the same UTF-8 JSON saved locally, through a Windows `IStream`. It can return a UTF-8 message that appears in the scan notification. Explicit initialization and shutdown functions support integration lifecycle management.

Both an HTTP endpoint and an active callback may be used. If neither is attempted, the scan opens in the details viewer. A failed integration attempt does not itself cause that fallback.

Native DLLs run with your Windows user's permissions. The worker mechanism contains faults; it is not a security sandbox.

Developers: start with the [callback template](https://github.com/gazillabyte/lto-squiz/tree/main/templates/callback) and read the [callback contract](https://github.com/gazillabyte/lto-squiz/blob/main/callback.md). Reader hardware modules are a separate interface, documented in the [reader DLL framework](https://github.com/gazillabyte/lto-squiz/blob/main/reader-dll-framework.md).

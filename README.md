[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT) <a href="https://www.buymeacoffee.com/dvd0bvb" target="_blank"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me A Coffee" style="height:20px !important;width: 80px !important;" ></a>

# BrilliantESPCaptivePortalProvisioner

An ESP-IDF captive-portal Wi-Fi provisioner with a self-contained browser UI and no external CDN dependencies. It pairs a SoftAP IPv4-only DNS/HTTP captive-portal flow with `protocomm` endpoints and static IP configuration.

## Features

* **Captive-portal triggering:** UDP/53 DNS responder (IPv4 `A` records pointing to the AP; `NOERROR`/NODATA for other query types such as `AAAA`) plus `HTTPD_404_NOT_FOUND` redirect handling so mobile and desktop browsers surface the portal.
* **Self-contained frontend:** Static assets (`provision.html`, `provision.js`, `style.css`) are bundled with `esbuild` and embedded at build time as C++ headers (`inline constexpr std::byte` arrays), avoiding runtime external stylesheets or CDNs.
* **Provisioning & interface config:** Exposes standard `protocomm` provisioning endpoints alongside `/intf-settings` for static IP configuration.
* **Security profile:** Configured for `protocomm` security 1 with no PoP.

## HTTP & Provisioning Endpoints

| Route / Endpoint | Purpose |
| --- | --- |
| `/provision` | Captive-portal provisioning UI |
| `/provision.js` | Bundled client provisioning logic |
| `/style.css` | Stylesheet for the provisioning UI |
| `/intf-settings` | Static IP configuration endpoint |
| `protocomm` endpoints | Standard session, scan, and config provisioning routes |

## Build & Asset Pipeline

1. Optionally, build the frontend javascript (`provision.js`) with `esbuild`. The latest output is included in the `web` directory.
    ```
    cd tools/web-bundle
    npm ci
    npm run build
    ```
2. Compile and flash with `idf.py` using matching `sdkconfig` options for SoftAP, `esp_http_server`, NVS, and `protocomm` security 1 (no PoP). C++ asset headers (e.g., gzipped byte arrays) are generated as part of the ESP-IDF / CMake build.

## Scope & Limitations

* **IPv4-first provisioning:** Captive-portal provisioning targets IPv4 STA setup; IPv6 provisioning is not supported by the bundled client and has not been tested on target hardware.
* **Security mode:** Only `protocomm` security 1 without PoP is supported in the current setup.

## Future Work
- Persistent STA netif settings - if a static IP is set, store to NVS
- Support security 0 and security 1 with PoP, possibly security 2
- Support IPv6 on the client
- Unit testing

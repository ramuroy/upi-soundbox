# Trust roots

`roots.pem` holds the only certificate authorities the device accepts, for the device link and for
firmware downloads. Render serves the backend with certificates from Let's Encrypt or Google Trust
Services. Fetched on 25 December 2026 from the authorities' own sites; the fingerprints also match
the Fedora trust store of that day.

| Root | From | Valid until | SHA-256 of the certificate |
| --- | --- | --- | --- |
| ISRG Root X1 | `letsencrypt.org/certs/isrgrootx1.pem` | 4 June 2035 | `96bcec06264976f37460779acf28c5a7cfe8a3c0aae11a8ffcee05c0bddf08c6` |
| ISRG Root X2 | `letsencrypt.org/certs/isrg-root-x2.pem` | 17 September 2040 | `69729b8e15a86efc177a57afb7171dfc64add28c2fca8cf1507e34453ccb1470` |
| GTS Root R1 | `pki.goog/repo/certs/gtsr1.pem` | 22 June 2036 | `d947432abde7b7fa90fc2e6b59101b1280e0e1c7e4e40fa3c6887fff57a7f4cf` |
| GTS Root R4 | `pki.goog/repo/certs/gtsr4.pem` | 22 June 2036 | `349dfa4058c5e263123b398ae795573c4e1313c83fe68f93556cd5e8031b3c7d` |

Moving the backend to a host with another authority needs a firmware update first. These are public
certificates; there is no private key here. The QEMU build does not use this file: it trusts one
test authority made on the spot by `qemu/run.py`.

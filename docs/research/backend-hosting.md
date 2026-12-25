# Where the backend could run

Research date: 2026-12-25 (IST). Method: each provider's own pricing and documentation pages, read today with WebFetch and with `curl` (browser User-Agent) where a page needed checking word for word; `openssl s_client` for the certificate chains; TCP connect timing from the owner's PC for latency. No sign-ups, no logins, no deploy commands, no forms. No browser was available in this session (no Brave/Chrome extension connected), so pages behind a human-verification wall could not be read; each one is named below.

Notes on sources:
- Every claim carries its source URL. Anything not confirmed at a primary source is marked **UNVERIFIED**. Section 13 lists all of them.
- Every provider page cited was read on 25 Dec 2026 unless a different date is given.
- Prices change often. Three things had changed since the last public figures most people remember: Fly.io closed Mumbai and now has a Free plan, Render renamed its instance types, and Oracle halved its free Arm allowance. Re-check before paying.
- **Exchange rate used: USD 1 = ₹92.83, EUR 1 = ₹99.21.** This is the FBIL reference rate shown on the RBI home page: "INR / 1 USD : 92.8311", "INR / 1 EUR : 99.2074", "As at 1.00pm of December 24, 2026 (Source : FBIL)". https://www.rbi.org.in/
  - Cross-check: the ECB reference rates of 24 Dec 2026 give 99.3505 / 1.0695 = ₹92.89 per USD. https://www.ecb.europa.eu/stats/eurofxref/eurofxref-daily.xml
  - A card payment in USD or EUR will cost 1–4% more than this (bank mark-up). That figure is an estimate, not sourced.
- **GST.** Indian law makes a foreign supplier of online services charge 18% IGST to a buyer who is not GST-registered (the OIDAR rule, as AWS describes it for non-Indian sellers). https://aws.amazon.com/tax-help/india/ Whether each foreign provider below actually adds it to an Indian individual's invoice is stated per provider, and is **UNVERIFIED** where its own page does not say.

---

## 1. Short answer

> **Note added later the same day.** Payment data has to be stored in India (RBI, see
> [`india-compliance.md`](india-compliance.md), section 6). So Singapore, options (a) and (c), is for the
> sandbox and demos only. **For real payments use option (b), a server in India.**

**All of the six kinds of host can serve a WebSocket over HTTPS. Only some give one always-on instance with a local disk near India.**

- **(a) Cheapest that meets every requirement: Fly.io, Singapore.** List price **$2.93 a month (₹272)** for a 256 MB machine plus a 1 GB volume. Fly's Free plan covers the first $5 of usage each month once a card is on file, so the bill is **$0** while that plan lasts. Catches: Fly closed its Mumbai region, the volume lives on one physical server, and the Free plan is a new offer that can change.
- **(b) Most robust: a small VPS in India with Caddy, our own domain and Litestream.** AWS Lightsail in Mumbai, 1 GB plan: **$7 + 18% GST = $8.26 a month (₹767)**; the 512 MB plan is $5 + GST = $5.90 (₹548). The owner controls the certificate issuer, there is no platform proxy in the path, the data sits in India, and the measured round trip is 16 ms. The cost is that the owner patches and watches a server.
- **(c) First demo: Render, Singapore,** because the `render` CLI is already installed. **$7.25 a month (₹673)**: the 512 MB instance at $7 plus a 1 GB disk at $0.25, billed by the second. Render's free instance cannot be used: it sleeps after 15 minutes and has no disk.

**Do not use:** Google Cloud Run (no local disk, so no SQLite), Koyeb (volumes are a preview in Frankfurt and Washington only, and new accounts need the $29 plan), any free tier that sleeps (Render Free, Railway Free, Koyeb Free), or Oracle's Always Free tier on its own (it reclaims idle instances, and this backend is idle by Oracle's measure).

**What the device must trust** depends on the host (section 4). Observed today: Render app domains use Google Trust Services (GTS Root R4), Cloud Run uses GTS Root R1, and Fly.io, Railway and Koyeb use Let's Encrypt (ISRG Root X2, cross-signed by X1). Carry at least ISRG Root X1, ISRG Root X2, GTS Root R1 and GTS Root R4, or use the ESP-IDF certificate bundle.

---

## 2. What the backend needs

From [`../architecture.md`](../architecture.md), sections 4, 5.1 and 5.7:

| # | Need | Why |
|---|---|---|
| R1 | HTTPS with WebSocket support | The device opens one long-lived connection and pings every 20 s (protocol section 7). |
| R2 | Exactly one instance, always on | Device sessions are held in memory and SQLite has one writer. A sleeping backend would miss the gateway's notification. |
| R3 | A persistent local disk | The SQLite file in WAL mode. |
| R4 | A public HTTPS URL | The payment gateway's webhook. |
| R5 | Secrets as environment variables | `SOUNDBOX_MASTER_KEY`, gateway keys (architecture section 8). |
| R6 | Deploy from a container image or a Git repository | The backend ships as one container. |
| R7 | Tiny load | One or a few devices; 256–512 MB of memory is enough. |

---

## 3. Latency from India, and why it matters

### 3.1 Measured today

TCP connect time (one round trip) from the owner's PC (wired broadband, timezone Asia/Kolkata), 25 Dec 2026 about 04:40 IST, median of 5 connects. Measured with `curl -w '%{time_connect}'` and a Python socket connect. One line, one machine, off-peak hour: treat these as a single sample, not an average.

| Destination | Host measured | Round trip |
|---|---|---|
| Hyderabad (AWS ap-south-2) | `ec2.ap-south-2.amazonaws.com` | 4.6 ms |
| Hyderabad (Oracle) | `objectstorage.ap-hyderabad-1.oraclecloud.com` | 3.0 ms |
| Mumbai (AWS ap-south-1, Lightsail) | `lightsail.ap-south-1.amazonaws.com` | 16.8 ms |
| Mumbai (Oracle) | `objectstorage.ap-mumbai-1.oraclecloud.com` | 20.1 ms |
| Bangalore (DigitalOcean BLR1) | `blr1.digitaloceanspaces.com` | 26.6 ms |
| Singapore (AWS) | `ec2.ap-southeast-1.amazonaws.com` | 49.6 ms |
| Singapore (Hetzner) | `sin-speed.hetzner.com` | 48.3 ms |
| Singapore (DigitalOcean SGP1) | `sgp1.digitaloceanspaces.com` | 48.8 ms |
| Frankfurt (AWS) | `ec2.eu-central-1.amazonaws.com` | 139.0 ms |
| Falkenstein, Germany (Hetzner) | `fsn1-speed.hetzner.com` | 144.1 ms |
| Virginia, USA (AWS us-east-1) | `ec2.us-east-1.amazonaws.com` | 246.3 ms |
| Virginia, USA (Hetzner) | `ash-speed.hetzner.com` | 270.6 ms |
| Oregon, USA (AWS us-west-2) | `ec2.us-west-2.amazonaws.com` | 233.3 ms |

- The PC is clearly near Hyderabad (3–5 ms). A shop elsewhere in India will see different numbers to Mumbai and Hyderabad, and similar ones to Singapore and beyond.
- A second, independent source: WonderNetwork's server-to-server pings from Mumbai, read today, show Bangalore 13 ms, Hyderabad 15 ms, Chennai 24 ms, New Delhi 28 ms, Frankfurt 138 ms, London 134 ms, Washington 213 ms, San Jose 236 ms, **and Singapore 153 ms**. https://wondernetwork.com/pings/Mumbai
  - The Singapore figure is three times what was measured above. Routes to Singapore vary by carrier, so a shop's ISP may get 50 ms or 150 ms.
- **Estimates, not measured:** a shop on 4G adds roughly 20–60 ms and more jitter; a congested evening line adds more. Working ranges: India to Mumbai 10–40 ms, to Singapore 50–150 ms, to Frankfurt 130–180 ms, to the USA 200–280 ms.

### 3.2 What it means for this product

- **The payment announcement: latency matters little.** A sale is one request from the device, one call from the backend to the gateway, one notification from the gateway and one push to the device. A backend in Singapore instead of Mumbai adds about 30–35 ms to each leg, so 100–150 ms in all. A backend in the USA adds about one second. The shopkeeper waits several seconds for the customer to pay anyway. (Arithmetic on the table above.)
- **The TLS handshake on the ESP32-S3: latency matters more.** The architecture budgets 1–3 s for the handshake's computation alone (architecture section 4). On top of that come the round trips: one for TCP, one for a TLS 1.3 handshake (two for TLS 1.2), one for the WebSocket upgrade, then two for our own challenge-response (protocol section 3), plus a DNS lookup. Call it 5 round trips:
  - Mumbai or Bangalore: about 0.1 s.
  - Singapore: about 0.25 s (0.75 s on a 150 ms route).
  - Frankfurt: about 0.7 s.
  - USA: about 1.2–1.4 s.
- This is paid once per connection, not once per sale. It is paid again after every backend restart, deploy, Wi-Fi drop or proxy reset, so a host that drops connections often makes a distant region hurt more.
- Conclusion: India or Singapore are both fine. Europe is usable. The USA is the only clearly poor choice.

---

## 4. TLS certificates: what the device must trust

### 4.1 Observed chains

Run on 2026-12-24 23:02–23:03 UTC (25 Dec 2026, 04:32 IST) with OpenSSL 4.0.4:

```
echo | openssl s_client -connect HOST:443 -servername HOST -showcerts 2>/dev/null \
  | openssl x509 -noout -issuer -subject -dates
```

The full `openssl s_client -showcerts` output for each host probed, one file per host, is in [`evidence/backend-hosting/tls/`](evidence/backend-hosting/tls/). The provider pages fetched for prices were not copied into the repository.

"Sent" is the number of certificates the server sent and their total size in DER bytes, which the device must receive and parse on every handshake.

| Platform | Host probed | Leaf: subject, key, validity | Issuer chain as sent | Sent |
|---|---|---|---|---|
| Render, app domain | `hello-world-1.onrender.com` (an arbitrary name; the edge answers with the wildcard) | `CN=onrender.com`, SAN `*.onrender.com`; EC P-256; 19 Nov 2026 – 17 Feb 2027 | Google Trust Services **WE1** → **GTS Root R4** → (cross-signed by) GlobalSign Root CA, cross-certificate expires 28 Jan 2028 | 3 certs, 2,488 B |
| Render, bare domain | `onrender.com` | `CN=*.onrender.com`; RSA 2048; 21 Dec 2026 – 21 Mar 2027 | Let's Encrypt **YR2** → ISRG **Root YR** → (cross-signed by) **ISRG Root X1** | 3 certs, 4,054 B |
| Render, company site and API | `render.com`, `dashboard.render.com`, `api.render.com` | EC P-256 | Google Trust Services WE1 → GTS Root R4 → GlobalSign Root CA | 3 certs |
| Fly.io, app domain | `debug.fly.dev` | `CN=*.fly.dev`; **EC P-384**; 18 Dec 2026 – 18 Mar 2027 | Let's Encrypt **YE1** → ISRG **Root YE** → (cross-signed by) **ISRG Root X2** → (cross-signed by) **ISRG Root X1** | 4 certs, 3,404 B |
| Fly.io, site and API | `fly.io`, `api.fly.io` | EC P-384 | Same: YE1 → Root YE → X2 → X1 | 4 certs |
| Railway, app domain | `hello-world.up.railway.app` | `CN=*.up.railway.app`; EC P-256; 26 Nov 2026 – 24 Feb 2027 | Let's Encrypt **YE2** → Root YE → ISRG Root X2 → ISRG Root X1 | 4 certs, 3,401 B |
| Railway, company site | `railway.com` | RSA 2048 | Let's Encrypt YR1 → Root YR → ISRG Root X1 | 3 certs |
| Koyeb, app domain | `example.koyeb.app` | `CN=*.koyeb.app`; EC P-256; 20 Dec 2026 – 20 Mar 2027 | Let's Encrypt YE1 → Root YE → ISRG Root X2 → ISRG Root X1 | 4 certs, 3,373 B |
| Koyeb, one named host | `app.koyeb.app` | `CN=app.koyeb.app`; EC P-256 | SSL.com "Cloudflare TLS Issuing ECC CA 3" → SSL.com TLS Transit ECC CA R2 → **SSL.com TLS ECC Root CA 2022** → (cross-signed by) SecureTrust CA | 4 certs |
| Cloud Run | `hello-abcdefghij-el.a.run.app`, `hello.asia-south1.run.app` | `CN=*.a.run.app`; EC P-256; 30 Nov 2026 – 22 Feb 2027 | Google Trust Services **WR2** → **GTS Root R1** → (cross-signed by) GlobalSign Root CA, expires 28 Jan 2028 | 3 certs, 6,545 B |

What stands out:
- **A Render app is not served with a Let's Encrypt certificate today.** `*.onrender.com` resolves to Cloudflare (`gcp-us-west1-1.origin.onrender.com.cdn.cloudflare.net`, observed with `getent hosts`), and the certificate comes from Google Trust Services. A device that trusts only ISRG Root X1 would refuse a Render app.
- Render says so itself: "Render uses Let's Encrypt and Google Trust Services to issue certificates for your custom domain". https://render.com/docs/tls So a custom domain on Render can get either.
- **Koyeb shows two different issuers on two hostnames of the same platform** (it sits behind Cloudflare: `prod-glb.koyeb.app.cdn.cloudflare.net`). Platforms change issuers without notice.
- Fly.io states the issuer: "We use Let's Encrypt to issue certificates". https://docs.fly.io/about/pricing
- Railway states it for custom domains: "We provide Let's Encrypt SSL certificates using RSA-2048 keys. Certificates are valid for 90 days". https://docs.railway.com/networking/public-networking/specs-and-limits An RSA key means the YR chain, which ends at ISRG Root X1.
- Google's guidance for its own services: clients "should trust all the Certificate Authorities" in its published list and should not hard-code roots or intermediates; "Certificate chains cannot be considered static." https://pki.goog/faq/
- The algorithms seen: ECDSA P-256 and **P-384** leaves, P-384 intermediates, SHA-384 signatures, RSA 2048 and 4096. The device's mbedTLS build must keep secp384r1, SHA-384 and RSA verification enabled. (Read from the chains above; the mbedTLS configuration itself was not checked.)

### 4.2 Let's Encrypt changed in 2025–2026

- **New "Generation Y" hierarchy.** Two new roots, ISRG Root YE (ECDSA P-384) and ISRG Root YR (RSA 4096), and intermediates YE1–YE3 and YR1–YR3, were created in September 2025. https://letsencrypt.org/2025/11/24/gen-y-hierarchy
  - The new roots are "not yet widely trusted". They are cross-signed by the old ones, and the default chains are `leaf ← YE1/YE2 ← Root YE ← X2 ← X1` and `leaf ← YR1/YR2 ← Root YR ← X1`. The older intermediates E5–E9 and R10–R14 are retired. Page last updated 11 Nov 2026. https://letsencrypt.org/certificates/
  - Every Let's Encrypt chain observed in section 4.1 is already on this hierarchy.
  - **For the device:** keep trusting ISRG Root X1 and ISRG Root X2. Do not pin an intermediate: Let's Encrypt picks one "at random" to "discourage intermediate key pinning" (same post). The chain is now one or two certificates longer than before.
- **No more OCSP.** OCSP URLs were dropped from certificates on 7 May 2025 and the responders were turned off on 6 August 2025. https://letsencrypt.org/2024/12/05/ending-ocsp The device must not require OCSP or OCSP stapling.
- **Shorter certificates.** The default profile moves to 64-day certificates on 10 February 2027 and to 45-day certificates on 16 February 2028; a 45-day opt-in profile exists since 13 May 2026. https://letsencrypt.org/2025/12/02/from-90-to-45
  - For the device this only means: never pin a leaf certificate, and set the clock (SNTP) before the handshake, because a wrong clock fails a short-lived certificate sooner.
  - For a VPS: Caddy renews by itself, so nothing to do.
- **No client-authentication use.** The new intermediates do not carry the "TLS Web Client Authentication" usage. https://letsencrypt.org/2025/11/24/gen-y-hierarchy This does not affect us: the device authenticates with `K_dev`, not a client certificate.

### 4.3 What to put in the firmware

- **Small bundle (4 roots):** ISRG Root X1, ISRG Root X2, GTS Root R1, GTS Root R4. This covers every app domain observed above except the one SSL.com chain on Koyeb.
  - SHA-256 fingerprints, read from this PC's system trust store today, for checking the files that go into the firmware:
    - ISRG Root X1 (expires 4 Jun 2035): `96:BC:EC:06:26:49:76:F3:74:60:77:9A:CF:28:C5:A7:CF:E8:A3:C0:AA:E1:1A:8F:FC:EE:05:C0:BD:DF:08:C6`
    - ISRG Root X2 (expires 17 Sep 2040): `69:72:9B:8E:15:A8:6E:FC:17:7A:57:AF:B7:17:1D:FC:64:AD:D2:8C:2F:CA:8C:F1:50:7E:34:45:3C:CB:14:70`
    - GTS Root R1 (expires 22 Jun 2036): `D9:47:43:2A:BD:E7:B7:FA:90:FC:2E:6B:59:10:1B:12:80:E0:E1:C7:E4:E4:0F:A3:C6:88:7F:FF:57:A7:F4:CF`
    - GTS Root R4 (expires 22 Jun 2036): `34:9D:FA:40:58:C5:E2:63:12:3B:39:8A:E7:95:57:3C:4E:13:13:C8:3F:E6:8F:93:55:6C:D5:E8:03:1B:3C:7D`
  - Check these against the publishers' own pages before use (https://letsencrypt.org/certificates/ and https://pki.goog/repository/); the second page needs JavaScript and was not readable here, so the GTS fingerprints are from the local trust store only.
- **Or the ESP-IDF certificate bundle.** It carries Mozilla's root list: "more than 130 certificates", or a filtered set of about 38 common roots. It is updated only with the firmware (OTA). It has an option (`CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY`) for chains that contain cross-signed roots, which is exactly what Let's Encrypt and Google send today. ESP-IDF v6.1.1 documentation. https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/protocols/esp_crt_bundle.html
- **With a VPS, Caddy and our own domain, the owner controls the issuer.** Caddy uses two certificate authorities by default, "Let's Encrypt and ZeroSSL", and tries ZeroSSL if Let's Encrypt fails. https://caddyserver.com/docs/automatic-https
  - Pinning Caddy to Let's Encrypt alone lets the device carry just ISRG Root X1 and X2. The price is no fallback if Let's Encrypt is down on renewal day. The exact Caddyfile setting for this is **UNVERIFIED** (not read today).
  - ZeroSSL's root (Sectigo/USERTrust) is not in the 4-root bundle. If the ZeroSSL fallback is left on, add its root or use the ESP-IDF bundle. Which root ZeroSSL chains to today is **UNVERIFIED**.
- TLS is not the only check: the device and backend also prove themselves with `K_dev` (architecture section 4). A wrong root list makes the device fail to connect; it cannot make it accept a forged payment.

---

## 5. What bites SQLite

- **Network file systems.** "All processes using a database must be on the same host computer; WAL does not work over a network filesystem." https://www.sqlite.org/wal.html And, on locking over a network: "those have been known to operate incorrectly for some network filesystems. This has led to database corruption." https://www.sqlite.org/useovernet.html
  - This rules out Cloud Run's two volume types (section 6.5) and any host whose "persistent storage" is NFS, SMB or an object-storage mount.
- **Ephemeral container disks.** On a host without a volume, the file is lost on every deploy and restart. Render says of its free instances that changes are "lost every time the service redeploys, restarts, or spins down". https://render.com/docs/free
- **Two instances during a deploy.** A zero-downtime deploy runs the old and the new container side by side. With one file that would be two writers, and with in-memory device sessions it would be two backends. Every host below that offers a real local volume turns this off for a service with a volume, which is what we want:
  - Render: "Adding a persistent disk to your service disables zero-downtime deploys for it." https://render.com/docs/deploys
  - Fly.io: the `canary` and `bluegreen` strategies "cannot be used for Machines with attached volumes". https://docs.fly.io/reference/configuration
  - Railway: "we prevent multiple deployments from being active and mounted to the same service ... a small amount of downtime when re-deploying". https://docs.railway.com/volumes/reference
- **The `-wal` and `-shm` files.** "The WAL file is part of the persistent state of the database and should be kept with the database". https://www.sqlite.org/wal.html Put the database in its own directory on the volume and mount the directory, never a single file.
- **Copying a live database file.** A plain copy while the backend writes can produce a broken backup. Use SQLite's backup API or `VACUUM INTO` (section 7).
- **Disk snapshots.** A block-level snapshot of a running volume is like a power cut at that instant. SQLite in WAL mode is built to recover from that, provided the snapshot captures the database and its `-wal` file at the same moment. No provider below states that its snapshots are atomic across files in those words, so treat snapshots as a second line and a logical backup as the first. (Reasoning from https://www.sqlite.org/wal.html; **UNVERIFIED** per provider.)

---

## 6. Per-option notes

### 6.1 Render (web service plus persistent disk)

**Price** (https://render.com/pricing)
- Instance types are now named by size. The smallest paid one is `0.5c-512mb`: "Less than 1 CPU", 512 MB, **$7/month**. The next is `1c-2g`: 1 CPU, 2 GB, $25/month. The old names (Starter, Standard) are no longer on the page.
- Persistent disk: **$0.25 per GB per month**.
- Workspace plan: Hobby, $0/month plus compute; includes 5 GB of bandwidth, then $0.15 per GB.
- **Smallest setup that meets every need: $7 + 1 GB disk $0.25 = $7.25/month = ₹673.** Billed by the second.
- GST on a Render invoice for an Indian individual: **UNVERIFIED**. If 18% is added: $8.56 (₹794).

**Free tier** (https://render.com/docs/free)
- A free web service spins down after 15 minutes without inbound traffic and takes about a minute to wake. WebSocket messages count as traffic.
- "Free web services cannot" attach a disk; Render "might restart a Free web service at any time"; 750 free instance hours per workspace per month.
- **Does not meet R2 or R3.** No disk means the SQLite file is lost on every restart, whatever keeps it awake.

**Sleeping:** paid instances do not sleep.

**WebSockets** (https://render.com/docs/websocket)
- "Render does not enforce a maximum duration for WebSocket connections." Connections close "when the instance is replaced (for example, during a deploy)".
- The page gives no idle timeout and recommends keepalive messages and client reconnection with back-off.
- App domains sit behind Cloudflare (section 4.1). Cloudflare closes a WebSocket when "no data is transmitted in either direction for a period of time" and may restart servers, "which terminates WebSockets connections". https://developers.cloudflare.com/network/websockets/ It gives no number there. Its general limits page lists a proxy read timeout of 125 s and a proxy idle timeout of 900 s. https://developers.cloudflare.com/fundamentals/reference/connection-limits/ The often-quoted "100 seconds" is not on either page today: **UNVERIFIED**.
- A 20 s ping is far inside all of these. Expect occasional resets from the edge; the device reconnects.
- On shutdown Render sends `SIGTERM` and waits 30 s (up to 300 s if configured).

**Disk** (https://render.com/docs/disks)
- "You can't scale a service to multiple instances if it has a disk attached." "Adding a disk to a service prevents zero-downtime deploys."
- Paid web services, private services and background workers only. Not readable during the build or pre-deploy command, nor from one-off jobs.
- Size can grow, never shrink. Mount anywhere except a few exact paths (`/`, `/opt`, `/home`, `/etc`, ...); a subdirectory of those is allowed.
- **Snapshots:** "once every 24 hours", "available for seven days". Restore is whole-disk only and loses everything after the snapshot. No separate price is given on the page.

**Regions** (https://render.com/docs/regions): Oregon, Ohio, Virginia, Frankfurt, **Singapore**. No India region. A service's region cannot be changed later.

**TLS:** app domain observed on Google Trust Services (GTS Root R4); custom domains get Let's Encrypt or Google Trust Services (section 4.1). Hobby includes 2 custom domains, then $0.25 each per month. https://render.com/docs/custom-domains

**Health check:** an HTTP GET to a path; a 2xx or 3xx within 5 s passes; Render restarts the instance after 60 s of failures. https://render.com/docs/health-checks

**Set-up:** section 14.3.

### 6.2 Fly.io (Machines plus volumes)

**Regions: Mumbai is gone.**
- "For new apps, choose one of these six regions": `fra` Frankfurt, `iad` Ashburn, `lhr` London, `nrt` Tokyo, **`sin` Singapore**, `sjc` San Jose. https://docs.fly.io/reference/regions
- `bom` (Mumbai) is not in that list, and not in the list of 11 further regions "scheduled to close in 2027" either. Fly's announcement of 10 Dec 2026 says it is "consolidating Fly.io from 17 regions to 6"; 6 + 11 = 17, and none of the 17 is `bom`, so `bom` had already left the list before that (inference from the two lists; no Fly statement on `bom` itself was found). https://fly.io/changelog/2027-region-consolidation/
- An earlier Fly blog post still listed "Mumbai, India (bom)" among the regions being kept. https://fly.io/blog/the-region-consolidation-project/ The date `bom` actually closed is **UNVERIFIED**; a user thread of 14 Apr 2026 reports it "not operational" with no staff reply. https://community.fly.io/t/region-bom-not-operational/27588
- Singapore is staying, and Sydney's workloads move into it between 1 Feb and end of March 2027 (same announcement). Expect some disturbance in `sin` in that window (inference).

**Price** (https://docs.fly.io/about/pricing and https://fly.io/pricing.md)
- `shared-cpu-1x` with 256 MB: $2.19/month in Ashburn; **$2.78/month in Singapore** (multiplier 1.269).
- `shared-cpu-1x` with 512 MB: $3.69 in Ashburn; in Singapore 3.69 × 1.269 = **$4.68** (computed from the multiplier; the per-region table on the docs page is drawn by JavaScript and was not readable).
- Volume: **$0.15 per GB per month**, by provisioned size. No regional mark-up.
- Volume snapshots: $0.08 per GB per month, "First 10GB free each month".
- Shared IPv4 and IPv6: free. Dedicated IPv4: $2/month, not needed for HTTPS. First 10 single-hostname certificates free.
- Outbound data: $0.04 per GB from Asia Pacific. (India is priced at $0.12, but there is no India region now.)
- **Smallest setup that meets every need: 256 MB in `sin` + 1 GB volume = $2.93/month = ₹272.** With 512 MB: $4.83 (₹448).
- GST on a Fly invoice: **UNVERIFIED**.

**Free allowance: yes, a new Free plan** (https://docs.fly.io/about/free-plan)
- "$1 of credit with no credit card, and $5 of usage every month once you add a card." Personal organisation only; up to 3 Machines, volumes up to 5 GB each, no dedicated IPv4.
- Without a card, "Fly.io stops each Machine after 5 minutes of continuous runtime". So a card is required for an always-on backend.
- "When you use up the $5, your organization moves to Developer automatically ... the whole month's usage is billed at standard rates from the first cent".
- The old rule that waived invoices under $5 is replaced by this plan for new organisations (same page).
- **The Free plan with a card meets every requirement** at 256 MB ($2.93 of the $5). At 512 MB the margin is 17 cents, so one busy month flips the whole month to paid: about $4.90.

**Sleeping: on by default, must be turned off.**
- `fly launch` writes `auto_stop_machines = "stop"`, `auto_start_machines = true`, `min_machines_running = 0`: scale to zero. https://docs.fly.io/launch/autostop-autostart
- With one Machine in a region, the proxy "checks if the Machine has any traffic" and stops it at "a load of 0". https://docs.fly.io/reference/fly-proxy-autostop-autostart Whether an open but quiet WebSocket counts as load is not stated: **UNVERIFIED**. Do not rely on it.
- **Turn it off:** `auto_stop_machines = "off"`. Then "Fly Proxy never stops Machines". `min_machines_running = 1` is a second belt; it only has an effect when auto-stop is on.
- `fly deploy` creates 2 Machines per app by default; use `--ha=false` for one. https://docs.fly.io/about/free-plan Two Machines would be two backends.

**WebSockets**
- The only stated idle limit is old: a Fly engineer wrote on 29 Aug 2021 "60s is our timeout for connections", for any TCP connection with no traffic in either direction. https://community.fly.io/t/does-the-tls-handler-close-idle-tcp-connections-after-60s/2373 Fly's current docs show an `idle_timeout` setting but no default. https://docs.fly.io/reference/configuration Today's value is **UNVERIFIED**.
- A 20 s ping is inside 60 s. No maximum connection lifetime is documented.
- The default `kill_timeout` is 5 s after `SIGINT`, so the backend has 5 s to close connections cleanly unless raised (max 300). https://docs.fly.io/reference/configuration

**Volume** (https://docs.fly.io/volumes/overview)
- "A Fly Volume is a slice of an NVMe drive on the same physical server as the Machine". It is not network storage, which is right for SQLite.
- "Fly.io does not automatically replicate data among the volumes on an app." If the drive fails with a single volume, "the data is lost."
- One volume attaches to one Machine. 1 GB default, 500 GB maximum, can grow, cannot shrink. Encrypted at rest by default.
- **Snapshots:** daily, kept 5 days by default (1 to 60). On demand: `fly volumes snapshots create <volume id>`. A restore makes a new volume. https://docs.fly.io/volumes/snapshots Whether a snapshot is taken while the volume is in use is not stated.
- Fly itself advises "at least two Machines per app" and two volumes. We run one on purpose, so an off-host backup (section 7) is not optional here.

**TLS:** Let's Encrypt on `*.fly.dev` (observed) and on custom domains (stated). Custom domain: `fly certs add example.com`, then A/AAAA or CNAME records. https://docs.fly.io/networking/custom-domain

**Set-up:** section 14.1.

### 6.3 Railway

**Price** (https://docs.railway.com/pricing/plans and https://railway.com/pricing)
- Plans: Free $0, **Hobby $5/month**, Pro $20/month. Hobby "includes $5 of resource usage per month"; if usage is $5 or less the bill is $5.
- Usage rates: RAM $10 per GB per month, CPU $20 per vCPU per month, volume $0.15 per GB per month, egress $0.05 per GB. Usage is metered on what the container actually uses.
- **Smallest setup that meets every need: Hobby, $5/month = ₹464.** A backend using about 0.25 GB of RAM, a few percent of a vCPU and 1 GB of volume uses roughly $3 of the included $5 (estimate from the rates above).
- A credit card is needed for Hobby. GST: **UNVERIFIED**.

**Free plan and trial** (https://docs.railway.com/pricing/free-plan)
- Free plan: $0, $5 of usage a month, no card, 1 project, 3 services, each up to 1 vCPU and 0.5 GB RAM, 1 volume of 0.5 GB, no custom domain, **no region choice**.
- "Services on the Free plan run serverless. A service sleeps after 5 to 10 minutes without outbound traffic and wakes on the next request." "When the $5 runs out, your services stop".
- Sleep is triggered by outbound silence, so a backend with a connected device that it pings would stay awake. With no device connected it sleeps, and "The first request sent to a slept service may return a 502 Bad Gateway response." https://docs.railway.com/deployments/serverless That first request could be the gateway's webhook.
- **Does not meet R2.** The 30-day trial does not sleep but ends.

**Sleeping on paid plans:** "Serverless" is a per-service setting; leave it off. https://docs.railway.com/deployments/serverless

**WebSockets** (https://docs.railway.com/networking/public-networking/specs-and-limits)
- "Support for websockets over HTTP/1.1."
- "Websocket connections are exempt from these duration and inactivity limits, and can stay open indefinitely, even while idle."
- This is the clearest statement of any platform. TLS 1.2 and 1.3; SNI required.

**Volume** (https://docs.railway.com/volumes/reference)
- Size limit 5 GB on Hobby, 0.5 GB on Free. One volume per service. "Replicas cannot be used with volumes". A redeploy has "a small amount of downtime".
- Whether the volume is a local disk or network block storage is not stated: **UNVERIFIED**. It is a block device with 3,000 IOPS either way, not a shared file system.
- A container that runs as a non-root user needs `RAILWAY_RUN_UID=0` to write to the volume (same page). That weakens the container's isolation; check it against the Dockerfile.
- **Backups** (https://docs.railway.com/volumes/backups): manual, or scheduled daily (kept 6 days), weekly (27 days), monthly (89 days). Priced as volume storage for the changed data only. Restore in place or into a new service. "Wiping a volume deletes all backups."

**Regions** (https://docs.railway.com/deployments/regions): California, Virginia, Amsterdam, **Singapore** (`asia-southeast1-eqsg3a`). No India region.

**TLS:** Let's Encrypt on `*.up.railway.app` (observed, ECDSA chain to ISRG Root X2/X1) and on custom domains (stated, RSA 2048, so ISRG Root X1).

**Set-up, in brief:** account and card, Hobby plan; `railway login`, `railway init`, `railway up`; add a volume (`railway volume`), set variables, pick the Singapore region, add a health check path, `railway domain`. Command list: https://docs.railway.com/llms.txt Not written out further because Railway is not one of the three recommendations.

### 6.4 Koyeb

**Ownership changed.** Koyeb announced on 17 Feb 2026 that it is joining Mistral AI, expecting "to transition to become a core component of Mistral Compute". "The Starter plan will soon be removed and new users will instead need to subscribe to the Pro, Scale, or Enterprise plan." https://www.koyeb.com/blog/koyeb-is-joining-mistral-ai-to-build-the-future-of-ai-infrastructure

**Price** (https://www.koyeb.com/pricing and https://www.koyeb.com/docs/reference/instances)
- The pricing page today lists only Pro ($29/month, includes $10 of compute), Scale ($299) and Enterprise. No Starter plan.
- Standard instances: `nano` 0.25 vCPU / 256 MB $2.68/month; `micro` 0.5 vCPU / 512 MB $5.36/month. Eco instances are cheaper (`eco-nano` $1.61) but cannot take a volume.
- Volume price: not on the pricing page or the volumes page: **UNVERIFIED**.
- **Smallest setup for a new account: Pro, $29/month = ₹2,692**, with the instance inside the included $10.

**Free instance** (https://www.koyeb.com/docs/reference/instances)
- 512 MB, 0.1 vCPU, one per organisation, Frankfurt or Washington only. "They scale down to zero when they don't receive any traffic for 1 hour." "They can't be used with Volumes".
- **Does not meet R2 or R3**, and a new account may not be able to get one at all without a paid plan.

**Scale to zero** (https://www.koyeb.com/docs/run-and-scale/scale-to-zero): applies when the minimum number of instances is 0; keep the minimum at 1. An open WebSocket counts as activity.

**Volumes** (https://www.koyeb.com/docs/reference/volumes)
- "Volumes are in public preview and are currently only suitable for testing."
- "only available in the Washington, D.C. (`was`) and Frankfurt (`fra`) regions." Not Singapore.
- Standard and GPU instances only; "only work with Services with a scale of one"; 1 to 10 GB; local to one machine; redeploys "may experience downtime".

**Regions** (https://www.koyeb.com/docs/reference/regions): Frankfurt, Washington, Singapore, Tokyo, Paris, AWS us-east-1, San Francisco (preview). No India region.

**WebSockets:** supported (https://www.koyeb.com/docs/reference/services). No idle timeout is documented: **UNVERIFIED**. The edge is Cloudflare (section 4.1).

**Verdict:** fails on region (volume only in Europe/USA), on price, and on the vendor's own "only suitable for testing".

### 6.5 Google Cloud Run

- **No persistent local disk.** The container's file system "is an in-memory file system, so writing to it uses the instance's memory", and data "doesn't persist when the instance stops." https://docs.cloud.google.com/run/docs/container-contract
- **The two volume types are both wrong for SQLite:**
  - Cloud Storage FUSE: "not a fully POSIX-compliant file system", "does not provide concurrency control for multiple writes (file locking)", "the last write wins". https://docs.cloud.google.com/run/docs/configuring/services/cloud-storage-volume-mounts
  - NFS: "Cloud Run does not support NFS locking. NFS volumes are automatically mounted in no-lock mode." It also needs a VPC and an NFS server such as Filestore. https://docs.cloud.google.com/run/docs/configuring/services/nfs-volume-mounts
  - Both are network file systems, which SQLite's WAL mode excludes outright (section 5).
- **WebSockets work but are capped.** "WebSockets streams are HTTP requests, which are still subject to the request timeout", which is "currently up to 60 minutes" and "defaults to 5 minutes". Clients "should handle reconnecting". https://docs.cloud.google.com/run/docs/triggering/websockets So every device would be cut at least once an hour.
- **Always-on costs real money.** Minimum instances are "a best-effort target" and "can be restarted at any time". https://docs.cloud.google.com/run/docs/configuring/min-instances "A Cloud Run instance that has any open WebSocket connection is considered active, so CPU is allocated."
  - Instance-based billing: $0.000018 per vCPU-second and $0.000002 per GiB-second; Mumbai (`asia-south1`) is a Tier 1 region, Delhi (`asia-south2`) is Tier 2. https://cloud.google.com/run/pricing
  - One vCPU and 512 MiB for 730 hours: $47.30 + $2.63 = **$49.93/month (₹4,635)**; about $44.71 (₹4,150) after the monthly free tier of 240,000 vCPU-seconds and 450,000 GiB-seconds. (Arithmetic on the listed rates.) A fraction of a vCPU would cost less; the minimum allowed is **UNVERIFIED**.
- **TLS:** `*.run.app` on Google Trust Services, GTS Root R1 (observed).
- **Verdict: not usable** with SQLite. It would need a database server, which the architecture chose not to have (UP-019).

### 6.6 A small VPS with Caddy

Common to all VPS options:
- Caddy in front of the backend gets and renews certificates by itself when "your domain's A/AAAA records point to your server" and "ports 80 and 443 are open externally". https://caddyserver.com/docs/automatic-https
- Caddy's `reverse_proxy` "supports WebSocket connections". Stream timeout: "Default: no timeout". A Caddy config reload closes open WebSockets unless `stream_close_delay` is set. https://caddyserver.com/docs/caddyfile/directives/reverse_proxy
- No platform proxy, so no idle limit and no maximum connection lifetime other than our own.
- The disk is the server's own local SSD: right for SQLite. Nothing sleeps. One instance by construction.
- **A domain name is required** (a certificate needs a name). Its yearly price was not researched.
- **The owner becomes the operator:** OS updates, firewall (22, 80, 443 only), SSH keys, Docker, monitoring, and restoring from backup. On a platform these are someone else's job.

#### Hetzner Cloud (nearest region: Singapore)

- Regular Performance plans, read word for word from https://www.hetzner.com/cloud/regular-performance: **CPX02** (1 AMD vCPU, 1 GB, 20 GB NVMe) is €5.49/month in Helsinki, €6.49 in Germany and **€7.99 in Singapore**; CPX12 (1 vCPU, 2 GB, 40 GB) is €15.99 in Singapore. All "excl. VAT", "Price incl. IPv4".
- Singapore servers include only 0.5 TB of traffic (20 TB in the EU). Ample for us.
- Cost-Optimized plans (CX23 €5.99, CAX11 €6.49) are listed for Germany and Finland only. https://www.hetzner.com/cloud/cost-optimized
- **€7.99 = ₹793 = about $8.54** (converted at the FBIL rates; Hetzner's own USD price list was not read: **UNVERIFIED**).
- Backups: daily, 7 slots, priced relative to the server, "starting at: € 1.0980", which is 20% of €5.49. For CPX02 in Singapore that would be about €1.60 (computed). Snapshots: €0.0143 per GB per month. Backups and snapshots "do not include any Volumes". https://www.hetzner.com/cloud/regular-performance and https://docs.hetzner.com/cloud/servers/backups-snapshots/overview
- A Primary IPv4 is €0.50/month when bought separately; IPv6 is free. https://docs.hetzner.com/cloud/servers/overview
- Every plan on both pages carried the text "This product is currently unavailable. Please check back later." in the page source. It may be a placeholder that a script hides, or real stock shortage: **UNVERIFIED**. Check in the console before planning on it.
- VAT or GST for a customer in India: **UNVERIFIED**.
- Singapore from India: 48 ms measured, but see the 153 ms figure in section 3.1.

#### DigitalOcean (Bangalore, BLR1)

- Basic Droplets: **$4/month** (512 MiB, 1 vCPU, 10 GiB SSD, 500 GiB transfer); **$6/month** (1 GiB, 1 vCPU, 25 GiB, 1,000 GiB). A public IPv4 is included. https://www.digitalocean.com/pricing/droplets
- Backups: "20% of Droplet cost for weekly backups, or 30% for daily"; or usage-based from $0.01 per GiB per month. Snapshots: $0.06 per GB per month. (Same page.)
- BLR1 (Bangalore) is open for new resources: Basic Droplets, standard Volumes and backups are available there. https://docs.digitalocean.com/platform/regional-availability/ Whether the $4 size itself is offered in BLR1 is **UNVERIFIED**.
- **India: 18% tax, since 1 July 2017.** https://docs.digitalocean.com/platform/billing/taxes/
- **$4 + GST = $4.72 = ₹438.** With weekly backups: $4.80 + GST = $5.66 = ₹526. The $6 size with weekly backups: $7.20 + GST = $8.50 = ₹789.
- Bangalore from the owner's PC: 27 ms measured.

#### AWS Lightsail (Mumbai, ap-south-1)

- Linux bundles with a public IPv4: **$5/month** (512 MB, 2 vCPUs, 20 GB SSD), **$7/month** (1 GB, 2 vCPUs, 40 GB), $12 (2 GB). https://aws.amazon.com/lightsail/pricing/
- IPv6-only bundles: **$3.50/month** (512 MB), $5 (1 GB). (Same page.)
  - **Not usable here.** Many Indian broadband lines and most payment gateways' webhook senders are IPv4-only (general knowledge, not sourced), and "Static IPs cannot be attached to IPv6-only instances". https://docs.aws.amazon.com/lightsail/latest/userguide/amazon-lightsail-frequently-asked-questions-faq-billing-and-account-management.html
- Mumbai plans "include half the data transfer allowances": 0.5 TB on the $5 plan. (Pricing page.)
- A static IPv4 is free while attached; snapshots, manual and automatic, are **$0.05 per GB-month** and incremental. (FAQ above.)
- Free trial: the old three-month offer is gone. "These offers are no longer available to new Lightsail customers"; new accounts get "up to $200 USD in free AWS credits" instead. (FAQ above.)
- Regions: Mumbai yes; Singapore yes; **Hyderabad (ap-south-2) is not a Lightsail region.** https://docs.aws.amazon.com/lightsail/latest/userguide/understanding-regions-and-availability-zones-in-amazon-lightsail.html Hyderabad would mean plain EC2, whose price was not researched.
- **GST: 18%.** Amazon Web Services India Private Limited invoices customers in India; "GST now applies on all sales of cloud services made by AWS India to buyers in India." https://aws.amazon.com/tax-help/india/
- **$5 + GST = $5.90 = ₹548. $7 + GST = $8.26 = ₹767.**
- Mumbai from the owner's PC: 17 ms measured.

#### Oracle Cloud "Always Free" (Mumbai or Hyderabad)

- Regions: India West (Mumbai) `ap-mumbai-1` and India South (Hyderabad) `ap-hyderabad-1`, one availability domain each. https://docs.oracle.com/en-us/iaas/Content/General/Concepts/regions.htm
- Shapes (https://docs.oracle.com/en-us/iaas/Content/FreeTier/freetier_topic-Always_Free_Resources.htm):
  - Two AMD VMs, `VM.Standard.E2.1.Micro`: "1/8th of an OCPU", 1 GB each.
  - Arm `VM.Standard.A1.Flex`: "the first 1,500 OCPU hours and 9,000 GB hours per month ... equivalent to 2 OCPUs and 12 GB of memory".
  - 200 GB of block storage in total, five volume backups, 10 TB of outbound data a month.
  - "You must create the Always Free compute instances in your home region." The home region is chosen at sign-up and cannot be changed (the second half is general knowledge: **UNVERIFIED** today).
- **The Arm allowance was halved in 2026.** It was 4 OCPUs and 24 GB until 15 June 2026; the change was made in the documentation with no announcement. Secondary source: https://infoq.com/news/2026/07/oracle-cloud-free-tier-limits/
- **Idle instances are reclaimed.** Oracle "will deem virtual machine and bare metal compute instances as idle if, during a 7-day period": "CPU utilization for the 95th percentile is less than 20%", "Network utilization is less than 20%", and, for A1 shapes, "Memory utilization is less than 20%". (Always Free page above.)
  - **This backend is idle by that test**: one device and a 20 s ping use almost no CPU or network.
  - The usual advice is that upgrading the account to Pay As You Go exempts it from reclamation. The page read today does not say so: **UNVERIFIED**.
- **Capacity.** The page itself describes the "out of host capacity" error as "a temporary lack of Always Free shapes in your home region". Whether Mumbai or Hyderabad have capacity today is **UNVERIFIED**.
- **Anecdotes, not verified, from Oracle's own forums:** accounts and instances terminated without notice or reason.
  - https://community.oracle.com/CustomerConnect/discussion/840035/my-always-free-account-was-terminated-without-notice-or-reason
  - https://community.oracle.com/CustomerConnect/discussion/875400/free-tier-instance-terminated-without-warning-need-urgent-help-recovering-data
  - https://forums.oracle.com/ords/apexds/post/always-free-tier-account-suspended-without-clear-reason-3380
  - These are individual posts; how common the problem is cannot be told from them.
- Price: **$0**. Mumbai 20 ms and Hyderabad 3 ms from the owner's PC.
- **Verdict:** the best price and the best location, and the worst guarantee. Fine for a test, with a tested off-host backup. Not a host to rely on for R2.

### 6.7 India-based providers

Only what could be sourced today.

| Provider | Smallest plan found | Price | Notes | Source |
|---|---|---|---|---|
| Hostinger (India data centre) | KVM 1: 1 vCPU, 4 GB, 50 GB NVMe, 4 TB | **₹599/month ($6.45)** only when paid as ₹14,376 for 24 months; "Renews at ₹999/mo" ($10.76) | "Prices are listed without GST": ₹707 with 18%. Free weekly backups. City of the India data centre not named. | https://www.hostinger.com/in/vps-hosting |
| MilesWeb | Cloud VPS SM-L1: 1 vCPU, 4 GB, 50 GB NVMe, 4 TB | ₹599/month promotional, ₹949 on renewal ($6.45 / $10.22) | "India data center", city not named; dedicated IP; taxes extra. Term for the promotional price not stated. | https://www.milesweb.in/hosting/vps-hosting |
| E2E Networks | E1LC-2.6GB: 2 vCPU, 6 GB | ₹4.48 per hour, which is about ₹3,270 for 730 hours ($35) | The same row shows a monthly price of "₹894.02" and "$32.32", which disagree with each other; the lower figure is **UNVERIFIED**. A reserved IP is ₹199/month. GST is extra on the lines that say so. Sized for bigger work than ours. | https://www.e2enetworks.com/pricing |
| Utho | Not read | **UNVERIFIED**: a third-party listing shows "Utho Basic 1, INR 1,410.00/mo" | utho.com/pricing answered HTTP 403 to both WebFetch and curl, and no browser was available. | https://www.whtop.com/plans/utho.com/151195 |
| DigitalOcean BLR1, AWS Mumbai, Oracle Mumbai/Hyderabad | See section 6.6 | | Foreign companies with data centres in India. | |

- The Indian VPS offers are cheap per GB of RAM but sold on long prepaid terms, and they give far more server than this backend needs. None was found with a 512 MB plan at a matching price.
- AWS has a Hyderabad region (it answered in 4.6 ms, section 3.1), but not through Lightsail.

---

## 7. Backups that do not depend on the provider

Provider snapshots (sections 6.1–6.6) live in the same account, and often in the same region, as the disk. Losing the account loses both. So:

- **Litestream.** "It runs as a separate background process and continuously copies write-ahead log pages from disk to a replica", by "effectively taking over the checkpointing process". A full snapshot is taken every 24 hours by default. Current release line v0.5.x. Replication is asynchronous, so the last second or so of writes can be lost. https://litestream.io/how-it-works/
  - It runs beside the backend on the same disk, so it works on every option above that has a real volume. The exact way to run it inside one container (as the parent process of uvicorn) was not re-read today: **UNVERIFIED**; see https://litestream.io/
  - Because it takes over checkpointing, the backend must not run its own aggressive checkpoints against it. Check this against the `store` module before turning it on (not checked here).
- **SQLite's own backup.** The online backup API copies a database while it is in use: "the source database does not need to be locked for the duration of the copy". `VACUUM INTO` "will make a vacuumed copy of a live SQLite database into a separate file." https://www.sqlite.org/backup.html
  - Simplest form: a daily job runs `sqlite3 soundbox.db ".backup /tmp/backup.db"`, compresses it, and uploads it. Python's `sqlite3` module exposes the same API (`Connection.backup`), so the backend could do it itself with no extra tool (standard library; not sourced here).
- **Where to put it.**
  - Cloudflare R2: 10 GB-months of storage, 1 million Class A and 10 million Class B operations free each month; then $0.0185 per GB-month (rising from $0.015); no egress charge. https://developers.cloudflare.com/r2/pricing/
  - Backblaze B2: "The first 10 GB is always free"; then from $6.95 per TB per month; egress free up to 3× the stored amount. https://www.backblaze.com/cloud-storage/pricing
  - Either is free at our size. Both store outside India; a backup holds the same data as the database, so section 9 applies to it too. An S3 bucket in Mumbai avoids that question (price not researched).
- **A backup is not proven until a restore has been done once.** Do one restore into a scratch directory before the first real sale.

---

## 8. Sleeping and scale to zero, in one place

| Host | Sleeps by default? | How to stop it |
|---|---|---|
| Render, paid instance | No | Nothing to do |
| Render, free instance | Yes, after 15 min idle | Cannot be turned off |
| Fly.io | **Yes**: `fly launch` writes scale-to-zero settings | `auto_stop_machines = "off"`; one Machine (`--ha=false`); a card on file |
| Railway, Hobby | No (Serverless is a setting) | Leave Serverless off |
| Railway, Free | Yes, 5–10 min after the last outbound packet | Cannot be turned off |
| Koyeb, paid | Only if minimum instances is 0 | Minimum 1 |
| Koyeb, free | Yes, after 1 hour | Cannot be turned off |
| Cloud Run | Yes | `--min-instances 1` and instance-based billing (`--no-cpu-throttling`); still "best-effort" |
| VPS | No | Nothing to do |
| Oracle Always Free | No, but an idle instance may be **reclaimed** | **UNVERIFIED**: upgrade to Pay As You Go |

Sources as given in section 6.

---

## 9. Data localisation (not legal advice)

**This section is not legal advice.** It records what the primary texts say and how they plausibly apply. A lawyer or the payment aggregator's compliance team decides.

**RBI, "Storage of Payment System Data"**
- Circular RBI/2017-18/153, DPSS.CO.OD No.2785/06.08.005/2017-2018, 6 April 2018, read at the primary source today (plain `curl` with a browser User-Agent worked): "All system providers shall ensure that the entire data relating to payment systems operated by them are stored in a system only in India. This data should include the full end-to-end transaction details / information collected / carried / processed as part of the message / payment instruction." It is addressed to "Authorised Payment Systems" and banks, and issued under the Payment and Settlement Systems Act 2007. https://www.rbi.org.in/Scripts/NotificationUser.aspx?Id=11244&Mode=0
- FAQ of 26 June 2019, also read at the primary source (https://www.rbi.org.in/Scripts/FAQView.aspx?Id=130):
  - "The directions are applicable to all Payment System providers authorised / approved by the Reserve Bank of India (RBI) to set up and operate a payment system in India".
  - They "are also applicable in respect of the transactions through system participants, service providers, intermediaries, payment gateways, third party vendors and other entities (by whatever name referred to) in the payments ecosystem, who are retained or engaged by the authorised / approved entities for providing payment services."
  - "The responsibility to ensure compliance ... would be on the authorised / approved PSOs".
  - The data covered includes "Customer data (Name, Mobile Number, email, Aadhaar Number, PAN number, etc. as applicable)" and "Transaction data (originating & destination system information, transaction reference, timestamp, amount, etc.)".
- **New on 24 December 2026:** RBI issued three consolidating directions the day before this research: "Payment Systems – Operational Governance" (RBI/DPSS/2026-27/483), "Digital Payments – Customer Protection" (/484) and "Payment Systems – Miscellaneous" (/485). https://www.rbi.org.in/
  - The repeal lists of /484 and /485 were read and do **not** include the 2018 storage circular. https://rbi.org.in/scripts/BS_ViewMasDirections.aspx?id=13807 and https://rbi.org.in/scripts/BS_ViewMasDirections.aspx?id=13808
  - The Operational Governance direction is the natural home for a data-storage rule. Its page (https://rbi.org.in/scripts/BS_ViewMasDirections.aspx?id=13806) has no text, only a PDF on rbidocs.rbi.org.in, which answered with a human-verification page. **Whether it repeals and restates the 2018 circular, and whether the wording changed, is UNVERIFIED.** The 2018 circular's own page was still served today.

**Does it plausibly apply to this backend?**
- The rule binds authorised payment system operators and banks, and reaches the entities they "retained or engaged ... for providing payment services". Our backend belongs to the merchant side: it is the shop's own till software, a customer of the licensed payment aggregator. It is not engaged by the aggregator to provide a payment service. On that reading the circular does not bind it directly, and the aggregator holds the full payment data in India under its own licence.
- Against that: what we store (amount, time, gateway reference, a masked payer name) is the kind of thing the FAQ lists as transaction and customer data. An aggregator may pass its obligation on by contract; the merchant agreement of whichever gateway is chosen should be read for a clause on where the merchant keeps transaction data. No such clause was looked for today: **UNVERIFIED**.
- If this project ever hosts the backend for other shops as a service, it stops looking like a merchant's own software and starts looking like a service provider in the payments chain. The question should be asked again then.

**Digital Personal Data Protection Act 2023 and Rules 2025**
- Section 16(1): "The Central Government may, by notification, restrict the transfer of personal data by a Data Fiduciary for processing to such country or territory outside India as may be so notified." Section 16(2) keeps any stricter law (such as the RBI rule) in force. So transfer abroad is allowed unless a country is on a restricted list. https://www.meity.gov.in/static/uploads/2024/06/2bf1f0e9f04e6fb4f8fef35e82c42aa5.pdf
- The Rules were "notified on 14 November 2025", with "an eighteen-month period for phased compliance". https://static.pib.gov.in/WriteReadData/specificdocs/documents/2025/nov/doc20251117695301.pdf
- Whether any country has been notified as restricted, and the text of the Rules' own cross-border rule (reported as Rule 15 by law-firm summaries), were not read at a primary source (the MeitY page for the Rules answered HTTP 403): **UNVERIFIED**.
- A masked payer name tied to a payment time is still personal data on a cautious reading, so the Act's ordinary duties (security, breach notice, deletion when no longer needed) would apply wherever the server is.

**Practical point:** hosting in Mumbai, Hyderabad or Bangalore avoids the whole question, for the database and, if the bucket is also in India, for the backups. Singapore is defensible for a merchant's own records today but invites the question. That is one of the reasons recommendation (b) is in India.

---

## 10. Comparison table

Monthly cost is the smallest configuration that meets every need, with a 1 GB disk where disk is priced separately. USD → INR at ₹92.83; EUR at ₹99.21. "+GST" means the provider's own page confirms 18% for India; elsewhere GST is **UNVERIFIED** and not added.

| Option | Monthly cost USD / INR | Always on? | Persistent local disk? | WebSocket idle limit | Nearest region to India | Default-domain TLS issuer (observed) | Disk backup | Main catch |
|---|---|---|---|---|---|---|---|---|
| **Fly.io** `shared-cpu-1x` 256 MB + volume | $2.93 / ₹272 list; **$0** under the Free plan's $5 a month | Yes, after turning auto-stop off; card required | Yes, NVMe on one host | 60 s (2021 staff post; today's value **UNVERIFIED**); no lifetime cap documented | Singapore (Mumbai closed) | Let's Encrypt YE1 → ISRG Root X2 → X1 | Daily snapshots, 5 days, first 10 GB free | Volume is on one server with no replication; Free plan is new; region changes under way |
| **Railway** Hobby | $5 / ₹464 | Yes (Serverless off) | Yes; local or network not stated | None: "can stay open indefinitely, even while idle" | Singapore | Let's Encrypt YE2 → ISRG Root X2 → X1 | Manual and scheduled backups, billed as storage | Free plan sleeps; volume type not documented |
| **Render** `0.5c-512mb` + disk | $7.25 / ₹673 | Yes (paid) | Yes | None stated by Render; Cloudflare edge in front | Singapore | Google Trust Services WE1 → GTS Root R4 | Daily snapshots, 7 days, whole-disk restore | Device must trust Google's roots; free tier unusable |
| **Koyeb** Pro + `nano` | $29 / ₹2,692 | Yes (minimum 1) | Preview only, Frankfurt/Washington | **UNVERIFIED** | Singapore for compute; Frankfurt for volumes | Let's Encrypt YE1 (one host showed SSL.com) | Snapshots; price **UNVERIFIED** | Volumes "only suitable for testing"; being absorbed by Mistral |
| **Cloud Run** 1 vCPU, 512 MiB, min 1 | $49.93 / ₹4,635 | Best effort | **No** | 60 min hard cap per connection | Mumbai | Google Trust Services WR2 → GTS Root R1 | None (no disk) | Cannot hold SQLite |
| **Hetzner** CPX02 Singapore + Caddy | €7.99 ≈ $8.54 / ₹793 | Yes | Yes | None (own Caddy) | Singapore | Own domain: Let's Encrypt by default | Backups +20%; snapshots €0.0143/GB | Singapore only; stock notice on page; own server to run |
| **DigitalOcean** $4 Droplet BLR1 + Caddy | $4 +GST = $4.72 / ₹438 | Yes | Yes | None (own Caddy) | **Bangalore** | Own domain: Let's Encrypt by default | Weekly backups +20%; snapshots $0.06/GB | 512 MiB and 10 GiB is tight for Docker + Caddy; own server to run |
| **AWS Lightsail** $5 Mumbai + Caddy | $5 +GST = $5.90 / ₹548 ($7 plan: $8.26 / ₹767) | Yes | Yes | None (own Caddy) | **Mumbai** | Own domain: Let's Encrypt by default | Snapshots $0.05/GB-month | Own server to run; needs a domain |
| **Oracle Always Free** + Caddy | $0 | **Not guaranteed**: idle instances reclaimed | Yes | None (own Caddy) | **Mumbai, Hyderabad** | Own domain: Let's Encrypt by default | 5 volume backups included | Reclamation, capacity, termination anecdotes |
| **Hostinger India** KVM 1 + Caddy | ₹599 ($6.45) on a 24-month prepayment; ₹999 after; +GST | Yes | Yes | None (own Caddy) | India (city not named) | Own domain: Let's Encrypt by default | Free weekly backups | ₹14,376 up front; far more server than needed |

---

## 11. Recommendation

### (a) Cheapest that meets every requirement: Fly.io in Singapore

- **$2.93 a month (₹272)** at list price: $2.78 for a 256 MB `shared-cpu-1x` Machine in `sin` plus $0.15 for a 1 GB volume. Under the Free plan, with a card on file, the first $5 of usage each month is covered, so **$0**.
- It meets R1–R7: HTTPS and WebSockets through Fly Proxy, one Machine that never stops once `auto_stop_machines = "off"` is set, a real local NVMe volume, a public `*.fly.dev` URL, secrets, deploy from a Dockerfile or an image.
- 256 MB should hold one Python process serving a few devices, but that is an estimate; measure the backend's memory before choosing. At 512 MB the list price is $4.83 (₹448), which leaves 17 cents under the $5 line.
- Why not the cheaper-looking ones: Oracle is $0 but does not guarantee R2; DigitalOcean's $4 Droplet is $4.72 with GST, more than Fly's list price, and needs a domain and a server to run.
- Reasons to hesitate: the volume has no redundancy (run Litestream or a daily backup from day one); Fly has just closed Mumbai and is closing 11 more regions by March 2027; the Free plan is recent and can be withdrawn; Singapore is 50 ms on a good route and 150 ms on a bad one.

### (b) Most robust: AWS Lightsail in Mumbai, with Caddy, our own domain and Litestream

- **$7 + GST = $8.26 a month (₹767)** for the 1 GB plan, which leaves room for Docker, Caddy, the backend and Litestream. The 512 MB plan at **$5.90 (₹548)** will probably run it but is tight (estimate, not measured). Add a domain name and a few rupees of snapshots.
- Why it is the most robust:
  - **We choose the certificate issuer.** Caddy with Let's Encrypt means the device needs ISRG Root X1 and X2 and nothing else, and no platform can switch issuer under us (section 4).
  - **Nothing between the device and the backend** but Caddy: no shared proxy idle timeout, no edge restarts, no hourly cap.
  - **Closest to the shops:** 17 ms measured to Mumbai. Every reconnect is about 0.1 s of network instead of 0.25–0.75 s.
  - **Data and snapshots stay in India** (section 9), on an Indian invoice with GST.
  - **Local SSD, one process, no deploy machinery** to run two copies by accident.
  - A static IPv4 is included, which a gateway may want to allow-list.
- What it costs in work: the owner patches the OS, keeps the firewall and SSH keys, and watches the server. A failed server is restored from a snapshot or from Litestream by hand. That is the trade: fewer surprises from a platform, more duties for the owner.
- DigitalOcean BLR1 ($6 Droplet + weekly backups + GST = $8.50, ₹789) is an equal alternative, 27 ms away. Choose by which console the owner prefers.

### (c) First demo: Render in Singapore

- **$7.25 a month (₹673)**, billed by the second: a one-week demo costs about $1.70 (₹157).
- The `render` CLI is installed (v2.25.0; v2.46.1 is offered as an update). A `render.yaml` in the repository describes the whole service (section 14.3), so the demo is reproducible and can be deleted in one step.
- It meets R1–R7 on the paid instance with a disk. The disk turns off zero-downtime deploys, which is exactly the single-writer behaviour we want.
- Two things to settle before a device talks to it:
  - **The device or simulator must trust GTS Root R4** (and should carry R1 too), because `*.onrender.com` is served with a Google Trust Services certificate today.
  - **Do not use the free instance**, even for a demo with the mock gateway: no disk, and it sleeps.
- For a demo with only the device simulator on a laptop, no host is needed at all.

---

## 12. Remaining risks

- **Fly.io's footprint is shrinking.** Mumbai is gone; Singapore is absorbing Sydney in early 2027. A further change would force a region move, and a volume cannot move regions without a restore.
- **Single-host volumes** (Fly.io, Koyeb, any VPS): a hardware failure loses everything since the last off-host backup. The exactly-once rule (architecture 5.3) survives a restore only if the gateway's notifications are re-sent or re-fetched for the gap; the `reconcile` module's status checks cover open sales, not ones already closed in the lost window.
- **Free allowances end.** Fly's Free plan, Oracle's Always Free limits (halved without notice in June 2026) and Railway's Free plan are marketing decisions.
- **Issuers change.** Section 4.1 is a snapshot of one night. Render already uses two authorities. A firmware with too small a root list would lock devices out until an OTA, and an OTA needs a connection. Carry the wider bundle, and keep a tested way to update roots.
- **Cross-signed chains expire.** The GlobalSign cross-certificates for GTS Root R1 and R4 end on 28 Jan 2028. Devices that trust the GTS roots directly are unaffected; devices that trusted only GlobalSign Root CA would break.
- **Edge resets.** On Render and Koyeb a Cloudflare edge sits in front and restarts on its own schedule. Each reset costs the device a 1–3 s handshake. The frequency is unknown until measured with a simulator left running for a week.
- **Latency to Singapore varies by carrier** (50 ms measured, 153 ms from a second source).
- **Memory.** 256 MB (Fly) and 512 MB with Docker and Caddy (Lightsail $5, DigitalOcean $4) are estimates. Measure the backend's resident memory before committing.
- **Regulation moved yesterday.** RBI's Operational Governance direction of 24 Dec 2026 was not readable; section 9 may need rewriting once it is.
- **GST and card mark-up** could add 18% plus a few percent to every foreign provider's price.

---

## 13. Everything left UNVERIFIED

1. GST on invoices from Render, Fly.io, Railway, Koyeb, Hetzner, Oracle and the Indian VPS resellers' exact tax treatment. (Confirmed only for AWS and DigitalOcean; Hostinger and E2E state prices exclude GST.)
2. Card mark-up on USD/EUR payments (1–4% is an estimate).
3. The date Fly.io closed `bom`, and Fly Proxy's current idle timeout for WebSockets (60 s is a 2021 staff post).
4. Whether Fly Proxy counts an open, quiet WebSocket as load when auto-stop is on.
5. Fly.io's 512 MB price in Singapore ($4.68 is computed from the published multiplier).
6. Whether Fly, Render and Railway snapshots are taken atomically while the volume is in use.
7. Cloudflare's "100 seconds" WebSocket idle figure (not on Cloudflare's pages today; 125 s read timeout and 900 s idle are).
8. Render's idle timeout for WebSockets (none documented).
9. Whether a Railway volume is local or network block storage.
10. Koyeb: volume and snapshot price; idle timeout at the edge; whether a new account can still get a free instance.
11. Cloud Run: the minimum CPU allowed with instance-based billing; whether two instances can run during a revision roll-out with a maximum of one.
12. Hetzner: its own USD prices; the "currently unavailable" text on every plan; VAT or GST for India; backup price for CPX02 in Singapore (20% is inferred from the "starting at" figure).
13. DigitalOcean: whether the $4 size is offered in BLR1.
14. Oracle: whether Pay As You Go accounts are exempt from idle reclamation; today's capacity in Mumbai and Hyderabad; whether the home region can be changed; how common account terminations are.
15. E2E Networks' monthly price for E1LC-2.6GB (its page shows ₹894.02 beside $32.32). Utho's prices (site refused automated reads). MilesWeb's promotional term.
16. India-wide claims about IPv4-only broadband and gateway webhooks (general knowledge).
17. The 4G and peak-hour latency ranges in section 3.1 (estimates).
18. GTS root fingerprints against Google's own repository page (read from the local trust store only); which root ZeroSSL chains to; the Caddyfile setting that restricts Caddy to Let's Encrypt.
19. The device's mbedTLS configuration (P-384, SHA-384, RSA-4096 verification) against the chains in section 4.1.
20. Litestream's container set-up and its interaction with the backend's own checkpointing.
21. RBI's "Payment Systems – Operational Governance" Directions 2026 (PDF behind human verification): whether they replace the 2018 storage circular. Whether the chosen gateway's merchant agreement restricts where the merchant keeps transaction data.
22. DPDP: the list of restricted countries, if any, and the text of the Rules' cross-border rule.
23. The price of a domain name, of an S3 bucket in Mumbai, and of EC2 in Hyderabad (not researched).

---

## 14. Set-up steps for the recommended options

Common to all three:
- The backend reads its settings from `SOUNDBOX_*` environment variables (`backend/src/soundbox/config.py`): `SOUNDBOX_ENV=production`, `SOUNDBOX_MASTER_KEY` (64 hex characters, from `soundboxctl master-key`), `SOUNDBOX_DB_PATH`, `SOUNDBOX_HOST=0.0.0.0`, `SOUNDBOX_PORT`, `SOUNDBOX_PUBLIC_URL` (the public `https://` address, used for the webhook URL), `SOUNDBOX_GATEWAYS`, `SOUNDBOX_FORWARDED_ALLOW_IPS`, plus each gateway adapter's own secrets.
- Behind any proxy, `SOUNDBOX_FORWARDED_ALLOW_IPS` must name the proxy, or the per-address rate limits will see every device as one address.
- `SOUNDBOX_DB_PATH` must point inside the mounted volume, in its own directory.
- The backend has no Dockerfile or health endpoint in the repository yet. `/healthz` below is a placeholder for whatever path it exposes.
- Never put a secret in a file that is committed. Each host has a secret store; use it.
- After the first deploy: connect the device simulator, create a sale, pay it with the mock gateway, restart the service, and check the sale is still there. That one test proves the disk, the WebSocket and the webhook path.

### 14.1 Fly.io (recommendation a)

1. Create a Fly.io account and add a card (needed for Machines that run longer than 5 minutes). Install `flyctl` and run `fly auth login`. These are the owner's steps.
2. In `backend/`, run `fly launch --no-deploy`, choose region `sin`, then edit the generated `fly.toml`. A sketch, to be checked against https://docs.fly.io/reference/configuration:

   ```toml
   app = "<app-name>"
   primary_region = "sin"
   kill_signal = "SIGTERM"
   kill_timeout = 30

   [deploy]
     strategy = "rolling"

   [env]
     SOUNDBOX_ENV = "production"
     SOUNDBOX_HOST = "0.0.0.0"
     SOUNDBOX_PORT = "8000"
     SOUNDBOX_DB_PATH = "/data/soundbox/soundbox.db"
     SOUNDBOX_PUBLIC_URL = "https://<app-name>.fly.dev"

   [http_service]
     internal_port = 8000
     force_https = true
     auto_stop_machines = "off"
     auto_start_machines = true
     min_machines_running = 1

   [mounts]
     source = "soundbox_data"
     destination = "/data"
     initial_size = "1gb"
     snapshot_retention = 14

   [[vm]]
     size = "shared-cpu-1x"
     memory = "256mb"
   ```

3. Secrets: `fly secrets set SOUNDBOX_MASTER_KEY=... <gateway secrets>`.
4. Deploy one Machine: `fly deploy --ha=false`. Confirm with `fly status` that there is exactly one Machine and with `fly volumes list` that there is one volume.
5. Add an HTTP health check on the backend's health path in `fly.toml`.
6. Custom domain (optional): `fly certs add api.example.in`, then the DNS records it prints.
7. Backups: keep the daily snapshots, and add Litestream or a daily `.backup` upload (section 7).
8. Watch the Billing page: staying under $5 keeps the month free; going over bills the whole month.

### 14.2 AWS Lightsail in Mumbai with Caddy (recommendation b)

1. The owner creates or uses an AWS account (card on file; GST invoice from AWS India), opens Lightsail, selects **Mumbai (ap-south-1)**, and creates a Linux instance on the $7 (1 GB) or $5 (512 MB) plan with a public IPv4.
2. Create a static IP and attach it (free while attached). Open only ports 22, 80 and 443 in the Lightsail firewall; restrict 22 to the owner's address if it is fixed.
3. Point a domain's A record at the static IP, for example `api.example.in`. Do not put Cloudflare's proxy in front; it would add an edge and a different certificate issuer.
4. On the server: SSH keys only, automatic security updates, Docker and the Compose plugin.
5. Two containers on one Docker network. Caddyfile sketch:

   ```
   api.example.in {
       reverse_proxy backend:8000 {
           stream_close_delay 5m
       }
   }
   ```

   - Caddy needs a persistent volume for its certificates and keys.
   - The backend container mounts a host directory, for example `/srv/soundbox/data`, at `/data`, and gets its secrets from an env file that only root can read and that is not in the repository.
   - `SOUNDBOX_FORWARDED_ALLOW_IPS` is set to the Caddy container's address or the Docker network range.
   - `SOUNDBOX_PUBLIC_URL=https://api.example.in`.
6. Decide the issuer: leave Caddy's default (Let's Encrypt with ZeroSSL fallback) and give the device the wider root bundle, or restrict Caddy to Let's Encrypt and give the device ISRG Root X1 and X2 (section 4.3).
7. Backups: enable Lightsail automatic snapshots ($0.05 per GB-month), and run Litestream or a daily `.backup` upload to a bucket (section 7).
8. Monitoring: an outside uptime check on the health path, and an alert on disk space. Without this, nobody knows the backend is down until a shopkeeper says so.
9. Deploys: pull the new image and restart the backend container. Devices reconnect in seconds (protocol section 7); the gateway retries its notifications.

### 14.3 Render in Singapore (recommendation c, first demo)

No `render` command that changes anything was run for this research. `render --version` reported v2.25.0.

1. The owner signs in: `render login` (opens the browser), then `render workspace set`. A card must be on file for a paid instance and a disk.
2. Add a `Dockerfile` for the backend, and a `render.yaml` at the repository root. Sketch, with field names and values from https://render.com/docs/blueprint-spec:

   ```yaml
   services:
     - type: web
       name: soundbox-backend
       runtime: docker
       dockerfilePath: ./backend/Dockerfile
       dockerContext: ./backend
       plan: 0.5c-512mb
       region: singapore
       numInstances: 1
       healthCheckPath: /healthz
       maxShutdownDelaySeconds: 30
       autoDeployTrigger: "off"
       disk:
         name: soundbox-data
         mountPath: /var/lib/soundbox
         sizeGB: 1
       envVars:
         - key: SOUNDBOX_ENV
           value: production
         - key: SOUNDBOX_HOST
           value: 0.0.0.0
         - key: SOUNDBOX_DB_PATH
           value: /var/lib/soundbox/db/soundbox.db
         - key: SOUNDBOX_PUBLIC_URL
           value: https://soundbox-backend.onrender.com
         - key: SOUNDBOX_GATEWAYS
           value: mock
         - key: SOUNDBOX_MASTER_KEY
           sync: false
   ```

   - `plan: 0.5c-512mb` is the new name of the smallest paid instance; the blueprint reference no longer lists `starter`.
   - `region` cannot be changed after creation. `sizeGB` can grow but not shrink (default 10, so set it).
   - `sync: false` makes the Dashboard ask for the value once, when the Blueprint is first created; it is never stored in the repository.
   - `numInstances: 1` is the default, written out so nobody changes it; a service with a disk cannot be scaled anyway.
   - `autoDeployTrigger: "off"` so that a push does not restart the backend during a demo.
   - To deploy a pre-built image instead: `runtime: image` with `image: { url: ... }`.
   - Render sets the listening port through its own `PORT` variable for web services; how the backend's `SOUNDBOX_PORT` should follow it was not checked.
3. Validate without changing anything: `render blueprints validate ./render.yaml`.
4. Create the service from the Blueprint in the Render Dashboard (New → Blueprint, pick the repository). The CLI documentation describes no command that applies a Blueprint, and the installed CLI's `render services create` has no disk option, so the Dashboard is the way to get the disk. https://render.com/docs/cli
5. Enter `SOUNDBOX_MASTER_KEY` and any gateway secrets when the Dashboard asks.
6. Later deploys: `render deploys create <service-id> --wait`. Logs: `render logs`. Shell: `render ssh <service-id>`.
7. The webhook URL for the gateway is `https://<name>.onrender.com/gw/<adapter>/webhook`.
8. Give the simulator or device the Google Trust Services roots (section 4.3).
9. When the demo is over, delete the service and its disk in the Dashboard so billing stops. Copy the database out first if it matters; the disk's snapshots go with it.

---

## 15. Sources

Provider pricing and documentation (all read 25 Dec 2026):
- Render: https://render.com/pricing · https://render.com/docs/free · https://render.com/docs/disks · https://render.com/docs/deploys · https://render.com/docs/websocket · https://render.com/docs/regions · https://render.com/docs/tls · https://render.com/docs/custom-domains · https://render.com/docs/health-checks · https://render.com/docs/blueprint-spec · https://render.com/docs/cli
- Fly.io: https://docs.fly.io/about/pricing · https://fly.io/pricing.md · https://docs.fly.io/about/free-plan · https://docs.fly.io/reference/regions · https://fly.io/changelog/2027-region-consolidation/ · https://fly.io/blog/the-region-consolidation-project/ · https://docs.fly.io/volumes/overview · https://docs.fly.io/volumes/snapshots · https://docs.fly.io/launch/autostop-autostart · https://docs.fly.io/reference/fly-proxy-autostop-autostart · https://docs.fly.io/reference/configuration · https://docs.fly.io/networking/custom-domain
- Railway: https://railway.com/pricing · https://docs.railway.com/pricing/plans · https://docs.railway.com/pricing/free-plan · https://docs.railway.com/volumes/reference · https://docs.railway.com/volumes/backups · https://docs.railway.com/deployments/serverless · https://docs.railway.com/deployments/regions · https://docs.railway.com/deployments/healthchecks · https://docs.railway.com/networking/public-networking/specs-and-limits
- Koyeb: https://www.koyeb.com/pricing · https://www.koyeb.com/docs/reference/instances · https://www.koyeb.com/docs/reference/volumes · https://www.koyeb.com/docs/reference/regions · https://www.koyeb.com/docs/run-and-scale/scale-to-zero · https://www.koyeb.com/blog/koyeb-is-joining-mistral-ai-to-build-the-future-of-ai-infrastructure
- Google Cloud Run: https://cloud.google.com/run/pricing · https://docs.cloud.google.com/run/docs/triggering/websockets · https://docs.cloud.google.com/run/docs/container-contract · https://docs.cloud.google.com/run/docs/configuring/services/cloud-storage-volume-mounts · https://docs.cloud.google.com/run/docs/configuring/services/nfs-volume-mounts · https://docs.cloud.google.com/run/docs/configuring/min-instances · https://docs.cloud.google.com/run/docs/configuring/billing-settings
- Hetzner: https://www.hetzner.com/cloud/regular-performance · https://www.hetzner.com/cloud/cost-optimized · https://docs.hetzner.com/cloud/servers/overview · https://docs.hetzner.com/cloud/servers/backups-snapshots/overview
- DigitalOcean: https://www.digitalocean.com/pricing/droplets · https://docs.digitalocean.com/platform/regional-availability/ · https://docs.digitalocean.com/platform/billing/taxes/
- AWS: https://aws.amazon.com/lightsail/pricing/ · https://docs.aws.amazon.com/lightsail/latest/userguide/amazon-lightsail-frequently-asked-questions-faq-billing-and-account-management.html · https://docs.aws.amazon.com/lightsail/latest/userguide/understanding-regions-and-availability-zones-in-amazon-lightsail.html · https://aws.amazon.com/tax-help/india/
- Oracle: https://docs.oracle.com/en-us/iaas/Content/FreeTier/freetier_topic-Always_Free_Resources.htm · https://docs.oracle.com/en-us/iaas/Content/General/Concepts/regions.htm
- India-based: https://www.hostinger.com/in/vps-hosting · https://www.milesweb.in/hosting/vps-hosting · https://www.e2enetworks.com/pricing
- Caddy: https://caddyserver.com/docs/automatic-https · https://caddyserver.com/docs/caddyfile/directives/reverse_proxy
- Cloudflare: https://developers.cloudflare.com/network/websockets/ · https://developers.cloudflare.com/fundamentals/reference/connection-limits/ · https://developers.cloudflare.com/r2/pricing/
- Backblaze: https://www.backblaze.com/cloud-storage/pricing

Certificates and devices:
- https://letsencrypt.org/certificates/ · https://letsencrypt.org/2025/11/24/gen-y-hierarchy · https://letsencrypt.org/2024/12/05/ending-ocsp · https://letsencrypt.org/2025/12/02/from-90-to-45
- https://pki.goog/faq/ · https://pki.goog/repository/
- https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/protocols/esp_crt_bundle.html

SQLite and backups:
- https://www.sqlite.org/wal.html · https://www.sqlite.org/useovernet.html · https://www.sqlite.org/backup.html · https://litestream.io/how-it-works/ · https://litestream.io/

Regulation:
- https://www.rbi.org.in/Scripts/NotificationUser.aspx?Id=11244&Mode=0 · https://www.rbi.org.in/Scripts/FAQView.aspx?Id=130 · https://rbi.org.in/scripts/BS_ViewMasDirections.aspx?id=13806 · https://rbi.org.in/scripts/BS_ViewMasDirections.aspx?id=13807 · https://rbi.org.in/scripts/BS_ViewMasDirections.aspx?id=13808
- https://www.meity.gov.in/static/uploads/2024/06/2bf1f0e9f04e6fb4f8fef35e82c42aa5.pdf · https://static.pib.gov.in/WriteReadData/specificdocs/documents/2025/nov/doc20251117695301.pdf

Secondary and anecdotal (marked as such where used):
- https://wondernetwork.com/pings/Mumbai · https://infoq.com/news/2026/07/oracle-cloud-free-tier-limits/ · https://community.fly.io/t/does-the-tls-handler-close-idle-tcp-connections-after-60s/2373 · https://community.fly.io/t/region-bom-not-operational/27588 · https://www.whtop.com/plans/utho.com/151195 · the three Oracle forum threads in section 6.6

Exchange rates:
- https://www.rbi.org.in/ (FBIL reference rates, 24 Dec 2026, 1.00 pm) · https://www.ecb.europa.eu/stats/eurofxref/eurofxref-daily.xml

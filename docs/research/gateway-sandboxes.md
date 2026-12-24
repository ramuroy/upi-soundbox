# Gateway sandboxes for upi-soundbox

Research date: 2026-12-25 (IST). Method: gateway documentation read with curl, public GitHub code and notes read with `gh`, and sandbox API calls made with curl where the provider itself publishes shared test credentials. No browser, no sign-ups, no logins, no forms, no e-mails.

The question (decision UP-012 in [`../decisions.md`](../decisions.md)): which gateway **sandbox** gives all three of these **without merchant KYC**?

1. A per-sale, fixed-amount, expiring UPI QR as a raw `upi://pay?...` string (a decodable PNG is the weaker fallback).
2. A way to simulate the customer's payment.
3. A signed payment notification (HMAC or asymmetric signature over the raw body).

Notes on sources:
- **First-hand** means a call we made ourselves today, with the transcript saved in [`evidence/gateway-sandboxes/`](evidence/gateway-sandboxes/). Each transcript has the date, URL, exact command and the verbatim response.
- **Third-party first-hand** means another developer's dated notes or code on GitHub, quoted with a permalink.
- **Docs** means the provider's documentation says so and nobody we can cite has run it.
- Anything not confirmed first-hand by us is marked **UNVERIFIED** where it matters.
- Credentials used, redactions and clean-up are listed in section 12.
- This file adds to [`payment-gateways.md`](payment-gateways.md) (2 October 2026). Where the two differ, this one is newer; section 10 lists what the older file now has wrong.

---

## 1. Short answer

**No gateway is proven to give all three needs exactly as UP-012 words them.** One comes close and is proven; two more claim all three on paper and need the owner's keys to check.

- **Cashfree Payment Gateway sandbox is the only one where the whole loop ran first-hand today.**
  - A ₹1.00 order, a per-sale QR, a simulated payment and a signed webhook, start to finish in about 12 seconds. The HMAC verified on all 6 webhooks received.
  - It ran with shared test keys that Cashfree ships in its own sample app, so with no sign-up at all.
  - The catch on need 1: the QR arrives as a base64 PNG, and **in sandbox it decodes to a 249-byte `https://` simulator link, not a `upi://` string.** The same text is also returned as plain text by `channel: link`.
  - 249 bytes is more than the 192 bytes the display was sized for (UP-014). See section 9.
- **Razorpay now documents a server-to-server test mode** that returns the raw `upi://` link (114 bytes in the sample), decides the outcome by the amount, and sends HMAC-signed webhooks. Docs only. One call with the owner's existing `rzp_test_` keys would settle whether the account is allowed to use it.
- **Setu's "UPI Setu" (UMAP)** documents a raw `intentLink` (136 bytes in the sample), a mock-payment API and an HMAC webhook. Docs only. Its docs disagree with each other on whether sandbox keys are self-serve.

Everything else fails a need or needs sales, KYC or an account manager before any sandbox key exists (sections 6 and 7).

**Recommendation:** build on the Cashfree sandbox now, behind the adapter interface of UP-025. In parallel the owner runs the one Razorpay test call (section 8). If it returns a `link`, Razorpay test mode becomes the better fit for the raw-string need and the two adapters are kept side by side.

---

## 2. Comparison table

"Sandbox without KYC" means: can a key be obtained and used before any business verification.

| Gateway / product | Sandbox key without KYC | Need 1: per-sale QR as raw string | Need 2: simulated payment | Need 3: signed webhook | Evidence level | Verdict |
|---|---|---|---|---|---|---|
| **Cashfree** PG (Order Pay, `qrcode`) | Yes. Shared sample-app keys work with no sign-up ([sample app][cf-sample]); own test keys "before activation" ([docs][cf-auth]) | **Partly.** Base64 PNG; in sandbox it decodes to an `https://` simulator link of 249 bytes. Same text via `channel: link`. Production content UNVERIFIED | **Yes.** `POST /pg/simulate`, or the simulator page the QR opens | **Yes.** HMAC-SHA256 of timestamp + raw body, base64 | **First-hand**, transcripts cashfree-01 to 48 | **First choice** |
| **Razorpay** S2S test mode (`/v1/payments/create/upi`) | Test keys from a dashboard account, no KYC (older note). Whether S2S is open on a fresh account: UNVERIFIED | Yes on paper: `link`, raw `upi://`, 114 bytes in the sample ([docs][rzp-s2s-qr]) | Yes on paper: the amount decides; payment completes at create time ([docs][rzp-test-qr]) | Yes: HMAC-SHA256 hex of raw body ([docs][rzp-wh]) | Docs only. Older third-party first-hand says S2S was closed ([PayBound][paybound]) | **Fallback, one call decides** |
| **Setu** UPI Setu (UMAP) DQR | UNVERIFIED. Docs conflict: "sign up free" vs "contact umap@setu.co" ([quickstart][setu-qs], [merchants][setu-qs-m]) | Yes on paper: `intentLink`, 136 bytes in the sample ([OpenAPI][setu-oas]) | Yes on paper: `POST /api/v1/merchants/pay` "Mock a payment" ([OpenAPI][setu-oas]) | Yes on paper: `x-setu-signature`, HMAC-SHA256 base64 ([docs][setu-sig]) | Docs only. No user code found on GitHub | Second fallback |
| **Pine Labs Online** (Plural) | "UAT access is instant after signup" ([docs][pl-startup]) | Yes on paper: `challenge_url`, 113-123 bytes in samples ([docs][pl-upi]) | **Unclear.** "UPI on UAT processes real transactions — use ₹1 amounts" ([docs][pl-startup]) | Yes on paper: HMAC-SHA256 over `id.timestamp.body` ([docs][pl-sig]) | Docs only | Not chosen: no clear simulation |
| **PhonePe** Offline DQR | **No.** UAT keys "are created and shared by the PhonePe integration team" ([docs][pp-guide]) | `qrString` on paper | Simulator Android app | Salted SHA-256 `X-VERIFY`, not HMAC | **First-hand: every UAT call with the doc-sample keys returned HTTP 500** | Fails "no KYC" |
| **PhonePe** PG v2 | Dashboard test mode after sign-up; UNVERIFIED | `qrData` under `UPI_QR`, documented for partners; UAT QR opens a link | Yes on paper (choose Success/Failure on the link) | HMAC option now exists | Docs only | Not chosen |
| **PayU** DBQR | Test key after account sign-up; DBQR flag from an account manager ([docs][payu-dbqr]) | `qrString`, production URL only | "may show failures" in test | Reverse SHA-512 hash, not HMAC | Docs only | Fails needs 2 and 3 |
| **Decentro** | No: keys after onboarding by their team ([docs][dec-cred]) | Image link | — | Shared header token + IP allow-list | Docs only | Fails |
| **Paytm** Dynamic QR | Staging MID could not be created (third-party, Oct 2026); Dynamic QR "only … select enterprise customers" | `qrData` on Paytm-issued keys only | Paytm's own scanner app | Checksum (AES + SHA-256), not HMAC over raw body | Docs + third-party | Fails |
| **Easebuzz** | No: test key and salt are e-mailed after onboarding | `qr_link` on paper | None documented for QR | SHA-512 reverse hash | Docs only | Fails |
| **Zaakpay** | Yes: shared staging keys in its docs | PNG only; decodes to a real 95-byte `upi://` string | **None found** | HMAC documented, URL set by their team | First-hand (QR and status only) | Fails need 2 |
| **Zoho Payments** | Sandbox with a Zoho account; UNVERIFIED | **No** API returns a QR string | By amount | HMAC with timestamp | Docs only | Fails need 1 |
| About 70 others (banks, orchestrators, global PSPs, fintech infra) | — | — | — | — | Mixed | None passes; section 7 |

---

## 3. Cashfree Payment Gateway sandbox (first choice)

### 3.1 Getting a sandbox key

- **No sign-up was needed for the tests in this file.** Cashfree's own sample app ships a working test App ID and Secret as default text. Section 12 says exactly where.
- **The owner should still make his own sandbox account** before relying on it:
  - The shared keys can be withdrawn at any time, and everyone who finds them shares one account and one rate limit.
  - The webhook secret is the client secret. With shared keys that secret is public, so anyone could forge a sandbox webhook.
- **What sign-up asks for** (docs, not done by us): business e-mail and password, or "Sign up with Google"; then mobile number and OTP. After that the dashboard asks for brand name, category and annual turnover, and for a website or app URL when "Collect Payments" is chosen. https://www.cashfree.com/docs/help/account/account-activation.md
- **KYC is not needed for test keys.** "To generate production keys, your account is activated for the product. You can generate test keys before activation." and "In the Payment Gateway test environment, Cashfree generates your API keys automatically." https://www.cashfree.com/docs/api-reference/authentication.md
  - Whether the business-details pages can be skipped before the test dashboard opens is **UNVERIFIED** (needs a person).
  - Third-party note (2026): "Sandbox/test mode is free. No KYC … Click **Switch to Test** in the dashboard". https://github.com/MSR-3117/SarvamxCashfree/blob/a9910821a2107891f286b64539ef7ccdee6891cd/docs/CASHFREE_REFERENCE.md
- **Risk: the S2S flag.** Cashfree's docs say the QR channel needs "server-to-server (S2S) payments to be enabled for your account". https://www.cashfree.com/docs/payments/manage/payment-methods/upi-qr-codes.md
  - On the shared test account the call worked with no request to anyone (first-hand).
  - Whether a brand-new sandbox account is refused with `s2s_enabled_not_approved` is **UNVERIFIED**.
  - For it working: a developer's own sandbox keys returned the QR on 31 Aug 2026 ("`channel: "qrcode"` → returns `data.payload.qrcode` as a `data:image/png;base64,...` string"). https://github.com/shantanu-sundar/GFF2026/blob/27c833c1fdca5c6770f3e9e66060de9565459edb/docs/SANDBOX-FINDINGS.md
  - Against it: a developer hit `s2s_enabled_not_approved` on `POST /pg/orders/sessions` (29 Aug 2026; the comment says "confirmed live", so probably production). https://github.com/tilakshet/exchlotus.com/blob/9d15092d196d585e93d04eba988be7d590dd23f7/backend/src/modules/payments/gateway/cashfree-gateway.client.ts
  - If a fresh account is refused, the shared sample-app keys still work for development.

### 3.2 What was tested, and the result of each check

All calls: host `https://sandbox.cashfree.com/pg`, header `x-api-version: 2025-01-01`, 24 Dec 2026 23:00-23:30 UTC. File names are short for `evidence/gateway-sandboxes/cashfree-NN-*-2026-12-25.*`.

| # | Check | Result | Transcript |
|---|---|---|---|
| 1 | Create a ₹1.00 order | HTTP 200, `order_status: ACTIVE`, `payment_session_id` returned. ₹1.00 is accepted | 01, 03 |
| 2 | Order Pay with `upi.channel: qrcode` | HTTP 200, `cf_payment_id` and a base64 PNG (128×128 px) | 02, 04 |
| 3 | Decode the PNG | QR, error-correction level M, **249 bytes**, an `https://payments-test.cashfree.com/pgbillpayuiapi/simulator/...` link. **Not `upi://`** | 38 |
| 4 | Order Pay with `upi.channel: link` | Same 249-byte link as plain text in `data.payload.default` (also `bhim`, `gpay`, `paytm`, `phonepe`), plus a 230-byte `web` link | 23 |
| 5 | Simulate SUCCESS | HTTP 200 with a `simulation_id` | 05 |
| 6 | Webhook arrives | About 2 s later, from 52.66.25.127 (Cashfree's documented sandbox IP), `type: PAYMENT_SUCCESS_WEBHOOK` | 06, 32 |
| 7 | Verify the signature | **Matches on 6 of 6 webhooks** using the documented recipe | 06 |
| 8 | Status APIs agree | Order `PAID`; payment `SUCCESS`, `is_captured: true`, `bank_reference` set | 07, 08 |
| 9 | Duplicates | Each success arrived **twice**, as `x-webhook-version` 2026-01-01 and 2025-01-01, with different `x-idempotency-key` and the same `cf_payment_id`. USER_DROPPED and FAILED arrived once, version 2023-08-01 | 32 |
| 10 | Cancel while a QR is pending, then pay | `PATCH` gives `TERMINATION_REQUESTED`. A later simulated SUCCESS is accepted: order becomes `PAID` and a signed success webhook is sent. **A payment that lands after a cancel wins** | 09-17 |
| 11 | Cancel with no pending attempt | `TERMINATION_REQUESTED`, then `TERMINATED` within 20 s. New attempts get 400 `order_inactive` | 42-46 |
| 12 | Attempt expiry of 6 minutes | **Refused:** 400 `transaction_expiry_time_invalid`, "must be between 1 minute and 3 minutes from now" (API versions 2025-01-01 and 2026-01-01) | 19, 21 |
| 13 | Attempt expiry of 150 s | Accepted. `PENDING`, then `USER_DROPPED`; signed `PAYMENT_USER_DROPPED_WEBHOOK` arrived 26 s **before** the requested time | 22, 24, 25, 29 |
| 14 | Pay after the attempt expired | **Refused:** 400 "Transaction status cannot be changed from USER_DROPPED to SUCCESS". The order stays `ACTIVE` | 26-28 |
| 15 | No attempt expiry sent | The attempt became `USER_DROPPED` about 10 minutes after creation (one `qrcode` attempt: 10 min 9 s; one `link` attempt: 10 min 4 s) | 41 |
| 16 | Order expiry of 2 or 5 minutes | **Refused:** 400 "Expiry time should be more than 15 min and less than 30 days". 16 minutes is accepted | 39, 40, 03 |
| 17 | Second QR on the same order after the first expired | HTTP 200, new `cf_payment_id` | 30 |
| 18 | Simulate FAILED | Needs `payment_error_code` from a fixed list. `INSUFFICIENT_FUND` worked and sent a signed `PAYMENT_FAILED_WEBHOOK`. `DEBIT_FAILED` answered HTTP 500 and left the payment `PENDING` | 31, 33-37 |
| 19 | New attempt on a paid order | Refused: 400 `order_inactive` | 47 |
| 20 | Rate limit header | `x-ratelimit-limit: 8000`, `x-ratelimit-type: app_id` | 03 |

Not tested: a real phone scanning the code and pressing Submit on the simulator page (that page is a form; submitting forms was out of scope). The page itself loads and reads "This is a Payment Gateway simulating service and no actual debit occurs", with OTP `111000` and a Simulation Status choice.

### 3.3 Adapter reference

Everything here is first-hand unless it says "docs".

**Hosts.** Sandbox `https://sandbox.cashfree.com/pg`. Production `https://api.cashfree.com/pg`. https://www.cashfree.com/docs/api-reference/authentication.md

**Headers on every keyed call:**

```
Content-Type: application/json
x-api-version: 2025-01-01
x-client-id: <App ID>
x-client-secret: <Secret Key>
```

**Step 1. Create Order: `POST /orders`**

```json
{
  "order_id": "upsb_20261224230158_wh",
  "order_amount": 1.00,
  "order_currency": "INR",
  "customer_details": {"customer_id": "cust_test_001", "customer_phone": "9999999999"},
  "order_meta": {"notify_url": "https://<our backend>/webhooks/cashfree"},
  "order_expiry_time": "2026-12-24T23:17:58Z",
  "order_note": "sandbox test"
}
```

- `order_id` is our reference. It comes back in every webhook and status reply. Docs: 3 to 45 characters; letters, digits, `_` and `-` only; unique per request. https://www.cashfree.com/docs/api-reference/payments/latest/orders/create-order.md
- `order_amount` is in **rupees**, up to two decimals, minimum 1. ₹1.00 was accepted.
- `customer_details.customer_id` (docs: 3 to 50 characters) and `customer_phone` (10 digits) are required. One fixed dummy customer was accepted in sandbox, so the device never needs to ask the payer for anything.
- `order_meta.notify_url` sets the webhook address for this one order. No dashboard step was needed. Docs: it "should be an https URL. Maximum length: 250."
- `order_expiry_time` is ISO 8601. Allowed: more than 15 minutes, less than 30 days. Default was 30 days.
- Reply (HTTP 200), the fields we use: `cf_order_id`, `order_id`, `order_status: "ACTIVE"`, `order_expiry_time`, `payment_session_id`.

**Step 2. Order Pay: `POST /orders/sessions`**

No client id or secret; the `payment_session_id` authenticates it.

```json
{
  "payment_session_id": "session_...payment",
  "payment_method": {"upi": {"channel": "qrcode"}},
  "transaction_expiry_time": "2026-12-24T23:07:06Z"
}
```

- `transaction_expiry_time` is optional and sits at the top level. The sandbox allows only **1 to 3 minutes from now**. Without it the attempt lasts about 10 minutes.
- Reply (HTTP 200):

```json
{"action":"custom","cf_payment_id":"1489761950920808960","channel":"qrcode",
 "data":{"url":null,"payload":{"qrcode":"data:image/png;base64,iVBORw0KGgo..."}}}
```

- With `"channel": "link"` the reply carries text instead: `data.payload.default`, `bhim`, `gpay`, `paytm`, `phonepe` and `web`.
- **What the sandbox QR holds** (decoded, 249 bytes):

```
https://payments-test.cashfree.com/pgbillpayuiapi/simulator/1489761950920808960?txnId=1489761950920808960&amount=1.00&pa=cashfree@testbank&pn=Cashfree&tr=1489761950920808960&am=1.00&cu=INR&mode=00&purpose=00&mc=5732&tn=Cashfree%20Simulator%20Payment
```

- Cashfree confirms this is by design: "In the sandbox environment, scanning a generated QR code with a UPI app opens a Cashfree simulator page instead of a payment screen." https://www.cashfree.com/docs/help/softpos/softpos.md
- **Production QR content is UNVERIFIED.** Docs say it "encodes your UPI ID, the exact amount, and a unique reference for the order", so a `upi://pay` string is expected, but its length and parameters are unknown. https://www.cashfree.com/docs/payments/manage/payment-methods/upi-qr-codes.md
- To get the string for the device, the backend either decodes the PNG (zxing-cpp did it) or, in sandbox, asks for `channel: link`. In production the `link` values are app intent links and must not be drawn as a QR (see `payment-gateways.md` section 5).

**Step 3. Simulate (sandbox only): `POST /simulate`** (keyed)

```json
{"entity":"PAYMENTS","entity_id":"<cf_payment_id>","entity_simulation":{"payment_status":"SUCCESS"}}
```

- `payment_status`: `SUCCESS`, `FAILED`, `PENDING`, `USER_DROPPED` (docs). https://www.cashfree.com/docs/api-reference/payments/latest/simulation/simulate-payment.md
- For `FAILED`, `payment_error_code` is required. Accepted codes, from the sandbox's own error message: `ISSUER_NOT_AVAILABLE`, `DECLINED_BY_ISSUER_BANK`, `INCORRECT_PID`, `DEBIT_FAILED`, `FAILED`, `TRANSACTION_NOT_AUTHORIZED`, `INCORRECT_PIN`, `COLLECT_EXPIRED`, `TRANSACTION_DECLINED_BY_CUSTOMER`, `INSUFFICIENT_FUND`.
- Reply (HTTP 200): `{"simulation_id":"sim_...","entity":"PAYMENTS","entity_id":"...","entity_simulation":{"payment_status":"SUCCESS","payment_error_code":""}}`
- A final state cannot be changed (400 `transaction_status_invalid`).

**Step 4. Webhook**

- `POST` to the order's `notify_url`, `Content-Type: application/json`.
- Headers: `x-webhook-signature`, `x-webhook-timestamp` (milliseconds since epoch), `x-webhook-version`, `x-webhook-attempt`, `x-idempotency-key`.
- **Signature recipe (verified 6 of 6):**

```
expected = base64( HMAC-SHA256( key = client secret,
                                message = x-webhook-timestamp + raw request body ) )
```

- The timestamp string and the body are joined with nothing between them. Use the body bytes exactly as received; do not parse and re-serialise. https://www.cashfree.com/docs/api-reference/payments/latest/webhooks/signature-verification.md
- Replay protection: reject a timestamp older than 5 minutes (docs), and de-duplicate on `data.payment.cf_payment_id` plus `type`. https://www.cashfree.com/docs/api-reference/webhooks/reliability-and-operations.md
- Retries (docs): 3 by default, at 2, 10 and 30 minutes; configurable. Sandbox source IPs 52.66.25.127 and 15.206.45.168. Same URL.
- Event types seen: `PAYMENT_SUCCESS_WEBHOOK`, `PAYMENT_FAILED_WEBHOOK`, `PAYMENT_USER_DROPPED_WEBHOOK`.
- Body of a real success webhook (1,157 bytes, trimmed here):

```json
{"data":{
  "order":{"order_id":"upsb_20261224230158_wh","order_amount":1.00,"order_currency":"INR","order_tags":null},
  "payment":{"cf_payment_id":"1489761950920808960","payment_status":"SUCCESS","payment_amount":1.00,
    "payment_currency":"INR","payment_message":"Simulated response message",
    "payment_time":"2026-12-25T04:32:08+05:30","bank_reference":"1234567890","auth_id":null,
    "payment_method":{"upi":{"channel":"qrcode","upi_id":null}},"payment_group":"upi"},
  "customer_details":{"customer_id":"cust_test_001","customer_phone":"9999999999"},
  "payment_gateway_details":{"gateway_name":"CASHFREE"},"terminal_details":null},
 "event_time":"2026-12-25T04:32:10+05:30","type":"PAYMENT_SUCCESS_WEBHOOK"}
```

- A failed payment adds `data.error_details` (`error_code`, `error_description`, `error_reason`, `error_source`).
- Confirm a sale only when all of these hold: signature valid, `type` is `PAYMENT_SUCCESS_WEBHOOK`, `payment_status` is `SUCCESS`, `order_id` is ours, and `payment_amount` and `payment_currency` equal what we asked for. Cashfree's own advice is to treat only `SUCCESS` as final. https://www.cashfree.com/docs/api-reference/payments/latest/webhooks/idempotency.md
- The dashboard can also register account-wide webhook URLs (Developers → Add Webhook Endpoint; sandbox accepts `http://` too). Docs, not tested. https://www.cashfree.com/docs/api-reference/payments/latest/webhooks/configure.md

**Step 5. Status queries** (keyed; for recovery when a webhook is missed)

- `GET /orders/{order_id}` → `order_status`: `ACTIVE`, `PAID`, `TERMINATION_REQUESTED`, `TERMINATED`.
- `GET /orders/{order_id}/payments` → array, newest first, each with `cf_payment_id`, `payment_status` (`NOT_ATTEMPTED`, `PENDING`, `SUCCESS`, `FAILED`, `USER_DROPPED`), `payment_amount`, `is_captured`, `bank_reference`, `payment_time`, `payment_completion_time`, `error_details`.

**Step 6. Cancel: `PATCH /orders/{order_id}`** with `{"order_status":"TERMINATED"}`. https://www.cashfree.com/docs/api-reference/payments/latest/orders/terminate-order.md
- The reply says `TERMINATION_REQUESTED`. It becomes `TERMINATED` only when no attempt is pending.
- A pending attempt can still succeed afterwards. The backend must treat "paid after cancel" as a real payment and flag it (UP-021).

**Rate limits (docs).** Sandbox per IP: Create Order 30/min, Get Order 60, Get Payments 30, Order Pay 30. Production: 200, 400, 100, 100. https://www.cashfree.com/docs/api-reference/payments/rate-limits.md

### 3.4 Going live on Cashfree (not part of UP-012, but it shapes the adapter)

- **RBI:** Cashfree Payments India Pvt Ltd is on the RBI list with PA-O, PA-P and cross-border (19.12.2023). List fetched today; the page says "last updated Dec 24, 2026". https://rbi.org.in/Scripts/PublicationsView.aspx?id=12043
- **An individual can sign up** with PAN, Aadhaar and bank details, but activation needs "either a live website or an app published on the App Store or Play Store". https://www.cashfree.com/docs/help/onboarding-related/onboarding-faqs.md
- **The QR channel is gated in production.** The S2S flag for non-card modes needs "a GST return showing an annual turnover of more than Rs. 1 crore". https://www.cashfree.com/docs/api-reference/payments/latest/payments/order-pay.md
- **Cashfree's own way round it is Offline Payments (softPOS):** Create Terminal → Create Order with the terminal details → `POST /pg/terminal/transactions` with `payment_method: QR_CODE`. The reply has `qrcode` (base64 PNG) and `timeout`. https://www.cashfree.com/docs/help/softpos/softpos.md
  - It needs activation by an account manager, and each storefront needs address proof (rent agreement or municipality certificate) and a second mandatory document. https://www.cashfree.com/docs/payments/softpos/collection-point-setup.md
  - Not tested in sandbox: Create Terminal takes a phone number and e-mail, and we did not want the sandbox to contact anyone. **UNVERIFIED.**
- **Fees (docs):** no set-up fee or annual charge; UPI 1.95%, with a 0% "festive offer" for merchants who signed up on or after 21 July 2026, up to ₹20,00,000. https://www.cashfree.com/docs/help/account/pricing.md
- So Cashfree is the development sandbox and the sandbox-only demo (UP-012 option a). A live pilot at a real shop would go through softPOS or through another gateway's adapter.

---

## 4. Razorpay server-to-server test mode (fallback; docs only)

Read by a helper today; the pages are saved as `evidence/gateway-sandboxes/razorpay-doc-06` to `-10`. Nobody we can cite has run it. The companion test app was published on 10 Nov 2026, so this is probably newer than the 3 October finding in `payment-gateways.md` section 10. https://github.com/razorpay/razorpay-android-sample-app/releases/tag/upi-demo-1.0.0

**What the docs promise**

- "Test Mode for S2S currently supports **Cards**, **UPI Intent**, **UPI QR** and **UPI Collect**". https://razorpay.com/docs/payments/payment-gateway/s2s-integration/test-s2s.md
- "Keys that start with `rzp_test_` send all requests to test mode. You do not need to enable any separate flag." https://razorpay.com/docs/payments/payment-gateway/s2s-integration/test-s2s/one-time/upi-qr.md
- "UPI QR" here is not the QR Codes product: "you take the Intent `upi://` link and render it as a QR code". Same page.
- "The simulator approves or declines on its own. Nothing is scanned, and the outcome is decided by the amount you send". Same page.
- "the webhook is sent as soon as the create-payment request succeeds, almost instantly". Same page.

**The gate.** The UPI Intent API page lists a prerequisite: "Reach out to our Support Team to get this feature enabled for your account." https://razorpay.com/docs/payments/payment-gateway/s2s-integration/payment-methods/upi/intent.md
- Third-party first-hand, 31 Aug 2026, fresh test account: "QR codes and S2S payment creation both return "URL not found" on this account." That probe used `flow: collect`, and it is older than the simulator. https://github.com/Mukund934/PayBound/blob/b80149d39e803f1a2228e250155b263497ec2c45/IMPLEMENTATION_CONTRACT.md
- Whether a plain test account may call it today: **UNVERIFIED.** Section 8 has the one call that settles it.

**Adapter reference (docs)**

- Auth: HTTP Basic, `key_id:key_secret`. Host `https://api.razorpay.com`.
- `POST /v1/orders` with `{"amount": 100, "currency": "INR"}`. Amount in **paise**; minimum 100.
- `POST /v1/payments/create/upi`:

```json
{"amount":100,"currency":"INR","order_id":"order_...","email":"...","contact":"...",
 "method":"upi","ip":"...","referer":"...","user_agent":"...","description":"...",
 "upi":{"flow":"intent","expiry_time":5}}
```

- `upi.expiry_time` is in minutes: "The minimum value is `5` and the maximum is `5760` (96 hours). The default value is `10`." https://razorpay.com/docs/payments/payment-gateway/s2s-integration/payment-methods/upi/qr.md
- `description` is at most 50 characters and becomes `tn` in the link.
- Reply: `{"razorpay_payment_id":"pay_...","link":"upi://pay?pa=...&pn=...&tr=...&tn=...&am=...&cu=INR&mc=5411"}`. Doc samples are 90 and 114 bytes. "Encode the `link` exactly as you receive it."
- Simulation: `100` paise succeeds, and so does any amount not on the reserved list. Reserved amounts fail with a fixed error: 101/103 gateway error, 102/104 bank error, 105 timed out, 201 insufficient balance, 204 incorrect PIN, 302 cancelled, 304 declined. Full table in `razorpay-doc-07`.
- Webhook events: `payment.authorized`, `payment.captured`, `payment.failed`, `order.paid` (not `qr_code.credited`).
- Signature: header `X-Razorpay-Signature` = hex HMAC-SHA256 of the raw body, keyed with the webhook secret set in the dashboard. No timestamp; de-duplicate on header `x-razorpay-event-id`. https://razorpay.com/docs/webhooks/validate-test.md
- Retries: "exponential backoff policy for 24 hours". The webhook URL may not be on `ngrok.io`, `mockbin.org` or `localhost`.
- Status: `GET /v1/payments/:id`, `GET /v1/orders/:id/payments`.

**Limits for us**

- The payment completes when it is created, not when someone scans. A "show the QR, then the customer pays" demo cannot be shown in test mode; the adapter would have to hold the webhook result back itself.
- The shortest expiry is 5 minutes.
- Live use needs the Support request, as before.

---

## 5. Setu "UPI Setu" (UMAP) (second fallback; docs only)

- **Our old notes are out of date.** `https://docs.setu.co/payments/upi-deeplinks/quickstart` now redirects to `/payments/umap/overview`, and `triggers/funds/addCredit` appears nowhere in Setu's docs. The product is now "UPI Setu". https://docs.setu.co/payments/umap/overview
- **Sandbox access: UNVERIFIED, and the docs disagree.**
  - Quickstart: "A Setu account — sign up free", then "A `clientID` and `secret` from The Bridge → API credentials". https://docs.setu.co/payments/umap/quickstart
  - Merchant quickstart: "Contact Setu on umap@setu.co to get `client-id` and `secret`. These credentials are required to make API calls on sandbox or production." https://docs.setu.co/payments/umap/quickstart/merchants
  - Bridge sign-up asks for e-mail, password (10+ characters, mixed), confirm password, terms, then e-mail verification and a business name. Read from the page's own script at https://bridge.setu.co/signup. KYC is for going live. https://docs.setu.co/dev-tools/bridge/overview
  - The docs also disagree on the sandbox host: the quickstart names `uatapi.setu.co`, the OpenAPI file names `umap-uat-core.setu.co`.
- First-hand: without credentials `umap-uat-core.setu.co` answers 401 on every path, so nothing could be learned (transcripts setu-01, setu-02). GitHub code search found no user of `umap-uat-core.setu.co` or `merchants/dqr`.

**Adapter reference (from the published OpenAPI file)** https://docs.setu.co/api-specs/payments/umap.json

- Hosts: sandbox `https://umap-uat-core.setu.co`, production `https://umap.setu.co`.
- Token: `POST https://accountservice.setu.co/v1/users/login`, header `client: bridge`, body `{"clientID":"...","secret":"...","grant_type":"client_credentials"}`. The token lasts 300 s. Then `Authorization: Bearer <token>` and a `merchantId` header on every call.
- Create: `POST /api/v1/merchants/dqr` ("Create dynamic QR (single use)"):
  - `merchantVpa` (required), `amount` in **paise** (minimum 100), `expiryDate` (RFC 3339), `referenceId` (1 to 255 characters), `transactionNote`, `metadata`.
  - Reply 201: `id`, `intentLink`, `qrCode` (base64), `shortLink`, `refId`, `status` (`inactive`, `active`, `paid`, `closed`).
  - Sample `intentLink` (136 bytes): `upi://pay?pa=test-auto-pgruosncak@okokaxis&pn=merchant-4&am=100.00&tr=SU1240659756905923780&tn=sample%20single%20use%20qr&cu=INR&mc=1234`
  - Minimum and maximum expiry are not documented.
- Close: `PUT /api/v1/merchants/dqr/{id}/expire`. Read: `GET /api/v1/merchants/dqr/{id}`.
- Simulate: `POST /api/v1/merchants/pay` ("Mock a payment"): `refId`, `payerVpa`, `payeeVpa` required; optional `amount` (paise) and `payerRespCode` for a failure.
- Status: `GET /api/v1/merchants/payments/{id}`, and `.../payments/product-instances/{id}/last`.
- Webhook events: `payment.initiated`, `payment.pending`, `payment.success`, `payment.failed`. Order is not guaranteed; match on `txnId`. https://docs.setu.co/payments/umap/notifications/payments
  - Fields: `eventId`, `eventType`, `eventTs`, `id`, `status`, `merchantReferenceId` (our `referenceId`), `productInstanceId`, `productInstanceType: "pay_single"`, `txnId`, `refId`, `rrn`, `amount` (paise), `currency`, `customerVpa`, `merchantVpa`, `reason{...}`.
- Signature: header `x-setu-signature` = base64 HMAC-SHA256 of the payload string, keyed with a secret we choose (20 to 50 letters and digits, no symbols). https://docs.setu.co/payments/umap/notifications/verify-signature
  - No timestamp header is documented, so replay protection is `eventId` de-duplication only.
  - Retries: 3. https://docs.setu.co/payments/umap/notifications
- **Other limits:** Setu is not on the RBI list fetched today; `payment-gateways.md` records that it runs under Pine Labs' authorisation. Live onboarding is sales-led. Fees are not published.

---

## 6. Other named candidates

### 6.1 Pine Labs Online (Plural)

- Sign-up at `dashboardv2.pluralonline.com/signup` asks for full name, e-mail, phone number and password, then e-mail verification. https://www.pinelabs.com/docs/online-payments/dashboard/sign-up.md
- "UAT access is instant after signup. Production activation typically takes 1–2 business days after document verification." https://www.pinelabs.com/docs/online-payments/use-cases/accept-payments-startup.md
- UAT host `https://pluraluat.v2.pinepg.in`: token `POST /api/auth/v1/token`, order `POST /api/pay/v1/orders`, payment `POST /api/pay/v1/orders/{order_id}/payments` with `txn_mode: INTENT` and `upi_qr: true`. The reply has `challenge_url` (raw string) and `image_url`. Sample: `upi://pay?mode=04&pa=pinelabs.24092@hdfcbank&pn=Pine%20Test&mc=6012&cu=INR&am=1.00&tr=68706&tn=Payment%20for%20v1` (113 bytes). https://www.pinelabs.com/docs/online-payments/use-cases/accept-payments-upi.md
- **Why it is not chosen:** the only test advice for UPI is "UPI on UAT processes real transactions — use ₹1 amounts". That reads as real money on a real VPA, not a simulation. The CLI has `pinelabs trigger payment.success`, which sends a fixture event; whether it can be tied to our own order is UNVERIFIED. https://www.pinelabs.com/docs/online-payments/cli.md
- Webhook: headers `webhook-id`, `webhook-timestamp` (seconds), `webhook-signature`. Signature = base64 HMAC-SHA256 of `webhook_id + "." + webhook_timestamp + "." + body`, keyed with the base64-decoded client secret. https://www.pinelabs.com/docs/online-payments/developer-tools/webhooks/signature-verification.md
- Retries: immediately, 5 s, 5 min, 30 min, 2 h, 5 h, then twice after 10 h. A 2xx is expected within 5 s. https://www.pinelabs.com/docs/online-payments/developer-tools/webhooks/retry-policy.md
- RBI: Pine Labs Ltd, PA-O and PA-P (09.05.2025), list fetched today.
- All UNVERIFIED first-hand. Worth a look only if both Cashfree and Razorpay fall through.

### 6.2 PhonePe

- **Offline Dynamic QR: not self-serve.** The account manager raises the request, and "UAT credentials are created and shared by the PhonePe integration team; you can't generate them yourself". https://developer.phonepe.com/offline-integration/integration-guide
- The DQR Init page prints sample UAT merchant ids and salt keys in its code samples. **First-hand: every call with them returned HTTP 500 `INTERNAL_SERVER_ERROR`, and so did a control call with a deliberately wrong key.** The sample keys are not usable; the result cannot tell a dead sandbox from dead keys. Transcripts `phonepe-offline-*`.
- The doc's sample `qrString` is over 300 bytes. The callback uses a salted SHA-256 `X-VERIFY` header, not HMAC.
- **PG v2 (online):** sandbox host `https://api-preprod.phonepe.com/apis/pg-sandbox`, keys from the PhonePe Business dashboard in test mode. `POST /payments/v2/pay` with `paymentMode.type: UPI_QR` returns `intentUrl` and `qrData` (amount in paise, minimum 100; `expireAfter` 300 to 5,184,000 s), but it is documented only under partner integration. The UAT note says a scanned test QR shows "a link" where you choose the outcome, so the test QR is probably not a `upi://` string. The webhook now has an HMAC option. All **UNVERIFIED**; docs at https://developer.phonepe.com/payment-gateway

### 6.3 PayU, Decentro, Paytm, Easebuzz

- **PayU DBQR:** test key and salt need a merchant account; the `DBQR` flag comes from an account manager; only the production URL is listed; "may show failures" in test; the callback is a reverse SHA-512 hash. https://docs.payu.in/reference/dynamic-qr-generation-api.md
- **Decentro:** staging keys come after onboarding by their team; the QR is an image link; the callback is a shared header token with an IP allow-list. https://docs.decentro.tech/docs/testing-credentials.md
- **Paytm:** Dynamic QR "is only available to the select enterprise customers"; test credentials and the webhook URL are set up by Paytm. https://www.paytmpayments.com/docs/dynamic-qr-code-payments/
  - Third-party first-hand, 30-31 Oct 2026: "Couldn't create staging MID — Staging keys aren't available right now". https://github.com/rahilmavani/hisaab-bolo/blob/7ab9d6fc42ffaa6c0801a7c89ccc7865a490acdc/docs/paytm/PAYTM_INTEGRATION.md
  - The staging host for QR and status is `securegw-stage.paytmpayments.in`.
- **Easebuzz:** "Test credentials will be sent on your registered mail ID" after merchant onboarding; no simulation for UPI QR; the webhook is a SHA-512 hash, not HMAC. https://docs.easebuzz.in/docs/payment-gateway/hjcp8ib4tgx0s-go-live-steps
- Razorpay's **QR Codes product** is unchanged: "This is an on-demand feature. Please raise a request with our Support team". https://razorpay.com/docs/api/qr-codes/create.md

---

## 7. Wide sweep: about 75 more providers, none passes

Done by a helper today. Relayed as reported; only the Zaakpay and Eko transcripts were spot-checked.

**Near misses**

- **Zaakpay (MobiKwik), first-hand on staging with keys from Zaakpay's own docs.**
  - `POST https://zaakstaging.zaakpay.com/transactU?v=13` with `paymentMode: "upiqr"` returned a base64 PNG that decodes to a real 95-byte string: `upi://pay?pa=zaakpayuat@icici&pn=Convenience Test&tr=MNOZP663692d35e1dd&am=10.00&cu=INR&mc=5094`.
  - **No way to simulate the payment was found**: the mock-approve endpoint answered with a redirect to an error page, and the order stayed "in Processing state".
  - The webhook is HMAC-SHA256 on paper, but its URL is set through the dashboard or their integration team. https://developer.zaakpay.com/docs/webhook
  - Transcripts `zaakpay-*`.
- **Zoho Payments (docs only).** Sandbox with a Zoho account, outcome by amount (up to ₹500 succeeds), HMAC webhook with a timestamp. But **no API returns a QR string**; QR exists only in its widget, its payment-link PNG and its own POS terminal. https://www.zoho.com/in/payments/developerdocs/sandbox/testing/
- **Zwitch / Open (archived docs only).** `POST /icp/upi/intent` returns `qr_string` (132 bytes in the sample), but the docs site no longer resolves, no sandbox route is documented, and sign-up could not be read by script. https://web.archive.org/web/20260608113022/https://developers.zwitch.io/reference/upi-qr-intent-string

**Fail, with the deciding fact**

| Provider | Why it fails | Source |
|---|---|---|
| Juspay | "UPI QR Code flow can only be tested using live / production credentials" | https://docs.juspay.io/upi-qr-code/docs/scan--pay/papg-set-up |
| Hyperswitch | Its dummy connector does not implement UPI QR or intent | https://github.com/juspay/hyperswitch/blob/9ee4eb7c2324e8e0289c7c277ac103a19588a3ed/crates/hyperswitch_connectors/src/connectors/dummyconnector/transformers.rs#L209-L215 |
| Adyen | Test sign-up closed; UPI needs an Indian entity; the test QR is a simulator link | https://docs.adyen.com/payment-methods/upi.md |
| Stripe | UPI is for businesses outside India | https://docs.stripe.com/payments/upi.md |
| EnKash | Sandbox keys come after KYC | https://docs.enkash.com/payment-gateway/sign-up.md |
| Airpay | Raw `qrcode_string`, but only with an Airpay-issued MID; CRC32 callback hash | https://docs.airpay.co.in/v4/payments/upi/generate-qr.md |
| Amazon Pay India | `qrString`, but "Merchant ID provided by Amazon Pay Team" | https://docs.amazonpay.amazon.in/content/ap-pos/section3/gen_qr_api/ |
| Eko | Its published UAT keys now return 401 (first-hand, transcripts `eko-*`) | — |
| Instantpay, Kwikpaisa, Bulkpe, Paysprint, Paysharp, FiatPe, NxtBanking, Getepay, Paytring | No sandbox, keys after onboarding, or no signature | helper report |
| NTT Data/Atom, SabPaisa, Worldline, Tazapay, Paddle, Dodo, PayGlocal, Xflow | Hosted checkout only, or cross-border only | helper report |
| ICICI, Axis, RBL, Kotak, AU, HDFC, SBI | Bank account, relationship manager or approval needed; or no QR API | helper report |

**Not checked** (docs refused scripted reads or were not reached): Lyra, Nimbbl, PayG, CCAvenue, PayKun, Pay10, Ippopay, Omniware, PayPhi, Innoviti, Google Pay Omnichannel, BillDesk, Mswipe, Mintoak, Freecharge, YES, IDFC FIRST, Federal, IndusInd. The owner's browser route could read these later; none is a likely fit.

---

## 8. Recommendation

**First choice: Cashfree PG sandbox.**
- It is the only sandbox where a per-sale QR, a simulated payment and a verified signed webhook were all seen first-hand.
- It needs no KYC and, today, not even a sign-up.
- The webhook is the strongest of the candidates: HMAC with a timestamp, a per-order `notify_url`, documented retries.
- A phone can take part in the demo: scanning the sandbox QR opens Cashfree's simulator page (UNVERIFIED end to end, see 3.2).
- Remaining risks:
  1. Sandbox need 1 is met only in the weaker form: a PNG to decode, holding a 249-byte `https://` link. A true `upi://` string is not seen until production.
  2. A fresh account might be refused the QR channel (S2S flag). The shared sample-app keys are the way out for development.
  3. Production use of this exact API needs the S2S flag (more than ₹1 crore turnover) or a move to the softPOS route, which is untested.
  4. The QR lives 1 to 3 minutes when we set the time, or about 10 minutes when we do not. The order itself cannot expire in under 15 minutes.
  5. The shared keys are public, so their webhooks prove nothing about the sender. Use them only for development.

**Fallback: Razorpay S2S test mode.**
- On paper it is the better match for need 1: a raw `upi://` link of about 114 bytes, well inside 192.
- The owner already has a Razorpay test account, so one call settles it.
- Remaining risks: the Support gate; payment completes at create time; 5-minute minimum expiry; nobody has shown it working.

**Second fallback: Setu UPI Setu.** Try it only if Razorpay answers "URL not found" and the Cashfree string or S2S flag becomes a blocker. It needs a sign-up on Bridge and perhaps an e-mail to Setu.

### What the owner must do

1. **Razorpay, about 5 minutes, existing `rzp_test_` keys.** Run these two calls and keep the replies:
   ```
   curl -u rzp_test_XXXX:SECRET -X POST https://api.razorpay.com/v1/orders \
     -H 'Content-Type: application/json' -d '{"amount":100,"currency":"INR"}'

   curl -u rzp_test_XXXX:SECRET -X POST https://api.razorpay.com/v1/payments/create/upi \
     -H 'Content-Type: application/json' \
     -d '{"amount":100,"currency":"INR","order_id":"<id from the first reply>","email":"test@example.com","contact":"9999999999","method":"upi","ip":"127.0.0.1","referer":"http","user_agent":"curl","description":"test","upi":{"flow":"intent","expiry_time":5}}'
   ```
   - A `link` starting `upi://pay` in the second reply means Razorpay test mode meets all three needs on paper. Then add a webhook URL in the test-mode dashboard and repeat to see the signed `payment.captured`.
   - "The requested URL was not found on the server" means S2S is still closed on this account.
2. **Cashfree, about 10 minutes.** Sign up at https://merchant.cashfree.com/merchants/signup with an e-mail and password, verify the mobile OTP, click **Switch to Test**, and copy the test App ID and Secret from Developers → API Keys.
   - Note how far the business-details pages must be filled before the test dashboard opens.
   - Then repeat steps 1 and 2 of section 3.3 with the new keys. A QR in the reply means the S2S worry is closed. `s2s_enabled_not_approved` means we stay on the shared keys for development and raise the flag with Cashfree support only if it matters later.
3. **Nothing else.** No KYC, no live account, no payment.

---

## 9. Consequences for the design

- **Adapter interface (UP-025).** The Cashfree facts fit a neutral interface:
  - `create_sale(amount, reference, expiry)` returns a gateway payment id and the text to draw.
  - `verify_webhook(headers, raw_body)` returns the reference, payment id, amount and a final state.
  - `get_status(reference)` and `cancel(reference)` for recovery.
  - `simulate(payment_id, outcome)` exists only on sandbox adapters.
- **The 192-byte limit (UP-014) does not hold for the Cashfree sandbox string.** It is 249 bytes, which needs QR version 10 at level L (271 bytes); version 9-L holds 230.
  - By our arithmetic a version-10 code (57 modules plus the quiet zone, 65 across) fits the 240-pixel width at 3 pixels per module, about 0.54 mm instead of 0.72 mm. That is a calculation, not a test.
  - The simulator page also loads from the link without its query string (79 bytes, HTTP 200). Whether its Submit still works that way is UNVERIFIED, and trimming would break the rule that the device draws the gateway's text unchanged.
  - Razorpay and Setu samples are 114 and 136 bytes and fit as designed.
  - Safest: the protocol carries the string length, the device supports up to version 10, and the backend logs the length of every string it receives.
- **Expiry.** Design the sale screen around a QR life of 3 minutes or less on Cashfree, or 5 minutes or more on Razorpay. The adapter, not the device, should own the number.
- **Late and odd payments (UP-021).** Seen first-hand: a payment can succeed after a cancel request. Not possible in sandbox: success after the attempt expired. Real-bank behaviour after expiry is UNVERIFIED.
- **Duplicates.** Expect two success webhooks per payment. Key on the gateway payment id.
- **Failure and timeout events arrive signed too**, so the device can show "payment failed" or "QR expired" from the backend instead of guessing with a timer.

---

## 10. What our existing docs now have wrong

| Where | What it says | What is true now | Source |
|---|---|---|---|
| `payment-gateways.md` 3.8, comparison table, and `status.md` | Setu "UPI DeepLinks": `POST /payment-links`, `upiLink`, mock credit `triggers/funds/addCredit` | Gone from Setu's docs; the quickstart URL redirects. Replaced by UPI Setu: `POST /api/v1/merchants/dqr`, `intentLink`, `POST /api/v1/merchants/pay` | https://docs.setu.co/payments/umap/overview |
| `payment-gateways.md` 3.8 | "Webhook signature for DeepLinks is not documented" | UPI Setu documents `x-setu-signature` (HMAC-SHA256, base64) | https://docs.setu.co/payments/umap/notifications/verify-signature |
| `payment-gateways.md` table, Cashfree row | Test-mode QR payment "UNVERIFIED" | Works end to end in sandbox, first-hand | transcripts cashfree-03 to 08 |
| `payment-gateways.md` table, Cashfree row | "base64 PNG only (decodable)" | True, but in sandbox it decodes to a 249-byte `https://` simulator link, not `upi://`; `channel: link` gives the same text | transcripts cashfree-38, 23 |
| Cashfree's own docs (quoted nowhere in ours yet) | `transaction_expiry_time` "from 5 minutes to 5 days" | The sandbox enforces 1 to 3 minutes | transcripts cashfree-19, 21 |
| `payment-gateways.md` section 10 | The only server-side test payment on Razorpay is BharatQR test-pay | Razorpay now documents an S2S test mode for UPI intent and QR (docs only, gate unverified) | https://razorpay.com/docs/payments/payment-gateway/s2s-integration/test-s2s.md |
| `payment-gateways.md` 3.1 | Razorpay webhook retry schedule "UNVERIFIED" | Documented: exponential backoff for 24 hours, then the webhook is disabled | https://razorpay.com/docs/webhooks.md |
| `payment-gateways.md` 3.2 | PhonePe credentials "come through PhonePe's sales team" | Sharper: the account manager raises it and UAT keys cannot be self-generated; the doc-sample keys return 500 | https://developer.phonepe.com/offline-integration/integration-guide |
| `payment-gateways.md` 3.2 | PhonePe PG webhook is `SHA256(username:password)` | An HMAC option now exists as well | https://developer.phonepe.com/payment-gateway |
| `payment-gateways.md` 3.5 | Only Paytm's production host | Staging host is `securegw-stage.paytmpayments.in` | https://www.paytmpayments.com/docs/api/create-qr-code-api |
| `payment-gateways.md` 3.8 | Pine Labs onboarding "sales-led", test mode UNVERIFIED | Docs say self sign-up with instant UAT access | https://www.pinelabs.com/docs/online-payments/use-cases/accept-payments-startup.md |
| `status.md` and UP-014 | Gateway QR strings fit 192 bytes | Not for the Cashfree sandbox (249 bytes) | transcript cashfree-38 |

---

## 11. Open questions

1. Does a fresh Cashfree sandbox account get the QR channel, or `s2s_enabled_not_approved`? (Owner, step 2.)
2. Does Razorpay's S2S test mode answer on the owner's test account? (Owner, step 1.)
3. What exactly does a **production** Cashfree QR decode to, and how long is it? Nobody we found has published one.
4. Does pressing Submit on Cashfree's simulator page from a phone produce the same signed webhook as `/pg/simulate`? (Needs a phone or browser.)
5. Why do Cashfree success webhooks arrive in two versions on this shared account, and does a private account do the same?
6. Does Cashfree's softPOS terminal route work in sandbox, and can a small shop get it activated?
7. Is Setu's UPI Setu sandbox really self-serve, and is its mock-payment API open in it?
8. On Pine Labs UAT, is a UPI payment simulated or real money?
9. What happens at a real bank when a customer pays just after a Cashfree attempt has expired?

---

## 12. Evidence, credentials, redactions and clean-up

**Folder:** [`evidence/gateway-sandboxes/`](evidence/gateway-sandboxes/) (111 files).

| Files | What they are |
|---|---|
| `cashfree-01` to `cashfree-48` | Our sandbox calls, captured webhooks (`-06`, `-17`, `-29`, `-32` raw JSON), signature check (`-06`), decoded QR contents (`-38`), clean-up (`-42` to `-48`). Number 20 does not exist: it was a mistaken call (empty payment id) and was removed |
| `phonepe-offline-*` (6) | Our UAT calls with PhonePe's doc-sample keys; all HTTP 500 |
| `setu-01`, `setu-02` | Our unauthenticated probes; both 401 |
| `zaakpay-*` (10), `eko-*` (3) | A helper's calls with keys those providers publish |
| `razorpay-doc-*`, `paytm-doc-*`, `easebuzz-doc-*` | Read-only copies of public documentation pages |
| `razorpay-firsthand-*`, `paytm-firsthand-*`, `*-github-*` | Read-only copies of the public GitHub files quoted above |

**Credentials used, and where each provider publishes them**

- **Cashfree (the recommended gateway).** Test App ID `TEST430329ae80e0f32e41a393d78b923034` and its Secret Key. Cashfree ships both as the default text of the "App ID" and "App Secret" fields in its own Flutter sample app, in its own GitHub organisation: https://github.com/cashfree/pg-samples/blob/4ceb16320fa6256c89f3489ef495b3d7213b70b4/cashfree_pg_mobile_sdk/cashfree_PG_Flutter_Element_SDK/third_party/flutter_cashfree_pg_sdk/example/lib/main.dart#L137-L140
  - Re-checked today: the same two lines are still on the repository's default branch.
  - They are **not** on Cashfree's documentation site. The docs give every account its own test keys. So these are a shared sample-app account, published by Cashfree, and not a documented public sandbox.
  - No other Cashfree key was used.
- **PhonePe.** Merchant ids `MERCHANTUAT` and `M2306160483220675579140` with the salt keys printed in the code samples on https://developer.phonepe.com/offline-integration/dynamic-qr-solution/dqr-init-api (re-checked today).
- **Zaakpay.** The staging `merchantIdentifier` and secret printed in https://developer.zaakpay.com/docs/seamless-flow and https://developer.zaakpay.com/docs/transactd-flow-card-on-merchant-page (re-checked today).
- **Eko.** The UAT developer key, key and initiator id from Eko's "platform credentials" page. The live page now asks for a login; the archived copy of 9 Aug 2026 has them: https://web.archive.org/web/20260809190132/https://developers.eko.in/docs/platform-credentials
- Setu, Razorpay, Paytm, Easebuzz, Pine Labs, PayU, Decentro: **no credentials used, no API call made** beyond the two unauthenticated Setu probes.

**Redactions made in place (25 Dec 2026)**

- Session cookie values in `Set-Cookie` response headers were replaced with `[REDACTED-session-cookie-value]` in 31 files: all 8 `easebuzz-doc-*`, all 14 `razorpay-doc-*`, and 9 `zaakpay-*` files (every one except `zaakpay-mock-approve-intent-txn-with-session`, which had none). The cookies were `__cf_bm`, `GCLB`, `JSESSIONID` and `rzp_docs_bucket`, all issued to anonymous requests.
- One personal-looking e-mail address that Paytm's own documentation uses as an example was replaced with `[REDACTED-personal-email-in-doc-example]` in `paytm-doc-09-transaction-status-api`.
- The secret values of the shared test credentials (Cashfree's sample-app secret, PhonePe's two doc-sample salt keys, Eko's UAT developer key and Zaakpay's staging secret) were replaced with `[REDACTED: …]` markers in 53 places, in the transcripts and in this file. They are other companies' keys, and this repository is public. Each can be read at the source named above, so every call can still be repeated. The App ID and merchant ids are kept.
- The unredacted transcripts are kept on the machine that ran the tests, in the git-ignored `local/evidence-unredacted/` folder.
- Nothing else was changed. No file holds the owner's name, e-mail or any private key.

**Clean-up**

- The Cashfree webhooks were caught with an anonymous inbox at webhook.site, created without an account and used only as `notify_url`. It was **deleted** after the tests; the token now answers 404 on every route (`cashfree-48`). The token still appears in the verbatim transcripts and gives access to nothing.
- The two test orders that were still active were terminated; the other two are paid. Their `payment_session_id` values are refused with `order_inactive` (`cashfree-46`, `-47`).
- Tools installed, in the scratch folder only: `zxing-cpp` and `pillow` in a Python virtual environment, to decode QR images offline.

[cf-sample]: https://github.com/cashfree/pg-samples/blob/4ceb16320fa6256c89f3489ef495b3d7213b70b4/cashfree_pg_mobile_sdk/cashfree_PG_Flutter_Element_SDK/third_party/flutter_cashfree_pg_sdk/example/lib/main.dart#L137-L140
[cf-auth]: https://www.cashfree.com/docs/api-reference/authentication.md
[rzp-s2s-qr]: https://razorpay.com/docs/payments/payment-gateway/s2s-integration/payment-methods/upi/qr.md
[rzp-test-qr]: https://razorpay.com/docs/payments/payment-gateway/s2s-integration/test-s2s/one-time/upi-qr.md
[rzp-wh]: https://razorpay.com/docs/webhooks/validate-test.md
[paybound]: https://github.com/Mukund934/PayBound/blob/b80149d39e803f1a2228e250155b263497ec2c45/IMPLEMENTATION_CONTRACT.md
[setu-qs]: https://docs.setu.co/payments/umap/quickstart
[setu-qs-m]: https://docs.setu.co/payments/umap/quickstart/merchants
[setu-oas]: https://docs.setu.co/api-specs/payments/umap.json
[setu-sig]: https://docs.setu.co/payments/umap/notifications/verify-signature
[pl-startup]: https://www.pinelabs.com/docs/online-payments/use-cases/accept-payments-startup.md
[pl-upi]: https://www.pinelabs.com/docs/online-payments/use-cases/accept-payments-upi.md
[pl-sig]: https://www.pinelabs.com/docs/online-payments/developer-tools/webhooks/signature-verification.md
[pp-guide]: https://developer.phonepe.com/offline-integration/integration-guide
[payu-dbqr]: https://docs.payu.in/reference/dynamic-qr-generation-api.md
[dec-cred]: https://docs.decentro.tech/docs/testing-credentials.md

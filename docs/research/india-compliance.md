# Indian approvals and rules for the UPI sound box

Research date: 25 December 2026. **This is research, not legal advice.** It says what the published texts say. Where a text is
open, it says so and names who must confirm. A specialist must check it before a shop pilot and again before any sale.

The device: 5 V in through USB-C from the user's own charger, no battery, no charger supplied, an ESP32-S3-WROOM-1-N16 module
(Wi-Fi and Bluetooth LE at 2.4 GHz), a 2.8 in display, a keypad, a speaker, a 3D-printed case. It shows a UPI QR for each sale and
announces payments that a licensed gateway confirms. It never touches a card or a PIN.

Three cases: **(a)** one prototype and a demo, **(b)** a small pilot in a real shop, **(c)** units for sale.

How sure each point is:

- **Text** = read in the official document.
- **Reading** = our interpretation of an official text.
- **Open** = the text does not settle it, or we could not read it.

## 1. Answer

- **(a) Prototype and demo:** nothing has to be filed that we found, with one check: the radio module's Indian type approval (ETA).
  Use sandbox payments, no UPI logos, and don't sell, hire or lend the unit out.
- **(b) Shop pilot:** three things must be settled first: the module's ETA, NPCI's approval of the QR layout (through the shop's
  gateway), and a written answer from MeitY on whether a pilot counts as "testing".
- **(c) Sale:** it needs BIS registration in all likelihood, plus radio, packaging, waste and privacy duties. Do not sell, hire or
  lease one unit before that.
- **The circuit needs no new part and no changed part** because of these rules, as far as we found. The case needs label areas.

| Rule | (a) Prototype | (b) Pilot | (c) Sale | What to do | By when |
|---|---|---|---|---|---|
| **BIS compulsory registration** (safety) | No, if later scrapped or exported (text) | Open: is a pilot "testing"? | Very likely yes, most likely as "Point of Sale Terminal" (reading) | Ask MeitY in writing which category, and about the pilot. Then test, register, mark | (b) before the pilot; (c) before the first unit is made for sale |
| **WPC type approval (ETA)** of the radio | The module should have one (text) | Yes | Yes | Find an ETA for the exact module name. None found on Espressif's page | Before the module is bought in quantity, and before (b) |
| **Radio possession authorisation** (new, July 2026) | Probably no | Open | Open, plan for it | Ask DoT whether a maker of Wi-Fi products with an ETA module needs it | Before (c); ask before (b) |
| **TEC certification (MTCTE)** | No | No product name fits (reading) | Same. "Point of Sale devices" are exempt (text) | Keep the device a payment terminal, not a gateway or access point for others | Re-check before (c) |
| **RBI payment rules** | No | Not for the device. The shop needs its own merchant account | Same | Never hold or route money. Keep payment data in India | Before (b) |
| **NPCI brand rules and QR approval** | No real merchant QR, no logos | **Yes, since 1 December 2026** (text) | Yes | Send the QR and front layout for approval through the gateway | Before the case front is final; before (b) |
| **Legal Metrology** (package label) | No | No, if not packed for retail sale (reading) | Yes, if sold in a retail pack | Label the pack; register as packer, ₹500 | Label at first sale; register within 90 days of starting to pack |
| **E-waste rules and RoHS** | No | No, nothing is offered for sale (reading) | Yes, unless a micro enterprise (text) | Register as producer, or keep proof of micro status. Use RoHS parts and lead-free solder | Before (c) |
| **Plastic packaging rules** | No | No | Brand owner duty excludes micro and small firms (text) | Use little plastic; keep proof of size | Before (c) |
| **Consumer law, product liability** | Low | Real risk even without a sale | Yes | Safe design, warnings, named charger, instructions | Before (b) |
| **Data protection (DPDP Act)** | No, for your own test data (reading) | Main duties from May 2027 | Same | Mask the payer, short notice, delete on schedule | Design now; full duty from 13 or 14 May 2027 |
| **EMC** | Not required | Not required | No general EMC duty found for this product | Do a pre-compliance scan anyway (section 9) | On the first working board |

## 2. What this changes in the board, the case and the parts

### Board

1. **Keep the ESP32-S3-WROOM-1 module exactly as sold.** No other antenna, no removed shield, no wire on the RF path. The
   "no separate ETA" rule holds only for a module fitted without modification (section 4). Keep Espressif's antenna keep-out.
2. **Confirm the module's ETA before ordering more than prototypes.** If there is none, either someone applies for one
   (₹10,000 and a test report), or the module changes. A different module is a layout change, so this is the one parts question to
   close early.
3. **Keep the eFuse where it is, first after the USB socket.** The TPS25974L limits the board to 1.905 A × 5.88 V = 11.2 W, both
   at their datasheet limits. That is under the 15 W line of the lowest power class (PS1) in IEC 62368-1, measured after 3 seconds.
   Behind it a fire enclosure should then not be needed (reading; the lab decides). Its datasheet lists UL 2367 recognition (for a
   limit resistor of 750 Ω or more; the board uses 3.32 kΩ) and an IEC 62368-1 CB certificate. Get both for the test lab.
4. **Keep the copper before the eFuse short and bare of extra parts.** That small area sees whatever the charger can give, so it may
   be in the next power class (PS2). Order the board in V-0 rated FR-4 and keep the certificate.
5. **No battery and no supplied charger.** This avoids battery and power-adaptor registration. Keep it so.
6. **Freeze the board before any paid BIS test.** The [BIS series guideline][series] for POS terminals (item 25, 2019) ties one test
   series to the same ratings, construction and mains board layout. This board has no mains side, but a later change can still
   mean a new test (reading).
7. **RoHS parts and lead-free solder** for anything that leaves the bench.

### Case

1. **Leave a free strip beside or around the display for the BHIM UPI logo and the gateway's logo.** In the present floor plan
   the strip to the right of the screen, about 40 mm wide, is the natural place. Each logo must be at least 10% of the QR design's
   height: about 6 mm if the design is as tall as the screen (57.6 mm). Don't print any logo now.
2. **Make the front artwork replaceable:** a printed window or a label, never letters printed into the case. The required line is
   "Scan & Pay with any UPI app", so the raised text "SCAN TO PAY" in the draft case should become a label or go.
3. **No metal foil or metallic ink** in labels near the antenna.
4. **No second QR code on the front.** NPCI forbids other QR codes beside a UPI QR sticker. A project or support QR goes underneath.
5. **Reserve a flat, smooth label area underneath,** about 50 × 30 mm (our estimate). It carries: maker's name and address, model,
   serial number, "5 V DC" and rated current, month and year of making, and for (c) the BIS mark with its registration number.
6. **Case plastic:** a common PLA or PETG print is acceptable for (a). For (c) ask the lab first. Behind the eFuse no fire enclosure
   should be needed, but the lab decides. A flame rating of the raw filament does not prove the rating of a printed part.
7. **Virgin plastic, not recycled filament,** for (c). Since March 2026 every recycled plastic "commodity" must follow IS 14534 and
   carry a recycled-content mark.

### Firmware and backend

1. **QR size.** Always draw the QR at version 8, 4 pixels per module. It is 35.3 mm, or 61% of the screen height even without the
   white border. Every smaller version falls below 60% when measured that way, because its module size can only grow in whole
   pixels (version 7: 56%, version 5: 58%).
2. **Show "Merchant name | UPI ID" under the QR.** The guideline's picture has it at 7 pt.
3. **Don't show or speak the payer's name.** The amount is enough for the customer-facing side.
4. **Host real payment data in India.** Singapore hosting is fine for a sandbox demo only.
5. **Retention:** see section 8. The masked payer field needs a deletion date.

## 3. BIS compulsory registration

**Status: in force.** Sources:

- [Electronics and IT Goods (Requirement of Compulsory Registration) Order, 2021][cro], S.O. 1248(E), 18 March 2021. Paragraph 2
  was reworded by [S.O. 1929(E), 26 April 2023][cro23].
- [BIS list of products under Scheme II][bislist], 64 categories, read on 25 December 2026.
- [MeitY's 89 questions and answers, 19 October 2026][crofaq] (signed document; we read a copy on a trade site, because we did not
  find it on MeitY's own site).

**What it says.** Listed goods must meet the standard and carry the BIS mark. The Order does not define its product names. The
listed names nearest to this device:

| No. | Listed name | Fit |
|---|---|---|
| 25 | Point of Sale Terminals | Closest by function: it takes an amount and shows the payment result |
| 24 | Cash Registers | Possible |
| 61 | Smart Speakers (with and without Display) | Possible by look, less by function |
| 15 | Automatic Data Processing Machine | Possible: MeitY reads it widely. Its answer 84 puts a camera controller with keys and firmware here |
| 16, 17 | Power adaptors | Only if a charger is supplied |

No answer in the MeitY document names a UPI sound box. Its answer 85 says coverage depends on function, not on the name. **So "very
likely covered" is a reading, not a fact.** Only MeitY or BIS can settle it, in writing.

**The standard** is IS/IEC 62368-1:2023. Old IS 13252 licences must move to it by 1 November 2028. A new product should be tested
to the new one from the start.

**Exemptions:**

- **Demo, R&D and testing.** [MeitY circular W-47/4/2020-IPHW, 26 April 2022][circ22]: the Order does not apply to goods made or
  imported for these purposes, "provided that such goods be subsequently exported or deformed beyond use". This covers (a). Keep a
  simple log of each unit and scrap it at the end.
- **Shop pilot: open.** A pilot is a test, but the shop also uses the unit for business. Ask MeitY. Give the units free, on a written
  test agreement, few in number, and take them back.
- **Low volume: no help.** The exemption for fewer than 100 units a year is only for very large or high-power equipment, and since
  15 June 2026 it needs a specific MeitY exemption ([S.O. 1246(E), 10 March 2026][cro26]).
- **Parts inside the product** (module, supply chips) need no registration of their own (answers 17 and 62).

**Why it matters.** The BIS Act forbids making, selling, hiring, leasing or storing listed goods without the mark. The
[BIS enforcement guidelines (May 2023)][bisenf] give the penalty as up to two years in prison or a fine from ₹2 lakh for a first
case. We did not read the Act itself.

**Cost if sold:**

| Item | Amount | Source |
|---|---|---|
| Safety test to IS/IEC 62368-1:2023 | ₹50,000 to ₹2,99,000, middle value ₹1,00,000 (first 29 labs listed) | [BIS lab list][lims] |
| Same test, government lab (ETDC Bengaluru) | ₹1,00,000 | [BIS lab list][lims] |
| Application and licence fee | ₹1,000 once and ₹1,000 a year | [BIS fee sheet, November 2026][bisfee] |
| Processing fee | ₹25,000 a year; 80% off for micro enterprises | same |

Taxes are extra. Only the maker can register, for a named factory and brand.

**The separate appliance order does not seem to apply.** [S.O. 6560(E), 3 December 2026][qco] (IS 302 Part 1) replaced an April order
that covered all appliances. It now applies only to 120 listed goods. We read the list: kitchen, heating, cleaning, body-care and
similar machines. The nearest names are "Electric Call Bells and Buzzers" and "Amusement Machines and Personal Service Machines".

## 4. Radio: WPC, DoT and the module

### Licence exemption and type approval

**Status: in force.**

- [G.S.R. 45(E), 28 January 2005][gsr45]: no licence is needed for low-power equipment at 2.4 to 2.4835 GHz, up to 1 W output and
  4 W radiated. The module gives 20.5 dBm (0.11 W), far below. Rule 6 still requires the equipment to be type approved. We found no
  2026 replacement for this band.
- [DoT office memorandum R-11017/01/2018-PP, 9 September 2024][eta24]: all licence-exempt equipment can use self-declaration (ETA).
  The [DoT service page][etapage] gives the fee as ₹10,000 and asks for an RF test report from an accredited lab.
- [DoT questions and answers on ETA][etafaq] (file dated April 2019, still on the DoT portal):
  - Answer 8: a product **made in India** with a module that has an ETA, fitted without change, needs no ETA of its own.
  - Answer 9: an ETA does not expire.
  - Answers 6, 10 and 11: modules can be imported on self-declaration, and another person's ETA can be used for import with a signed
    undertaking, without a fee.

**Does the module hold an ETA? Open.** [Espressif's certificate page][espcert] shows Indian certificates for other modules
(ESP8684-WROOM-02C, ESP32-PICO-V3-ZERO), not for ESP32-S3-WROOM-1. That does not prove there is none: an importer may hold it. DoT's
[public ETA list][etalist] can be searched by model, but it asks for a captcha, so a person must do it. Search "ESP32-S3-WROOM-1" and
ask the seller for the ETA number.

### New authorisation to possess radio equipment

**Status: in force since July 2026.** [Telecommunications (Radio Equipment Possession Authorisation) Rules, 2026][rep],
G.S.R. 592(E), 8 July 2026, under section 3(1)(c) of the [Telecommunications Act, 2023][telact].

- Rule 4: whoever makes, imports for sale, hires out, tests or demonstrates radio equipment applies for authorisation. The
  application costs ₹1,000. The yearly fee is ₹10,000 for making and selling, ₹2,000 for testing and demonstration only.
- Rule 10: no authorisation is needed by a person who holds an existing exemption, or by an ordinary telecom user. But an
  explanation adds that such a person "shall not manufacture, sell or let for hire" the equipment.
- Section 3(4) of the Act keeps old exemptions alive, and the 2005 rules exempt people who "possess or deal in" 2.4 GHz equipment.

**These two texts pull in different directions for a maker of Wi-Fi products.** DoT must say whether building a device around an
approved module is "manufacture" of radio equipment. For (a) the risk looks small. For (c) plan for the authorisation. It is open to
companies and to persons with a trade licence or registration.

## 5. TEC certification (MTCTE)

**Status: in force; this product is not named.**

- [Telecommunications (Framework to Notify Standards, Conformity Assessment and Certification) Rules, 2025][tec25], G.S.R. 315(E),
  16 May 2025. Older requirements and exemptions continue. Equipment imported for R&D, demonstration or testing is exempt.
- [S.O. 2372(E), 24 May 2022][tecpos]: "Point of Sale devices" are exempt from this certification.
- [TEC list of notified products, 1 July 2024][teclist]: near neighbours are "Feedback Device", "IoT Gateway", "Tracking Device" and
  "Wi-Fi Access Points and CPE". No sound box and no plain Wi-Fi client is listed.
- [S.O. 3349(E), 19 June 2026][tec26] revised five of these requirements. The sound box is not among them.

**What it means:** the POS exemption supports the view "BIS yes, TEC no". But a letter from MeitY saying "not a POS terminal" would
weaken it. **Open:** we could not read the technical definitions of IoT Gateway, Feedback Device and Access Point. The set-up access
point of the device should not make it one, as it serves only its own set-up page. Don't let it pass on other devices' traffic.

## 6. RBI and NPCI

### RBI

- [Regulation of Payment Aggregators Directions, 15 September 2025][rbipa]. **In force.** They bind firms that collect and settle
  money for merchants. A device or backend that never holds money is outside. Merchant checks are the gateway's job: PAN, identity,
  a visit to the shop, and transactions that match the stated business. **So the pilot shop must open the account in its own name and
  describe its use truthfully.** The Directions also require payment data to be stored in India (RBI circular of 6 April 2018). That
  binds the gateway, and probably our backend through the gateway's contract (reading).
- [Geo-tagging framework, 25 March 2022][rbigeo]. Banks record the place of UPI QR touch points. The gateway may ask for the shop's
  address.
- We found no RBI rule that certifies announcement devices.

### NPCI: QR design needs approval

**This is new and affects the pilot.** [NPCI circular OC-100B, 5 June 2026][oc100b], to all member banks and PSPs:

- All merchant QR codes issued **after 1 December 2026** must follow the new brand guideline.
- NPCI must approve every UPI QR design before it is used. It answers within 5 working days.
- The duty is on banks and PSPs, who must tell their partners. **So the shop's gateway is the right door.**

The same rules are in the [BHIM UPI guidelines, 4 June 2026][bhim] (pages 60 and 61 for sound boxes and dynamic QR). For a device:

| Item | Requirement |
|---|---|
| QR size | At least 60% of the total height |
| BHIM UPI logo | At least 10% of the height |
| Gateway or bank logo | 10% of the height, 15% if it is a tall logo |
| Text | "Scan & Pay with any UPI app", 12 pt |
| Under the QR | Merchant name and UPI ID, 7 pt |
| "Pay with Credit on UPI" | Only if the shop accepts credit on UPI |
| Issue month and year | Shown for static QR codes on a sound box |

**Open: 60% of what?** In one place the text measures against the whole sound box, in another against the height of the QR design.

- Against the screen height (57.6 mm) the QR passes: 71% with its white border, 61% without.
- Against the whole front, about 200 mm with the keypad, no 2.8 in screen can pass. The QR would be about 17%.
- NPCI's picture of a dynamic QR device has no keypad. The approval request should show the display area as the "QR design" and ask
  for a clear yes.

**Logos are NPCI's trademarks** and may not be copied without permission. Permission comes through the bank or gateway that
signs up the shop. Keep logo files out of this public repository, and off the demo unit.

**Certification of the device:** we searched NPCI's circular titles for 2024, 2025 and 2026 and found none about sound boxes. Press
reports of a common sound box platform and of an incentive scheme (OC-242, November 2026) do not describe a certificate. We did
not read OC-242 itself. The gateway must confirm.

## 7. Packaging, waste and hazardous substances

### Legal Metrology

**Status: in force.** [Legal Metrology (Packaged Commodities) Rules, 2011][lmpc], G.S.R. 202(E), with amendments to December 2025, and
the two 2026 amendments ([G.S.R. 128(E)][lm26] and a later one that moves its date to July 2027), which only concern online listings
of imported goods.

- Rule 4 and rule 6: a retail pack must show the maker's name and address, the product's common name, the number of items, the month
  and year, the maximum retail price with all taxes, and a phone number and e-mail for complaints.
- For electronic products some of this may sit behind a QR code on the pack. Name, phone and e-mail must stay readable.
- Rule 27: whoever packs goods for sale registers within 90 days of starting. The fee is ₹500.
- A unit lent to a shop without a retail pack is not a "retail package" in our reading.

### E-waste and RoHS

**Status: in force since 1 April 2023.** [E-Waste (Management) Rules, 2022][ewaste], G.S.R. 801(E), amended by
[G.S.R. 534(E)][ew23] (July 2023) and [G.S.R. 164(E)][ew24] (March 2024). We found no 2026 amendment.

- **Rule 2(c): the rules do not apply to a micro enterprise.** That covers registration and the substance limits. Whether an
  unregistered individual counts as one is open. Micro-enterprise (Udyam) registration would be the simple proof.
- Everyone else who makes and sells under an own brand is a "producer": register on the CPCB portal, meet recycling targets, file
  returns.
- Schedule I has no "sound box". The nearest entries are ITEW9 "User terminal and Systems", ITEW17 (equipment that transmits sound or
  information by telecommunications) and CEEW13 (equipment for reproducing sound).
- Rule 16 (RoHS): at most 0.1% of lead, mercury, hexavalent chromium, PBB and PBDE, and 0.01% of cadmium, in each material, with a
  declaration in the user documents.

### Plastic packaging

**Status: in force.** [Plastic Waste Management guidelines, G.S.R. 133(E), 16 February 2022][pwm22]: brand owners have duties for
plastic packaging, except micro and small enterprises. [G.S.R. 237(E), 31 March 2026][pwm26] adds the IS 14534 mark for
recycled plastic. Paper packaging avoids most of it.

## 8. Liability and personal data

### Consumer Protection Act, 2019

**Status: in force.** [Act 35 of 2019][cpa], sections 2(34) to 2(37) and 82 to 87.

- A "product manufacturer" is whoever makes, assembles, designs before sale, or puts an own mark on a product.
- Grounds for a claim (section 84): a manufacturing defect, a design defect, a deviation from the specification, a broken promise,
  or missing instructions and warnings.
- A buyer for business is normally no "consumer". But a self-employed person who earns a living with the goods is one. That can be a
  small shopkeeper.
- **Open:** whether someone who only publishes the design files is liable when another person builds and sells the device. A licence
  disclaimer may not bind the injured user. Put a plain warning in the repository: prototype, not certified, build at your own risk.

**For the pilot:** name one or two chargers with a BIS mark that were tested with the unit. Write a one-page instruction: 5 V only,
indoor use, keep dry, unplug if hot. Sign a short agreement with the shop, and ask an insurer about cover.

### Digital Personal Data Protection Act, 2023

**Status: partly in force.** [Act 22 of 2023][dpdpact] and [DPDP Rules, 2025, G.S.R. 846(E)][dpdprules]. The main duties start
eighteen months after publication. The gazette is dated 13 November 2025 and its serial number says 14 November, so that is 13 or
14 May 2027. A proposal to shorten this for very large firms was reported in 2026; we found no such change in force.

- A payer's name or UPI ID is personal data. A masked one can still be, together with time and amount.
- The shop decides why the data is used, so it is the responsible party ("data fiduciary"). Whoever runs the backend works for it as
  "processor" and needs a contract with security terms.
- Section 7(a) allows use of data that a customer gives freely for a stated purpose. The Act's own example is a payment receipt from
  a pharmacy.
- Rule 6: access control, masking or encryption, logs, backups. Rule 7: tell the people affected and the Board about a leak, with
  details to the Board within 72 hours.
- Rules 6 and 8(3): keep the logs and the related personal data for one year, then delete, unless another law needs them longer.
- Penalties go up to ₹250 crore for poor security.
- **Until then** the [2011 rules under the Information Technology Act][spdi] remain. They count bank account and other payment
  instrument details as sensitive data.

**The present design fits well:** it stores only a masked payer and no raw notifications. What is missing is a deletion date, a
short notice for the shop's counter, and a contact person.

## 9. Tests worth doing even if nobody asks

We found no general EMC duty for this product. BIS registration is about safety, and the ETA is about the radio. The tests are still
worth it: a device that resets at each static spark, or disturbs the shop's radio, fails in daily use.

Prices from the [EMC lab of IIT Kanpur][iitk], read on 25 December 2026, for its cheaper pre-compliance service. They are listed for
medical and industrial standards; the lab asks for a quote for others, such as CISPR 32. GST of 18% is extra.

| Order | Test | Standard to ask for | Price |
|---|---|---|---|
| 1 | Static discharge on keys, screen edge, USB socket, screws | IEC 61000-4-2 | ₹7,000 |
| 2 | Radiated emission up to 18 GHz, one day | CISPR 32, class B | ₹15,000 |
| 3 | Conducted emission through the charger | CISPR 32, class B | ₹8,000 |
| 4 | Fast bursts on the mains side | IEC 61000-4-4 | ₹6,000 |
| 5 | Surge on the mains side | IEC 61000-4-5 | ₹8,000 |
| 6 | Conducted radio-frequency immunity | IEC 61000-4-6 | ₹12,000 |
| 7 | Radiated immunity up to 6 GHz | IEC 61000-4-3 | ₹25,000 |

- **Tests 1 to 3:** ₹30,000, or ₹35,400 with GST. This is the sensible first step.
- **All seven:** ₹81,000, or ₹95,580 with GST.
- **Do safety checks on the bench first:** case and speaker temperature after hours at full load, one shorted part at a time,
  a wrong 9 to 20 V charger, a blocked vent, a liquid spill on the keypad.

**What makes passing easier, without new parts:**

- An unbroken ground plane under the module, the converter and the USB socket. Short, wide connection of the USB shell.
- A small switching loop at the 3.2 V converter, and a short twisted speaker lead, because the amplifier switches fast.
- At least a few millimetres of plastic path between a finger and the circuit at key gaps and screen edges.
- Test with the named charger. Mains bursts and surges enter through it, so a poor charger can fail the whole test.
- The design record leaves static discharge on the 5 V line to a calculation. Test 1 closes that point.

## 10. What we could not read or confirm

- The official text of the BIS Act, 2016 (the government law site returned an error page). Penalties come from BIS's own guideline.
- TEC's technical definitions for IoT Gateway, Feedback Device and Access Point.
- NPCI's circulars OC-190 and OC-242. We read OC-100B, which revises the QR design rules.
- DoT's ETA list for the module (captcha).
- The IEC 62368-1 standard itself (paid). The 15 W limit and the class names come from general knowledge of the standard and from the
  [BIS test report form][trf]. The EMC standards were not read either. The lab must confirm limits and test plan.
- The second 2026 Legal Metrology amendment: read only in a [compliance service's summary][lm26b].
- Published EMC prices of the government labs STQC and SAMEER: none found.
- npci.org.in refuses scripts. Open its two documents in a normal browser.
- State-level rules, trade licence, GST and insurance were not studied.

## 11. Questions for a specialist

1. **MeitY or BIS:** is a UPI sound box with display and keypad a "Point of Sale Terminal", another listed product, or none?
2. **MeitY:** does a free, time-limited shop pilot count as "testing" under the circular of 26 April 2022?
3. **Espressif, the seller, DoT's list:** which ETA number covers ESP32-S3-WROOM-1?
4. **DoT:** does a maker of products with an approved 2.4 GHz module need the possession authorisation of July 2026?
5. **The shop's gateway, then NPCI:** is the front layout approved, and what does the 60% refer to on a device with a keypad?
6. **The gateway:** does it allow a third-party device to show its QR and announce its payments?
7. **A lawyer:** liability of the publisher of an open-source design; the pilot agreement; micro-enterprise status.

[cro]: https://cro.stpi.in/Includes/instructions/Product_Category_under_CRS.pdf
[cro23]: https://www.bis.gov.in/wp-content/uploads/2023/05/Miety-QCO-amendment-order-26-April-2023.pdf
[cro26]: https://egazette.gov.in/WriteReadData/2026/270817.pdf
[bislist]: https://www.bis.gov.in/product-certification/products-under-compulsory-certification/scheme-ii-registration-scheme/?lang=en
[crofaq]: https://worldtradescanner.com/CRO%20-%20FAQs%20-%20Oct%202026.pdf
[circ22]: https://www.meity.gov.in/static/uploads/2024/02/Circular26.04.2022dsc-2.pdf
[bisenf]: https://www.bis.gov.in/wp-content/uploads/2025/05/Guidelines-for-Enforcement-Activity.pdf
[series]: https://www.crsbis.in/BIS/app_srv/tdc/gl/docs/Series_Guidelines_Phase_II.pdf
[lims]: https://lims.bis.gov.in/home/search_is_number/?is_number__doc_no=62368
[bisfee]: https://www.crsbis.in/BIS/app_srv/tdc/gl/docs/Revised_Fee_Structure.pdf
[trf]: https://www.bis.gov.in/wp-content/uploads/2026/05/BIS_-ITAV_IS-IEC-62368-1-V2.0.pdf
[qco]: https://egazette.gov.in/WriteReadData/2026/278411.pdf
[gsr45]: https://eservices.dot.gov.in/sites/default/files/2024-11/Sub-ordinate%20legislation-compressed_compressed.pdf
[eta24]: https://eservices.dot.gov.in/sites/default/files/2024-11/Issuance%20of%20Equipment%20Type%20Approval%20%28ETA%29%20forLicense-Exempt.pdf
[etapage]: https://eservices.dot.gov.in/equipment-type-approval-eta
[etafaq]: https://eservices.dot.gov.in/sites/default/files/faqs/eta_faq.pdf
[etalist]: https://saralsanchar.gov.in/wpc_eta_report.php
[espcert]: https://www.espressif.com/en/certificates?keys=ESP32-S3
[rep]: https://egazette.gov.in/WriteReadData/2026/274286.pdf
[telact]: https://egazette.gov.in/WriteReadData/2023/250880.pdf
[tec25]: https://eservices.dot.gov.in/sites/default/files/circular-notifications/downloaddocument_mtcte_standards-may25-1.pdf
[tecpos]: https://eservices.dot.gov.in/sites/default/files/2024-11/downloadDocument_Exemption_of_five_items.pdf
[teclist]: https://eservices.dot.gov.in/sites/default/files/2024-11/downloadDocument_20240701164932.pdf
[tec26]: https://egazette.gov.in/WriteReadData/2026/273750.pdf
[rbipa]: https://www.rbi.org.in/Scripts/BS_ViewMasDirections.aspx?id=12896
[rbigeo]: https://www.rbi.org.in/Scripts/NotificationUser.aspx?Id=12260&Mode=0
[oc100b]: https://www.npci.org.in/uploads/UPI_OC_No_100_B_FY_2026_27_Addendum_to_Mandatory_Brand_Guidelines_for_BHIM_UPI_Merchant_QR_e88d1b6cd2.pdf
[bhim]: https://www.npci.org.in/uploads/BHIM_UPI_Guidelines_2026_012a0b1bce.pdf
[lmpc]: https://www.thc.nic.in/Central%20Governmental%20Rules/Legal%20Metrology%20%28Packaged%20Commodities%29%20Rules%2C2011.pdf
[lm26]: https://foxmandal.in/wp-content/uploads/2026/02/Legal-Metrology-Packaged-Commodities-Amendment-Rules-2026.pdf
[lm26b]: https://teamleaseregtech.com/updates/article/55254/legal-metrology-packaged-commodities-second-amendment-rules-2026/
[ewaste]: https://andamannicobar.gov.in/admin-pannel/pressupload/1780374771_The%20E-Waste(Management)%20Rules-2022.pdf
[ew23]: https://tnpcb.gov.in/owems/pdf/regulations/EwasteRules2022_AmendJul23.pdf
[ew24]: https://egazette.gov.in/writeReadData/2024/252788.pdf
[pwm22]: https://egazette.gov.in/WriteReadData/2022/233568.pdf
[pwm26]: https://nsearchives.nseindia.com/corporate/GANECOS_01042026102102_intimation_moef_notification.pdf
[cpa]: https://egazette.gov.in/WriteReadData/2019/210422.pdf
[dpdpact]: https://www.meity.gov.in/static/uploads/2024/06/2bf1f0e9f04e6fb4f8fef35e82c42aa5.pdf
[dpdprules]: https://www.meity.gov.in/static/uploads/2025/11/53450e6e5dc0bfa85ebd78686cadad39.pdf
[spdi]: https://www.dataguidance.com/sites/default/files/in098en.pdf
[iitk]: https://www.iitk.ac.in/emc/testing-charges

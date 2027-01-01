# G1 TestMAX request — correspondence log

Date: 2026-12-30. Owner: **Gridworkz (DFT lead)**.

Status: **REQUEST NOT DELIVERED — email bounced; Contact Sales form submission
unconfirmed (no confirmation observed). G1 is PAUSED as of 2026-12-30T18:27:42Z
(not closed).**

This log records the approved commercial TestMAX DFT/ATPG and SRAM BIST request
attempts. It is a correspondence record, not a licence, a quote, a G1 result,
or G1 closure.

## 1. Email attempt — NOT DELIVERED

| Field | Value |
|---|---|
| Attempted send UTC | `2026-12-30T18:02:43Z` (email Date header `Wed, 30 Dec 2026 13:02:43 -0500`) |
| From | `dave@gridworkz.com` (Dave Cook, Founder, Gridworkz) |
| To | `info@synopsys.com` (Synopsys general inbox; no account manager found in the connected mailbox or contacts) |
| Subject | `Commercial TestMAX DFT/ATPG and SRAM BIST request — GRX930 on GF180MCU` |
| Gmail message ID | `1a2c81e5e6b3148f` |
| Gmail thread ID | `1a2c81e5e6b3148f` |
| RFC Message-ID | `<CAKXvneRV_TMncydaz2-bmi4PYze9CwXfkRwb8wfDzKD88Y9vfA@mail.gmail.com>` |
| Gmail view | `https://mail.google.com/mail/u/0/#inbox/1a2c81e5e6b3148f` |
| Attachments | None. No design data was attached. |
| Approval | G1-DFT-PROC-001, approved by Gridworkz on 2026-12-30; G1 Option A chosen by Gridworkz at 2026-12-30T17:45:15Z. |
| Attempted body | `build/production/dft/G1_SYNOPSYS_EMAIL_DRAFT.md` (§ Email) |
| **Delivery result** | **FAILED — undelivered mail returned at `2026-12-30T18:02:47Z`** |
| Bounce Gmail message ID | `1a2c81e72829b4ac` |
| Bounce RFC Message-ID | `<20261230180247.00E25A07EA@mailhost.synopsys.com>` |
| Bounce view | `https://mail.google.com/mail/u/0/#inbox/1a2c81e72829b4ac` |
| Failure detail | Synopsys mailhost returned status `5.0.0`. `info@synopsys.com` expanded to two former-employee addresses; both failed with `User is no longer with Synopsys`. |

The message asked Synopsys to route the request to its commercial TestMAX /
Synopsys Cloud sales team. It requested a quote for TestMAX DFT, TestMAX ATPG,
SRAM BIST, and Library Compiler; release and GF180MCU library compatibility;
launcher names; checkout and onboarding support; and NDA or evaluation steps.
It asked for a 6–10 week term starting January 2027. **It was not delivered.**

## 2. Contact Sales web form — SUBMISSION UNCONFIRMED

- Official page: `https://www.synopsys.com/contact-sales.html` (Marketo form
  `7687`, "Get in Touch with Our Sales Team").
- No public Synopsys commercial sales email address was found on the official
  contact, company contact, or office-location pages. The Cloud contact form
  (`6087`) has no message field. The Contact Sales form limits "Additional
  Information" to 255 characters, so the full five-part request could not fit.
- The Contact Sales form was filled in the browser with the Gridworkz contact
  details, country Canada, province Ontario, city Fort Erie, product interest
  `Design`, and this 252-character summary:

  > Commercial (not University) quote: TestMAX DFT/ATPG + SRAM BIST + Library
  > Compiler, GRX930 on GF180MCU; 14.5k flops, 41 SRAMs, 6-10 wk from Jan 2027.
  > Cloud preferred; $250k ceiling. Reply for full scope + 5 technical
  > questions. No design data attached.

- The marketing-communications checkbox was left unchecked.
- **One Submit click was sent in Chrome.** No confirmation page, case ID, or
  form reference was observed. The user stopped the response at
  `2026-12-30T18:11:04Z`; the page still showed the form.
- A Gmail search at `2026-12-30T18:20:36Z` found no Synopsys confirmation,
  auto-reply, or case email. **Submission status is unconfirmed.** Treat the
  request as not delivered unless Synopsys confirms receipt.
- No phone number is copied into this repository; the form used the Gridworkz
  contact details already present in the mailbox.

## 3. Current correspondence state

- No Synopsys request is confirmed as delivered. The email is known to have
  bounced. The form submission is unconfirmed.
- No Synopsys reply or confirmation exists as of `2026-12-30T18:20:36Z`.
- No licence, entitlement, quote, or NDA exists.
- **Reply path if Synopsys makes contact:** connected Gmail account
  **`dave@gridworkz.com`**. Search for
  `subject:"Commercial TestMAX DFT/ATPG and SRAM BIST request"` or
  `from:synopsys.com` / `from:online.synopsys.com`. Record every reply here with
  its UTC time, sender address, Gmail message ID or RFC Message-ID, and the
  action taken. This reply path is prospective only.
- Do not share the design netlist or library data until an NDA or other written
  permission is in place.
- G1 is PAUSED as of `2026-12-30T18:27:42Z`: Gridworkz has added DFT DRC and
  SRAM BIST component code on one feature branch and STIL pattern export on a
  separate branch of in-house `gmax`. No further Synopsys contact will be made
  while paused.
- A future reply is not a licence. G1 stays open until the required
  DFT/ATPG/BIST evidence exists and Gridworkz signs the G1 record.

## 4. Reply log

| UTC | Sender | Message ID / thread | Summary | Action |
|---|---|---|---|---|
| `2026-12-30T18:02:47Z` | `MAILER-DAEMON@synopsys.com` | `1a2c81e72829b4ac` / `1a2c81e5e6b3148f` | Undelivered Mail Returned to Sender; status `5.0.0` | Marked email attempt failed; no request delivered |
| — | — | — | No Synopsys reply or form confirmation recorded at `2026-12-30T18:20:36Z` | — |

## 5. In-house `gmax` review

The owner pointed to an in-house project at `/gmax` (actual path
`C:\Users\kubew\gmax`) for DFT/ATPG and SRAM BIST. The review is in
`G1_INHOUSE_GMAX_REVIEW.md` (dated 2026-12-31; updated 2027-01-01 with the gmax team hand-out). DRC and BIST component code
are on `feat/wp-511-sram-intake`; STIL pattern export is on the separate
`feat/wp-106-pattern-ir` branch. No branch combines all three. Scan
insertion/stitching, boundary scan, grx930 inputs, and G1 evidence are still
missing. G1 stays PAUSED and open.
